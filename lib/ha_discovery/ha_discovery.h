/**************************************************************
 *  ha_discovery.h
 *
 *  Home Assistant MQTT device-based discovery payload.
 *
 *  The payload is a compile-time constant stored in flash (PROGMEM),
 *  so it costs no RAM and can never be built empty or half-built.
 *  It is streamed to the broker in small chunks (see publish_discovery()
 *  in main.cpp), so the PubSubClient buffer does not need to be enlarged.
 *
 *  Notes:
 *  - The MQTT base topic can be changed in the configuration portal, so the
 *    template uses HA_TOPIC_PLACEHOLDER ('@') which is replaced with the
 *    runtime base topic (e.g. "/blinds/") while streaming.
 *  - Topics are written in full instead of using "~": a root-level "~" is
 *    not inherited by the components in device-based discovery, only the
 *    shared options are (availability, payloads, state/command topic...).
 *  - unique_id values must stay exactly as they are: "bedroom_cover" matches
 *    the cover previously created from YAML and keeps its history.
 *
 *  Author: SenMorgan https://github.com/SenMorgan
 *
 ***************************************************************/

#ifndef HA_DISCOVERY_H
#define HA_DISCOVERY_H

#include <Arduino.h>
#include "def.h"

#define HA_DISCOVERY_TOPIC   "homeassistant/device/smart_blinds/config"
#define HA_STATUS_TOPIC      "homeassistant/status"
#define HA_STATUS_ONLINE     "online"
// replaced with the runtime MQTT base topic while streaming
#define HA_TOPIC_PLACEHOLDER '@'

#define HA_STR_(x) #x
#define HA_STR(x)  HA_STR_(x)

// Common part of every component: platform, name, unique_id, default_entity_id
#define HA_CMP(key, platform, name, uniq_id, entity_id) \
    "\"" key "\":{"                                     \
    "\"p\":\"" platform "\","                           \
    "\"name\":" name ","                                \
    "\"uniq_id\":\"" uniq_id "\","                      \
    "\"default_entity_id\":\"" entity_id "\""

#define HA_CONFIG     ",\"ent_cat\":\"config\""
#define HA_DIAGNOSTIC ",\"ent_cat\":\"diagnostic\""

// clang-format off
#define HA_DISCOVERY_JSON                                                                   \
    "{"                                                                                     \
    "\"dev\":{"                                                                             \
        "\"ids\":[\"smart_blinds\"],"                                                       \
        "\"name\":\"Bedroom Blinds\","                                                      \
        "\"mf\":\"SenMorgan (DIY)\","                                                       \
        "\"mdl\":\"Smart Blinds\","                                                         \
        "\"sw\":\"" FIRMWARE_VERSION "\","                                                  \
        "\"sa\":\"Bedroom\""                                                                \
    "},"                                                                                    \
    "\"o\":{\"name\":\"smart-blinds\",\"sw\":\"" FIRMWARE_VERSION "\"},"                    \
    /* Shared by all components */                                                          \
    "\"avty_t\":\"@" MQTT_AVAILABILITY_TOPIC "\","                                          \
    "\"pl_avail\":\"" MQTT_AVAILABILITY_MESSAGE "\","                                       \
    "\"pl_not_avail\":\"" MQTT_WILL_MESSAGE "\","                                           \
    "\"cmps\":{"                                                                            \
        HA_CMP("cover", "cover", "null", "bedroom_cover", "cover.bedroom")                  \
            ",\"dev_cla\":\"shade\""                                                        \
            ",\"cmd_t\":\"@" MQTT_CMD_TOPIC "\""                                            \
            ",\"set_pos_t\":\"@" MQTT_SET_POSITION_TOPIC "\""                               \
            ",\"pos_t\":\"@" MQTT_PUBLISH_TOPIC "\""                                        \
            ",\"stat_t\":\"@" MQTT_STATE_TOPIC "\""                                         \
            ",\"pl_open\":\"" MQTT_CMD_OPEN "\""                                            \
            ",\"pl_cls\":\"" MQTT_CMD_CLOSE "\""                                            \
            ",\"pl_stop\":\"" MQTT_CMD_STOP "\""                                            \
            ",\"pos_open\":100,\"pos_clsd\":0,\"opt\":false},"                              \
        HA_CMP("correct_up", "button", "\"Correct Zero Up\"",                               \
               "smart_blinds_correct_up", "button.bedroom_blinds_correct_up")               \
            ",\"cmd_t\":\"@" MQTT_CMD_TOPIC "\""                                            \
            ",\"pl_prs\":\"" MQTT_CMD_CORRECT_UP "\""                                       \
            HA_CONFIG ",\"ic\":\"mdi:arrow-up-bold-box-outline\"},"                         \
        HA_CMP("correct_down", "button", "\"Correct Zero Down\"",                           \
               "smart_blinds_correct_down", "button.bedroom_blinds_correct_down")           \
            ",\"cmd_t\":\"@" MQTT_CMD_TOPIC "\""                                            \
            ",\"pl_prs\":\"" MQTT_CMD_CORRECT_DOWN "\""                                     \
            HA_CONFIG ",\"ic\":\"mdi:arrow-down-bold-box-outline\"},"                       \
        HA_CMP("correct_step", "number", "\"Correct Zero Step\"",                           \
               "smart_blinds_correct_step", "number.bedroom_blinds_correct_step")           \
            ",\"cmd_t\":\"@" MQTT_CORRECT_STEP_SET_TOPIC "\""                               \
            ",\"stat_t\":\"@" MQTT_CORRECT_STEP_TOPIC "\""                                  \
            ",\"mode\":\"slider\""                                                          \
            ",\"min\":" HA_STR(CORRECTION_STEP_MIN)                                         \
            ",\"max\":" HA_STR(CORRECTION_STEP_MAX)                                         \
            ",\"step\":" HA_STR(CORRECTION_STEP_STEP)                                       \
            HA_CONFIG ",\"ic\":\"mdi:arrow-expand-vertical\"},"                             \
        HA_CMP("uptime", "sensor", "\"Uptime\"",                                            \
               "smart_blinds_uptime", "sensor.bedroom_blinds_uptime")                       \
            ",\"stat_t\":\"@" MQTT_UPTIME_TOPIC "\""                                        \
            ",\"dev_cla\":\"duration\",\"unit_of_meas\":\"s\""                              \
            HA_DIAGNOSTIC "},"                                                              \
        HA_CMP("rssi", "sensor", "\"Wi-Fi Signal\"",                                        \
               "smart_blinds_rssi", "sensor.bedroom_blinds_rssi")                           \
            ",\"stat_t\":\"@" MQTT_RSSI_TOPIC "\""                                          \
            ",\"dev_cla\":\"signal_strength\",\"unit_of_meas\":\"dBm\""                     \
            ",\"stat_cla\":\"measurement\""                                                 \
            HA_DIAGNOSTIC "}"                                                               \
    "}"                                                                                     \
    "}"
// clang-format on

static const char HA_DISCOVERY_PAYLOAD[] PROGMEM = HA_DISCOVERY_JSON;

// Guard against ever publishing an empty retained config (it deletes the device in HA)
static_assert(sizeof(HA_DISCOVERY_PAYLOAD) > 1000, "Discovery payload looks truncated");

#endif /* HA_DISCOVERY_H */
