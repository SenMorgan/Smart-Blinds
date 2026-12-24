#pragma once

// Everything Home Assistant learns about the blind, in one compile-time string in flash. rssi,
// restart_reason and uptime come from HA_BEGIN. contract/discovery.json pins the result: keys,
// unique ids and default entity ids are frozen. Include in ONE translation unit.

#include "def.h"
#include "migration_ids.h"

#include <hakit/config_check.h>
#include <hakit/discovery.h>
#include <hakit/discovery_macros.h>

HAKIT_CHECK_IDS();
HAKIT_DISCOVERY(kDiscoveryPayload,
    HA_BEGIN(BLINDS_DEVICE_NAME, "SenMorgan (DIY)", "D1 mini + A4988 + 28BYJ-48", "rev1")
    HA_COVER(HA_NAME_NULL HA_DEV_CLA("shade"))
    HA_BINARY_SENSOR(reference_needed, HA_NAME("Reference needed") HA_DEV_CLA("problem") HA_DIAGNOSTIC)
    HA_SENSOR(stop_reason, HA_NAME("Last stop reason")
              HA_ENUM("\"none\",\"target\",\"command\",\"button\",\"loop_stall\",\"restart\"") HA_DIAGNOSTIC)
    HA_SENSOR(storage_status, HA_NAME("Storage status")
              HA_ENUM("\"ok\",\"migrated\",\"defaults\",\"error\"") HA_DIAGNOSTIC)
    HA_BUTTON(correct_up, HA_NAME("Correct zero up") HA_CONFIG HA_ICON("mdi:arrow-up-bold-box-outline"))
    HA_BUTTON(correct_down, HA_NAME("Correct zero down") HA_CONFIG HA_ICON("mdi:arrow-down-bold-box-outline"))
    HA_BUTTON(set_closed, HA_NAME("Set closed position") HA_CONFIG HA_ICON("mdi:arrow-collapse-down"))
    HA_NUMBER(correct_step, 100, 10000, 100, HA_NAME("Correct zero step") HA_CONFIG HA_ICON("mdi:arrow-expand-vertical"))
    HA_NUMBER(max_position, 1000, 10000000, 1, HA_NAME("Travel length") HA_CONFIG HA_MODE("box"))
    HA_NUMBER(max_speed, 100, 5000, 50, HA_NAME("Maximum speed") HA_CONFIG HA_MODE("box"))
    HA_NUMBER(acceleration, 100, 20000, 100, HA_NAME("Acceleration") HA_CONFIG HA_MODE("box"))
    HA_END);
