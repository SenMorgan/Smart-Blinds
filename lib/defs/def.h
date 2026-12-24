/**
 * @file def.h
 * @author SenMorgan https://github.com/SenMorgan
 * @date 2021-09-01
 *
 * @copyright Copyright (c) 2021 Sen Morgan
 *
 * Identity, settings and pins. Macros only: the discovery macros and C files can use them.
 */
#pragma once

// Identity. A second unit overrides these three in platformio_override.ini
#ifndef HAKIT_SLUG
#define HAKIT_SLUG          "smart-blinds"
#endif
#ifndef HAKIT_DEVICE_ID
#define HAKIT_DEVICE_ID     "smart_blinds"
#endif
#ifndef BLINDS_DEVICE_NAME
#define BLINDS_DEVICE_NAME  "Smart Blinds"
#endif
#define HAKIT_DEVICE_CLASS  'M'
#define HAKIT_FW_VERSION    "2.0.0"
#define HAKIT_REPO_URL      "https://github.com/SenMorgan/Smart-Blinds"

// Personal settings come from platformio_override.ini. The empty defaults make a missing one
// reach the message of HAKIT_REQUIRE_STRING instead of "not declared"
#ifndef WIFI_SSID
#define WIFI_SSID ""
#endif
#ifndef WIFI_PASSWORD
#define WIFI_PASSWORD ""
#endif
#ifndef WIFI_SSID_2
#define WIFI_SSID_2 ""
#endif
#ifndef WIFI_PASSWORD_2
#define WIFI_PASSWORD_2 ""
#endif
#ifndef MQTT_HOST
#define MQTT_HOST ""
#endif
#ifndef MQTT_PORT
#define MQTT_PORT 0
#endif
#ifndef MQTT_PASSWORD
#define MQTT_PASSWORD ""
#endif
#ifndef OTA_PASSWORD
#define OTA_PASSWORD ""
#endif

// Decision: the network that 1.x stored in the SDK's flash area is the last WiFi candidate,
// so a wrong build-time network leaves the device reachable for OTA. Set to 0 once the device has
// settled on its final network
#ifndef BLINDS_WIFI_STORED_FALLBACK
#define BLINDS_WIFI_STORED_FALLBACK 1
#endif

#define TCP_TIMEOUT_MS      2000
#define SAFE_MODE_MS        600000        // then a restart tries the normal firmware again

// Stepper driver
#define PIN_STEP            5             // D1
#define PIN_DIR             4             // D2, HIGH = opening
#define PIN_ENABLE          0             // D3, active LOW; pulled up on the board, so off in a reset
// Other pins
#define PIN_LED             2             // D4, active LOW
#define PIN_BUTTON_UP       12            // D6, HIGH = pressed
#define PIN_BUTTON_DOWN     13            // D7, HIGH = pressed
