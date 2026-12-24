#pragma once

// Where the position survives.
//
// Flash (two slots): written before a move ("in motion") and after it, two sector erases a move.
// RTC memory: the start and direction of the running leg, plus a step count that the timer
// interrupt writes with every step. It survives a reset, not a power cut.
//
// After a boot:
//   power cut at rest         -> the flash position, as it was stored
//   power cut during a move   -> unknown
//   reset at rest, OTA        -> RTC memory, the same position
//   reset with the motor on   -> unknown (kTrustAfterResetInMotion)
//   anything damaged          -> unknown
//   1.x ran in between        -> unknown: it moved the blind without telling this record

#include <stdint.h>
#include <string.h>

#include <hakit/persist.h>
#include <hakit/rtc_layout.h>

#include "motion.h"
#include "settings.h"

namespace blinds {

constexpr uint32_t kSettingsMagic = 0x54455342;        // "BSET"
constexpr uint32_t kPositionMagic = 0x534F5042;        // "BPOS"
constexpr uint16_t kStoreVersion = 1;

// Decision, false is the safe side: a reset while the motor is on (crash, watchdog, reset
// button, a supply dip that the chip reports as "external") asks for the reference procedure. The step
// count is exact, but the motor stops without a ramp and may slip, a little more with every reset.
// true: start + counted steps are taken as the position, exact even if the loop hung for seconds.
constexpr bool kTrustAfterResetInMotion = false;

// RTC memory in 4-byte blocks. A range the kit rejects has capacity 0: safe mode would never
// trigger, without any message. Hence the checks.
constexpr uint32_t kRtcSafeModeBlock = 32;
constexpr size_t kRtcSafeModeBytes = 20;
constexpr uint32_t kRtcPositionBlock = 37;
constexpr size_t kRtcPositionBytes = 16 + sizeof(PositionRecord);
constexpr uint32_t kRtcStepsBlock = 44;
constexpr size_t kRtcStepsBytes = 8;                   // the count and its complement
static_assert(hakit::esp::isProjectRtcRange(kRtcSafeModeBlock, kRtcSafeModeBytes), "RTC range of the crash counter");
static_assert(hakit::esp::isProjectRtcRange(kRtcPositionBlock, kRtcPositionBytes), "RTC range of the position");
static_assert(hakit::esp::isProjectRtcRange(kRtcStepsBlock, kRtcStepsBytes), "RTC range of the step count");
static_assert(kRtcSafeModeBlock * 4 + kRtcSafeModeBytes <= kRtcPositionBlock * 4, "RTC ranges overlap");
static_assert(kRtcPositionBlock * 4 + kRtcPositionBytes <= kRtcStepsBlock * 4, "RTC ranges overlap");
static_assert(sizeof(PositionRecord) == 12 && sizeof(Settings) == 12, "the stored layout is frozen");

// Saves a blob in a region that belongs to it alone; leftovers of another program are cleared once.
template <class T>
bool saveOwned(hakit::Storage& storage, uint32_t magic, const T& value) {
    if (hakit::saveBlob(storage, magic, kStoreVersion, value)) return true;
    T old;
    if (hakit::loadBlob(storage, magic, kStoreVersion, old) == hakit::LoadResult::Ok) return false;
    return hakit::eraseStorage(storage) && hakit::saveBlob(storage, magic, kStoreVersion, value);
}

struct BootPosition {
    int32_t position;
    Trust trust;
    StopReason reason;
    bool stored;                                       // false: a write failed
};

class PositionStore : public PositionPort {
public:
    PositionStore(hakit::Storage& rtc, hakit::Storage& rtcSteps, hakit::Storage& flash,
                  bool trustAfterResetInMotion = kTrustAfterResetInMotion)
        : rtc_(rtc), steps_(rtcSteps), flash_(flash), trustAfterResetInMotion_(trustAfterResetInMotion) {}

    // legacy: the converted 1.x record, or nullptr when 2.x has run before. legacyCrc: of the 1.x
    // image as it is now. powerOn: RTC memory is not to be trusted even if it looks valid.
    BootPosition load(const PositionRecord* legacy, uint32_t legacyCrc, bool powerOn) {
        legacyCrc_ = legacyCrc;
        BootPosition boot = {0, Trust::Unknown, StopReason::None, true};
        PositionRecord live, kept;
        const bool liveOk = !powerOn && hakit::loadBlob(rtc_, kPositionMagic, kStoreVersion, live) == hakit::LoadResult::Ok;
        const hakit::LoadResult keptResult = hakit::loadBlob(flash_, kPositionMagic, kStoreVersion, kept);
        const bool keptOk = keptResult == hakit::LoadResult::Ok;

        bool save = false;
        if (keptOk && kept.legacyCrc != legacyCrc) {
            boot.position = 0;                         // unknown, see the top of this file
        } else if (liveOk && live.legacyCrc == legacyCrc) {
            boot = fromRtc(live);
            // The flash still says "in motion", or missed something: it must agree with the truth
            save = boot.trust == Trust::Known && !(keptOk && kept.known && !kept.inMotion && kept.position == boot.position);
        } else if (keptOk) {
            boot.position = kept.position;
            if (kept.inMotion) boot.reason = StopReason::Restart;
            else if (kept.known) boot.trust = Trust::Known;
        } else if (keptResult == hakit::LoadResult::Empty && legacy != nullptr) {
            boot.position = legacy->position;
            if (legacy->known) boot.trust = Trust::Known;
            save = true;
        }
        const bool known = boot.trust == Trust::Known;
        if (save) boot.stored = saveResting(boot.position, known);
        else writeRtc(record(boot.position, known, false, 0));
        return boot;
    }

    bool markMoving(int32_t position, bool known) override {
        const PositionRecord wanted = record(position, known, true, 0);
        if (!saveOwned(flash_, kPositionMagic, wanted)) return false;
        // Read back: a worn sector must not let a power cut go unnoticed
        PositionRecord stored;
        if (hakit::loadBlob(flash_, kPositionMagic, kStoreVersion, stored) != hakit::LoadResult::Ok ||
            memcmp(&stored, &wanted, sizeof stored) != 0) {
            return false;
        }
        writeRtc(wanted);
        return true;
    }

    void legStarted(int32_t position, bool known, int8_t direction) override {
        const uint32_t none[2] = {0, ~0u};
        steps_.write(0, reinterpret_cast<const uint8_t*>(none), sizeof none);
        writeRtc(record(position, known, true, direction));
    }

    void legEnded(int32_t position, bool known) override { writeRtc(record(position, known, true, 0)); }

    bool saveResting(int32_t position, bool known) override {
        const PositionRecord resting = record(position, known, false, 0);
        writeRtc(resting);
        return saveOwned(flash_, kPositionMagic, resting);
    }

private:
    BootPosition fromRtc(const PositionRecord& live) {
        BootPosition boot = {live.position, live.known ? Trust::Known : Trust::Unknown, StopReason::None, true};
        if (!live.inMotion) return boot;
        boot.reason = StopReason::Restart;
        if (!trustAfterResetInMotion_) boot.trust = Trust::Unknown;
        if (live.direction == 0) return boot;
        uint32_t count[2] = {0, 0};
        if (steps_.read(0, reinterpret_cast<uint8_t*>(count), sizeof count) && count[0] == ~count[1]) {
            boot.position += live.direction * static_cast<int32_t>(count[0]);
        } else {
            boot.trust = Trust::Unknown;
        }
        return boot;
    }

    PositionRecord record(int32_t position, bool known, bool inMotion, int8_t direction) const {
        PositionRecord r;
        memset(&r, 0, sizeof r);
        r.position = position;
        r.known = known;
        r.inMotion = inMotion;
        r.direction = direction;
        r.legacyCrc = legacyCrc_;
        return r;
    }

    // No wear. If it fails, a reset finds nothing valid here and the flash record decides.
    void writeRtc(const PositionRecord& r) { saveOwned(rtc_, kPositionMagic, r); }

    hakit::Storage& rtc_;
    hakit::Storage& steps_;
    hakit::Storage& flash_;
    const bool trustAfterResetInMotion_;
    uint32_t legacyCrc_ = 0;
};

}  // namespace blinds
