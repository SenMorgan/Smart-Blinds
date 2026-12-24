// A unit that keeps its 1.x entity ids.
#define LEGACY_OID_COVER "room"
#define LEGACY_OID_PREFIX "room_blinds"

#include <initializer_list>
#include <string.h>

#include <unity.h>

#include "ha_discovery.h"

void setUp() {}
void tearDown() {}

static void old_ids_are_kept() {
    for (const char* text : {
             "\"uniq_id\":\"smart_blinds_cover\",\"def_ent_id\":\"cover.room\"",
             "\"uniq_id\":\"smart_blinds_correct_up\",\"def_ent_id\":\"button.room_blinds_correct_up\"",
             "\"uniq_id\":\"smart_blinds_correct_down\",\"def_ent_id\":\"button.room_blinds_correct_down\"",
             "\"uniq_id\":\"smart_blinds_correct_step\",\"def_ent_id\":\"number.room_blinds_correct_step\"",
             "\"uniq_id\":\"smart_blinds_rssi\",\"def_ent_id\":\"sensor.room_blinds_rssi\"",
             "\"uniq_id\":\"smart_blinds_uptime\",\"def_ent_id\":\"sensor.smart_blinds_uptime\"",
             "\"uniq_id\":\"smart_blinds_set_closed\",\"def_ent_id\":\"button.smart_blinds_set_closed\""}) {
        TEST_ASSERT_NOT_NULL_MESSAGE(strstr(kDiscoveryPayload, text), text);
    }
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(old_ids_are_kept);
    return UNITY_END();
}
