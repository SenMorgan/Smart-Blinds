#include <initializer_list>
#include <stdio.h>
#include <string.h>

#include <unity.h>

#include <hakit/testing/golden.h>

#include "commands.h"
#include "ha_discovery.h"

void setUp() {}
void tearDown() {}

static bool has(const char* text) { return strstr(kDiscoveryPayload, text) != nullptr; }

static void matches_golden() {
    TEST_ASSERT_TRUE(hakit::testing::matchesGolden("contract/discovery.json", kDiscoveryPayload, sizeof kDiscoveryPayload - 1));
}

static void fourteen_components() {
    int count = 0;
    for (const char* p = kDiscoveryPayload; (p = strstr(p, "\"uniq_id\":\"smart_blinds_")) != nullptr; ++p) ++count;
    TEST_ASSERT_EQUAL(14, count);
}

static void nothing_personal() {
    for (const char* word : {"edroom", "\"sa\"", "\"blinds/", "\"/blinds/"}) TEST_ASSERT_FALSE_MESSAGE(has(word), word);
}

// The ranges Home Assistant shows and the ranges the parser accepts are written in two places.
static void ranges_agree_with_the_parser() {
    char text[64];
    const struct { const char* key; blinds::Range range; } all[] = {
        {"correct_step", blinds::kCorrectStepRange}, {"max_position", blinds::kMaxPositionRange},
        {"max_speed", blinds::kMaxSpeedRange}, {"acceleration", blinds::kAccelerationRange}};
    for (const auto& n : all) {
        snprintf(text, sizeof text, "\"%s\":{", n.key);
        const char* component = strstr(kDiscoveryPayload, text);
        TEST_ASSERT_NOT_NULL(component);
        snprintf(text, sizeof text, "\"min\":%ld,\"max\":%ld,", n.range.lo, n.range.hi);
        const char* range = strstr(component, text);
        TEST_ASSERT_NOT_NULL_MESSAGE(range, n.key);
        TEST_ASSERT_TRUE(range < strchr(component, '}'));
    }
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(matches_golden);
    RUN_TEST(fourteen_components);
    RUN_TEST(nothing_personal);
    RUN_TEST(ranges_agree_with_the_parser);
    return UNITY_END();
}
