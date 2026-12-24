#pragma once

// The whole firmware except src/ on a simulated device: clock, motor, buttons, flash, RTC memory,
// broker. A reset builds every object anew; only the memories survive.

#include <memory>
#include <string>
#include <vector>

#include <hakit/crc32.h>
#include <hakit/discovery.h>
#include <hakit/pubsubclient_port.h>
#include <hakit/testing/fake_broker.h>
#include <hakit/testing/fake_clock.h>
#include <hakit/testing/fake_pubsubclient.h>
#include <hakit/testing/fake_storage.h>

#include "app.h"
#include "guarded_socket.h"
#include "ha_discovery.h"
#include "legacy_image.h"
#include "sim_driver.h"

using blinds::Phase;
using blinds::Trust;
using hakit::testing::FakeBroker;
using hakit::testing::FakeClock;
using hakit::testing::FakeFlash;
using hakit::testing::FakePubSubClient;
using hakit::testing::FakeRtc;
using hakit::testing::FakeSocket;
using hakit::testing::Message;

static const char* const kSet = "smart-blinds/cover/set";
static const char* const kPositionSet = "smart-blinds/cover/position/set";
static const char* const kPosition = "smart-blinds/cover/position";
static const char* const kState = "smart-blinds/cover/state";
static const char* const kDocument = "smart-blinds/state";
static const char* const kAvailability = "smart-blinds/availability";

// The kit's socket with the virtual functions of WiFiClient, under the real GuardedSocket. The client
// fake does not read through it; test_guarded_socket covers that.
struct SocketBase : FakeSocket {
    virtual ~SocketBase() = default;
    virtual int connect(const char*, uint16_t) { return 1; }
    virtual uint8_t connected() { return 1; }
    virtual int available() { return 0; }
    virtual int read() { return available() == 0 ? -1 : 0; }
    virtual int read(uint8_t*, size_t) { return 0; }
    virtual size_t write(uint8_t) { return 1; }
    virtual size_t write(const uint8_t*, size_t size) { return size; }
    virtual int availableForWrite() { return static_cast<int>(writable); }
    virtual void flush() {}
    virtual void stop() { FakeSocket::stop(); }
    void setTimeout(unsigned long) {}
    unsigned long getTimeout() { return 0; }
};
struct TestSocket : blinds::GuardedSocket<SocketBase> {
    bool moving = false;
    void setMoving(bool on) {
        moving = on;
        GuardedSocket::setMoving(on);
    }
};

typedef hakit::PubSubClientPort<FakePubSubClient, TestSocket> SimPort;
typedef hakit::MqttLink<SimPort> SimLink;
typedef blinds::BlindsApp<SimLink, TestSocket> SimApp;

inline int& rssiNow() {
    static int value = -61;
    return value;
}

struct Sim {
    static FakeClock*& theClock() {
        static FakeClock* clock = nullptr;
        return clock;
    }

    // Survives a reset
    FakeClock clock;
    FakeBroker broker;
    FakeFlash settingsFlash, positionFlash;
    FakeRtc rtc{blinds::kRtcPositionBytes}, rtcSteps{blinds::kRtcStepsBytes};
    std::vector<uint8_t> eeprom = std::vector<uint8_t>(blinds::kLegacyImageSize, 0xFF);
    int32_t shaft = 0;                                 // where the real motor stands
    // The world
    bool wifi = true, up = false, down = false;

    // One run of the firmware
    struct Device {
        Sim& sim;
        blinds::StepPlanner planner;
        SimDriver driver{planner};
        blinds::PositionStore positions;
        TestSocket socket;
        FakePubSubClient mqtt;
        SimPort port{mqtt, socket};
        hakit::DiscoverySource discovery;
        hakit::LinkConfig config;
        SimLink link{port, config};
        blinds::EdgeLatch latchUp, latchDown;
        SimApp app;

        explicit Device(Sim& s)
            : sim(s), positions(s.rtc, s.rtcSteps, s.positionFlash), mqtt(s.broker, s.clock, socket),
              app(link, socket, blinds::AppPorts{planner, driver, positions, s.settingsFlash, [] { return rssiNow(); },
                                                 [] { return theClock()->now() / 1000; }}) {
            discovery = hakit::makeDiscoverySource(HA_TOPIC_DISCOVERY, kDiscoveryPayload, sizeof kDiscoveryPayload - 1, "0123456789ab");
            config.connect.clientId = "smart-blinds";
            config.discovery = &discovery;
            blinds::configureTopics(config);
            port.begin("broker.invalid", 1883);
            mqtt.setCallback([this](char* t, uint8_t* p, size_t n) { link.onMessage(t, p, n); });
            driver.onStep = [this](uint32_t done) {
                const uint32_t pair[2] = {done, ~done};
                sim.rtcSteps.write(0, reinterpret_cast<const uint8_t*>(pair), sizeof pair);
            };
        }
    };
    std::unique_ptr<Device> device;
    uint32_t movedAt = 0;

    explicit Sim(bool known = true, int32_t position = 0, uint32_t start = 1000) {
        theClock() = &clock;
        clock.set(start);
        if (known) seed(position);
    }

    // A device that has run 2.x before
    void seed(int32_t position, const blinds::Settings& settings = blinds::kDefaultSettings) {
        hakit::saveBlob(settingsFlash, blinds::kSettingsMagic, blinds::kStoreVersion, settings);
        blinds::PositionStore store(rtc, rtcSteps, positionFlash);
        store.load(nullptr, hakit::crc32(eeprom.data(), eeprom.size()), true);
        store.saveResting(position, true);
        shaft = position;
        settingsFlash.writeCount = positionFlash.writeCount = 0;
    }

    void boot(const char* reason = "power_on") {
        device.reset(new Device(*this));
        device->app.begin(eeprom.data(), reason);
        movedAt = clock.now();
    }
    void die() {
        shaft += device->driver.steps;
        device->driver.cut();
        device.reset();
    }
    void reset(const char* reason = "external") {
        die();
        boot(reason);
    }
    void powerLoss() {
        die();
        rtc.powerLoss();
        rtcSteps.powerLoss();
        boot("power_on");
    }

    SimApp& app() { return device->app; }
    SimDriver& driver() { return device->driver; }
    FakePubSubClient& mqtt() { return device->mqtt; }
    const blinds::Motion& motion() { return device->app.motion(); }
    int32_t motor() { return shaft + device->driver.steps; }
    Phase phase() { return motion().phase(); }
    bool known() { return motion().trust() == Trust::Known; }

    // The motor's share of the time that has passed, also while a call blocked loop()
    void catchUp() {
        device->driver.advance(clock.now() - movedAt);
        movedAt = clock.now();
    }
    blinds::ButtonInput take(blinds::EdgeLatch& latch, bool level) {
        const blinds::ButtonInput in = {level, latch.high, latch.riseAt, latch.pressed, latch.pressedAt};
        latch.pressed = false;
        return in;
    }
    void step() {
        if (device->latchUp.high != up) device->latchUp.edge(up, clock.now());
        if (device->latchDown.high != down) device->latchDown.edge(down, clock.now());
        mqtt().linkDown = !wifi || device->socket.isDead();      // the real client asks connected()
        const blinds::ButtonInput u = take(device->latchUp, up), d = take(device->latchDown, down);
        app().loop(clock.now(), wifi, u, d);
        catchUp();
    }
    void run(uint32_t ms) {
        while (ms--) {
            clock.advance(1);
            catchUp();
            step();
        }
    }
    // Time passes, the interrupt works, loop() does not run
    void stall(uint32_t ms) {
        while (ms--) {
            clock.advance(1);
            catchUp();
        }
    }
    bool runUntil(Phase wanted, uint32_t limit = 120000) {
        while (limit-- && phase() != wanted) run(1);
        return phase() == wanted;
    }
    void online() { run(5000); }                       // connected, past the command guard

    void command(const char* topic, const char* payload) {
        broker.publishFrom(topic, payload);
        run(5);
    }
    void press(bool Sim::*button, uint32_t ms = 150) {
        this->*button = true;
        run(ms);
        this->*button = false;
        run(100);
    }
    std::string last(const char* topic) {
        const Message* m = broker.last(topic);
        return m == nullptr ? "(nothing)" : m->payload;
    }
    std::string kept(const char* topic) {
        const std::string* p = broker.retained(topic);
        return p == nullptr ? "(nothing)" : *p;
    }
    bool documentHas(const char* text) { return last(kDocument).find(text) != std::string::npos; }
};

#define EXPECT_TEXT(expected, actual) TEST_ASSERT_EQUAL_STRING(expected, (actual).c_str())
