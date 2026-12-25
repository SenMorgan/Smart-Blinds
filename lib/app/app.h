#pragma once

// The blind as a whole: buttons, motion, storage and MQTT. No Arduino code; src/main.cpp gives it
// the hardware and the clock, the host tests give it the kit's fakes.
//
// loop() must never wait while the motor turns. So during a move and the hold after it: no connect,
// no flash write, no state document, and a message is sent only when the socket has room for it.
// What could not be sent stays marked and follows later.

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "buttons.h"
#include "commands.h"
#include "motion.h"
#include "position_store.h"
#include "settings.h"

#include <hakit/crc32.h>
#include <hakit/json_state.h>
#include <hakit/mqtt_link.h>
#include <hakit/persist.h>
#include <hakit/state_filter.h>

namespace blinds {

constexpr uint32_t kPositionIntervalMs = 1000;
constexpr uint32_t kSettingsDelayMs = 5000;            // several changes in a row are one flash write
// After a connect only STOP is obeyed for this long. The link has already deleted retained commands;
// this covers a broker that refuses the deletion, and commands that were queued somewhere.
constexpr uint32_t kCommandGuardMs = 3000;

// The parts of the link configuration that belong to this device.
inline void configureTopics(hakit::LinkConfig& config) {
    static const char* const kSubscriptions[] = {HA_SUB_COMMANDS, HA_TOPIC_COVER_POSITION_SET};
    static const char* const kCommands[] = {
        HA_TOPIC_COVER_SET, HA_TOPIC_COVER_POSITION_SET, HA_TOPIC_SET(correct_up), HA_TOPIC_SET(correct_down),
        HA_TOPIC_SET(set_closed), HA_TOPIC_SET(correct_step), HA_TOPIC_SET(max_position), HA_TOPIC_SET(max_speed),
        HA_TOPIC_SET(acceleration)};
    config.subscriptions = kSubscriptions;
    config.subscriptionCount = sizeof kSubscriptions / sizeof kSubscriptions[0];
    config.clearOnConnect = kCommands;
    config.clearCount = sizeof kCommands / sizeof kCommands[0];
    config.connect.willTopic = HA_TOPIC_AVAILABILITY;
    config.connect.willPayload = HA_PAYLOAD_OFFLINE;
}

enum class StorageStatus : uint8_t { Ok, Migrated, Defaults, Error };

inline const char* storageStatusText(StorageStatus status) {
    switch (status) {
        case StorageStatus::Ok: return "ok";
        case StorageStatus::Migrated: return "migrated";
        case StorageStatus::Defaults: return "defaults";
        case StorageStatus::Error: break;
    }
    return "error";
}

struct AppPorts {
    StepPlanner& planner;
    DriverPort& driver;
    PositionStore& positions;
    hakit::Storage& settings;
    int (*rssi)();
    uint32_t (*uptimeSeconds)();
};

// Link: hakit::MqttLink. Sock: has setMoving(bool), see GuardedSocket.
template <class Link, class Sock>
class BlindsApp {
public:
    BlindsApp(Link& link, Sock& sock, const AppPorts& ports)
        : link_(link), sock_(sock), ports_(ports), motion_(ports.planner, ports.driver, ports.positions),
          filter_(kMinChange) {}

    // Once, before loop(). legacyImage: the 512 bytes that 1.x keeps in the EEPROM sector, only
    // read; nullptr when they could not be read. Starts no movement.
    void begin(const uint8_t* legacyImage, const char* restartReason) {
        restartReason_ = restartReason;
        Settings settings = kDefaultSettings;
        Settings legacySettings = kDefaultSettings;
        PositionRecord legacyPosition;
        const bool legacy = legacyImage != nullptr && convertLegacy(legacyImage, legacySettings, legacyPosition);
        const uint32_t legacyCrc = legacyImage != nullptr ? hakit::crc32(legacyImage, kLegacyImageSize) : 0;

        hakit::LoadResult loaded = hakit::loadBlob(ports_.settings, kSettingsMagic, kStoreVersion, settings);
        const bool usable = loaded == hakit::LoadResult::Ok && valid(settings);
        const bool migrate = loaded == hakit::LoadResult::Empty && legacy;
        // The position first: after a power cut between the two writes the settings convert again
        BootPosition boot = ports_.positions.load(migrate ? &legacyPosition : nullptr, legacyCrc,
                                                  strcmp(restartReason, "power_on") == 0);
        if (usable) {
            status_ = StorageStatus::Ok;
        } else if (migrate) {
            settings = legacySettings;
            status_ = saveOwned(ports_.settings, kSettingsMagic, settings) ? StorageStatus::Migrated : StorageStatus::Error;
        } else {
            // The travel length is lost, and with it the meaning of the position
            settings = kDefaultSettings;
            status_ = StorageStatus::Defaults;
            if (boot.trust == Trust::Known) {
                boot.trust = Trust::Unknown;
                boot.stored = ports_.positions.saveResting(boot.position, false);
            }
        }
        if (!boot.stored) status_ = StorageStatus::Error;
        motion_.begin(settings, boot.position, boot.trust, boot.reason);
    }

    void loop(uint32_t now, bool networkUp, const ButtonInput& up, const ButtonInput& down) {
        ports_.planner.kick();
        measurePause(now);
        const Press press = buttons_.poll(now, up, down, motion_.phase() == Phase::Moving);
        if (press == Press::Stop) motion_.stop(StopReason::Button);
        else if (press == Press::TurnUp || press == Press::TurnDown) motion_.turn(press == Press::TurnUp ? 1 : -1, now);
        else if (press != Press::None) motion_.press(press == Press::Up ? 1 : -1, now);
        motion_.tick(now);

        sock_.setMoving(!idle());
        onEvent(link_.poll(now, networkUp, idle()), now);
        sock_.setMoving(!idle());                      // a command may have started a move

        if (motion_.takeChanged()) dirty_ |= kState;
        if (motion_.percent() != sentPercent_) dirty_ |= kPosition;
        if (link_.connected()) {
            publishControls(now);
            if (idle()) publishDocument(now);
        }
        if (settingsChanged_ && idle() && now - settingsChangedAt_ >= kSettingsDelayMs) saveSettings();
    }

    // At rest, driver off: the only time for anything that blocks (WiFi.begin, OTA, serial output).
    bool idle() const { return motion_.phase() == Phase::Idle; }

    // From the start of an OTA update, which begins only while idle(). The caller restarts or calls
    // resume().
    void prepareForUpdate() {
        updating_ = true;
        motion_.disable();
        if (settingsChanged_) saveSettings();
        link_.goOffline();
    }
    // After a failed update. Also called for a refused password, when nothing was prepared.
    void resume() {
        if (!updating_) return;
        updating_ = false;
        motion_.enable();
        link_.resume();
    }

    StorageStatus storageStatus() const { return motion_.storageFailed() ? StorageStatus::Error : status_; }
    const Motion& motion() const { return motion_; }
    // The longest time between two loop() calls while the motor turned, since boot.
    uint32_t longestPauseMs() const { return longestPause_; }

private:
    enum : uint8_t { kPosition = 1, kState = 2, kCorrectStep = 4, kMaxPosition = 8, kMaxSpeed = 16, kAcceleration = 32, kAll = 63 };
    static const float kMinChange[5];

    void measurePause(uint32_t now) {
        if (motion_.phase() == Phase::Moving && now - loopedAt_ > longestPause_) longestPause_ = now - loopedAt_;
        loopedAt_ = now;
    }

    void onEvent(hakit::LinkEvent event, uint32_t now) {
        // The connect blocked, "now" is from before it: the guard starts with the next loop
        if (guard_ == Guard::Starting) {
            guard_ = Guard::Running;
            guardSince_ = now;
        } else if (guard_ == Guard::Running && now - guardSince_ >= kCommandGuardMs) {
            guard_ = Guard::Off;
        }
        switch (event) {
            case hakit::LinkEvent::Connected:
                guard_ = Guard::Starting;
                dirty_ = kAll;
                break;
            case hakit::LinkEvent::StatesDue:
                dirty_ = kAll;
                filter_.invalidate();
                break;
            case hakit::LinkEvent::Command: {
                const auto& message = link_.command();
                execute(parseCommand(message.topic, reinterpret_cast<const uint8_t*>(message.payload), message.length), now);
                break;
            }
            case hakit::LinkEvent::Disconnected:
            case hakit::LinkEvent::None:
                break;
        }
    }

    void execute(const Command& command, uint32_t now) {
        // Also after a refusal: Home Assistant must fall back to the real state
        switch (command.control) {
            case Control::Cover: dirty_ |= kPosition | kState; break;
            case Control::CorrectStep: dirty_ |= kCorrectStep; break;
            case Control::MaxPosition: dirty_ |= kMaxPosition; break;
            case Control::MaxSpeed: dirty_ |= kMaxSpeed; break;
            case Control::Acceleration: dirty_ |= kAcceleration; break;
            case Control::None: break;
        }
        if (command.kind == CommandKind::Stop) motion_.stop(StopReason::Command);
        if (guard_ != Guard::Off) return;
        Settings s = motion_.settings();
        switch (command.kind) {
            case CommandKind::Open: motion_.open(); break;
            case CommandKind::Close: motion_.close(); break;
            case CommandKind::Position: motion_.goToPercent(static_cast<int>(command.value)); break;
            case CommandKind::CorrectUp: motion_.jog(1); break;
            case CommandKind::CorrectDown: motion_.jog(-1); break;
            case CommandKind::SetClosed: motion_.setClosed(); break;
            case CommandKind::CorrectStep: s.correctStep = static_cast<uint16_t>(command.value); change(s, now); break;
            case CommandKind::MaxPosition: s.maxPosition = static_cast<int32_t>(command.value); change(s, now); break;
            case CommandKind::MaxSpeed: s.maxSpeed = static_cast<uint16_t>(command.value); change(s, now); break;
            case CommandKind::Acceleration: s.acceleration = static_cast<uint16_t>(command.value); change(s, now); break;
            case CommandKind::Stop:
            case CommandKind::Invalid: break;
        }
    }

    void change(const Settings& settings, uint32_t now) {
        const Settings before = motion_.settings();
        if (!motion_.applySettings(settings)) return;  // moving, or shorter than the present position
        // Lost settings are confirmed by entering a value, also an unchanged one
        if (memcmp(&before, &settings, sizeof before) == 0 && status_ != StorageStatus::Defaults) return;
        settingsChanged_ = true;
        settingsChangedAt_ = now;
    }

    void saveSettings() {
        settingsChanged_ = false;
        status_ = saveOwned(ports_.settings, kSettingsMagic, motion_.settings()) ? StorageStatus::Ok : StorageStatus::Error;
    }

    void publishControls(uint32_t now) {
        const bool moving = motion_.phase() == Phase::Moving;
        if ((dirty_ & kPosition) && (!moving || now - positionAt_ >= kPositionIntervalMs)) {
            const int percent = motion_.percent();
            // Unknown: an empty message, which deletes the retained one. Home Assistant accepts "None"
            // on the state topic only and shows "unknown" because of that
            char text[12] = "";
            if (percent >= 0) snprintf(text, sizeof text, "%d", percent);
            if (send(kPosition, HA_TOPIC_COVER_POSITION, text)) {
                sentPercent_ = percent;
                positionAt_ = now;
            }
        }
        // At rest the state counts only with the final position: Home Assistant derives open/closed
        if (moving || !(dirty_ & kPosition)) send(kState, HA_TOPIC_COVER_STATE, coverStateText(motion_.coverState()));
        const Settings& s = motion_.settings();
        sendNumber(kCorrectStep, HA_TOPIC_CONTROL_STATE(correct_step), s.correctStep);
        sendNumber(kMaxPosition, HA_TOPIC_CONTROL_STATE(max_position), s.maxPosition);
        sendNumber(kMaxSpeed, HA_TOPIC_CONTROL_STATE(max_speed), s.maxSpeed);
        sendNumber(kAcceleration, HA_TOPIC_CONTROL_STATE(acceleration), s.acceleration);
    }

    bool send(uint8_t which, const char* topic, const char* payload) {
        if (!(dirty_ & which) || !link_.publishIfIdle(topic, payload, true)) return false;
        dirty_ &= static_cast<uint8_t>(~which);
        return true;
    }
    void sendNumber(uint8_t which, const char* topic, long value) {
        if (!(dirty_ & which)) return;
        char text[16];
        snprintf(text, sizeof text, "%ld", value);
        send(which, topic, text);
    }

    void publishDocument(uint32_t now) {
        const int rssi = ports_.rssi();
        const uint32_t uptime = ports_.uptimeSeconds();
        const bool unknown = motion_.trust() == Trust::Unknown;
        const float values[5] = {static_cast<float>(rssi), static_cast<float>(uptime), unknown ? 1.0f : 0.0f,
                                 static_cast<float>(motion_.stopReason()), static_cast<float>(storageStatus())};
        if (!filter_.isDue(values, now)) return;
        char buffer[200];
        hakit::JsonState state(buffer, sizeof buffer);
        state.integer("rssi", rssi)
            .str("restart_reason", restartReason_)
            .uinteger("uptime", uptime)
            .str("reference_needed", unknown ? "ON" : "OFF")
            .str("stop_reason", stopReasonText(motion_.stopReason()))
            .str("storage_status", storageStatusText(storageStatus()))
            .finish();
        if (link_.publishStateIfIdle(state)) filter_.markPublished(values, now);
    }

    enum class Guard : uint8_t { Off, Starting, Running };

    Link& link_;
    Sock& sock_;
    AppPorts ports_;
    Motion motion_;
    Buttons buttons_;
    hakit::StateFilter<5> filter_;
    const char* restartReason_ = "unknown";
    uint32_t positionAt_ = 0;
    uint32_t settingsChangedAt_ = 0;
    uint32_t guardSince_ = 0;
    uint32_t loopedAt_ = 0;
    uint32_t longestPause_ = 0;
    int sentPercent_ = -2;                             // nothing sent yet
    StorageStatus status_ = StorageStatus::Ok;
    Guard guard_ = Guard::Off;
    uint8_t dirty_ = kAll;
    bool settingsChanged_ = false;
    bool updating_ = false;
};

template <class Link, class Sock>
const float BlindsApp<Link, Sock>::kMinChange[5] = {
    hakit::StateFilter<5>::kHeartbeatOnly, hakit::StateFilter<5>::kHeartbeatOnly, 1.0f, 1.0f, 1.0f};  // rssi, uptime first

}  // namespace blinds
