// Glue of the Smart Blinds: WiFi, OTA and the serial log around BlindsApp (lib/app). Everything
// that decides something lives in lib/ and is host-tested; the motor is in stepper_hal.cpp.

#include <Arduino.h>
#include <ArduinoOTA.h>
#include <ESP8266WiFi.h>
#include <PubSubClient.h>

#include <hakit/config_check.h>
#include <hakit/esp/platform.h>
#include <hakit/pubsubclient_port.h>
#include <hakit/wifi_selector.h>

#include "app.h"
#include "boot_guard.h"
#include "def.h"
#include "guarded_socket.h"
#include "ha_discovery.h"
#include "stepper_hal.h"

// Without these the device would be unreachable or would accept updates with an empty password
HAKIT_REQUIRE_STRING(WIFI_SSID);
HAKIT_REQUIRE_STRING(WIFI_PASSWORD);
HAKIT_REQUIRE_STRING(MQTT_HOST);
HAKIT_REQUIRE_NONZERO(MQTT_PORT);
HAKIT_REQUIRE_STRING(MQTT_PASSWORD);
HAKIT_REQUIRE_STRING(OTA_PASSWORD);
static_assert((sizeof(WIFI_SSID_2) > 1) == (sizeof(WIFI_PASSWORD_2) > 1),
              "WIFI_SSID_2 and WIFI_PASSWORD_2 must be set together");

typedef blinds::GuardedSocket<WiFiClient> Sock;
typedef hakit::PubSubClientPort<PubSubClient, Sock> Port;
typedef hakit::MqttLink<Port> Link;
typedef blinds::BlindsApp<Link, Sock> App;

static hakit::DiscoverySource discovery;               // filled in setup(), it needs the MAC address

static hakit::LinkConfig makeLinkConfig() {
    hakit::LinkConfig config;
    config.connect.clientId = HAKIT_SLUG;
    config.connect.user = HAKIT_SLUG;                  // rule 10.8: the login is the slug
    config.connect.password = MQTT_PASSWORD;
    config.discovery = &discovery;
    config.random = [](uint32_t limit) { return static_cast<uint32_t>(random(static_cast<long>(limit))); };
    blinds::configureTopics(config);
    return config;
}

static Sock sock;
static PubSubClient mqtt(sock);
static Port port(mqtt, sock);
static const hakit::LinkConfig linkConfig = makeLinkConfig();
static Link mqttLink(port, linkConfig);

// The project mounts no filesystem: its first four sectors hold the settings and the position. The
// EEPROM sector keeps the data of 1.x, which a rollback needs: it is only read.
static hakit::esp::RtcStorage safeModeRtc(blinds::kRtcSafeModeBlock, blinds::kRtcSafeModeBytes);
static hakit::esp::RtcStorage positionRtc(blinds::kRtcPositionBlock, blinds::kRtcPositionBytes);
static hakit::esp::RtcStorage stepsRtc(blinds::kRtcStepsBlock, blinds::kRtcStepsBytes);
static hakit::esp::FlashStorage settingsFlash({hakit::esp::flashSectorOf(&_FS_start), 2, true});
static hakit::esp::FlashStorage positionFlash({hakit::esp::flashSectorOf(&_FS_start) + 2, 2, true});

static hakit::SafeModeCounter safeMode(safeModeRtc);
static blinds::StepPlanner planner;
static StepperHal stepper;
static blinds::PositionStore positions(positionRtc, stepsRtc, positionFlash);
static App app(mqttLink, sock,
               blinds::AppPorts{planner, stepper, positions, settingsFlash, [] { return static_cast<int>(WiFi.RSSI()); },
                                hakit::esp::uptimeSeconds});

// The candidates in their order. The last is the network that 1.x left in the SDK's flash area; it
// is only read (WiFi.persistent(false)).
static hakit::WifiSelector& wifi() {
    static char ssid[33], password[65];
#if BLINDS_WIFI_STORED_FALLBACK
    static const bool stored = [] {
        station_config saved;
        if (!wifi_station_get_config_default(&saved)) return false;
        memcpy(ssid, saved.ssid, sizeof saved.ssid);   // may lack the terminating NUL
        memcpy(password, saved.password, sizeof saved.password);
        if (strcmp(ssid, WIFI_SSID) == 0 && strcmp(password, WIFI_PASSWORD) == 0) ssid[0] = '\0';
        return true;
    }();
    (void)stored;
#endif
    static const hakit::WifiNetwork networks[] = {{WIFI_SSID, WIFI_PASSWORD}, {WIFI_SSID_2, WIFI_PASSWORD_2}, {ssid, password}};
    static hakit::WifiSelector selector(networks, 3);
    return selector;
}

static void joinWifi() {
    Serial.printf("WiFi: trying network %d\n", wifi().currentIndex() + 1);      // never its name
    WiFi.begin(wifi().current().ssid, wifi().current().password);
}

// A panic, abort, failed assert or a crash, after its report on the serial port and before the
// restart, which leaves the pins as they are: the timer stops, the driver goes off, and the kit's
// mark makes the next boot count it. Replaces HAKIT_CRASH_MARK_CALLBACK(), which knows no motor.
// Keep it in src/: from a library the core's weak version would win without a message.
extern "C" void custom_crash_callback(struct rst_info* info, uint32_t, uint32_t) {
    T1C = 0;
    TEIE &= ~TEIE1;
    GPOC = 1 << PIN_STEP;
    GPOS = 1 << PIN_ENABLE;                            // HIGH = off
    hakit::esp::markCrashFromCallback(info);
}

static void setupOta() {
    ArduinoOTA.setHostname(HAKIT_SLUG);                // mDNS stays on (rule 10.7)
    ArduinoOTA.setPassword(OTA_PASSWORD);
    ArduinoOTA.onStart([]() {
        StepperHal::driverOff();                       // it is off already: handle() runs only at rest
        if (!safeMode.safeMode()) app.prepareForUpdate();
    });
    ArduinoOTA.onProgress([](unsigned int, unsigned int) { digitalWrite(PIN_LED, !digitalRead(PIN_LED)); });
    ArduinoOTA.onEnd([]() { digitalWrite(PIN_LED, HIGH); });
    ArduinoOTA.onError([](ota_error_t) { app.resume(); });      // also a wrong password, also during a move
    ArduinoOTA.begin();
}

static void logChanges(bool networkUp) {
    static bool lastNetwork = false, lastLink = false;
    static uint32_t lastPause = 0;
    if (networkUp != lastNetwork) Serial.printf("WiFi: %s\n", networkUp ? "connected" : "lost");
    if (mqttLink.connected() != lastLink) Serial.printf("MQTT: %s\n", lastLink ? "lost" : "connected");
    if (app.longestPauseMs() > lastPause) Serial.printf("Longest loop pause while moving: %u ms\n", app.longestPauseMs());
    lastNetwork = networkUp;
    lastLink = mqttLink.connected();
    lastPause = app.longestPauseMs();
}

void setup() {
    StepperHal::driverOff();
    Serial.begin(115200);
    const char* reason = hakit::esp::restartReason();
    Serial.printf("\n%s %s, restart reason %s\n", HAKIT_SLUG, HAKIT_FW_VERSION, reason);
    const bool safe = blinds::beginBootGuard(safeMode, safeModeRtc, reason, millis());

    digitalWrite(PIN_LED, HIGH);
    pinMode(PIN_LED, OUTPUT);

    // Nothing here waits: loop() joins the network, the buttons work without it
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.hostname(HAKIT_SLUG);                         // before WiFi.begin(), or it is not applied
    WiFi.setAutoReconnect(true);
    setupOta();
    if (safe) {
        Serial.println("SAFE MODE: repeated crashes, only WiFi and OTA run, the motor is off");
        return;
    }

    static uint8_t legacy[blinds::kLegacyImageSize] __attribute__((aligned(4)));
    const bool legacyRead = ESP.flashRead(hakit::esp::eepromSector() * hakit::esp::kFlashSectorBytes, legacy, sizeof legacy);
    if (!settingsFlash.begin() || !positionFlash.begin()) Serial.println("Storage: this flash layout has no room");
    app.begin(legacyRead ? legacy : nullptr, reason);
    Serial.printf("Storage: %s, position %s\n", blinds::storageStatusText(app.storageStatus()),
                  app.motion().trust() == blinds::Trust::Known ? "known" : "unknown, needs a reference");

    static char serial[13];
    hakit::esp::serialNumber(serial);
    discovery = hakit::makeDiscoverySource(HA_TOPIC_DISCOVERY, kDiscoveryPayload, sizeof kDiscoveryPayload - 1, serial);
    port.begin(MQTT_HOST, MQTT_PORT);
    hakit::esp::setTcpTimeout(sock, TCP_TIMEOUT_MS);
    sock.setCancel(StepperHal::buttonWaiting);
    mqtt.setCallback([](char* topic, uint8_t* payload, size_t length) { mqttLink.onMessage(topic, payload, length); });
    stepper.begin(planner);
}

static void safeModeLoop(uint32_t now) {
    digitalWrite(PIN_LED, (now / 100) % 2);
    if (!safeMode.safeModeExpired(now, SAFE_MODE_MS)) return;
    safeMode.clear();
    StepperHal::driverOff();
    ESP.restart();
}

void loop() {
    const uint32_t now = millis();
    const bool networkUp = WiFi.status() == WL_CONNECTED;
    if (safeMode.safeMode()) {
        ArduinoOTA.handle();
        if (wifi().poll(now, networkUp)) joinWifi();
        safeModeLoop(now);
        return;
    }
    safeMode.poll(now);
    app.loop(now, networkUp, StepperHal::upButton(), StepperHal::downButton());

    // All of this can block for a while: only at rest. An update that arrives during a move waits
    if (app.idle()) {
        ArduinoOTA.handle();
        if (wifi().poll(now, networkUp)) joinWifi();
        if (wifi().shouldRetryPreferred(now)) {        // on a fallback network for hours
            wifi().retryPreferred(now);
            joinWifi();
        }
        logChanges(networkUp);
    }

#ifdef TEST_CRASH_AFTER_S                              // hardware checks only: panic() in loop()
    if (now > TEST_CRASH_AFTER_S * 1000UL) panic();
#endif
}
