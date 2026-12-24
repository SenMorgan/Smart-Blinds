#include <unity.h>

#include "settings.h"

using namespace blinds;

void setUp() {}
void tearDown() {}

static Settings with(void (*change)(Settings&)) {
    Settings s = kDefaultSettings;
    change(s);
    return s;
}

static void defaults_are_valid() { TEST_ASSERT_TRUE(valid(kDefaultSettings)); }

static void every_field_is_checked_at_both_ends() {
    TEST_ASSERT_FALSE(valid(with([](Settings& s) { s.maxPosition = 999; })));
    TEST_ASSERT_FALSE(valid(with([](Settings& s) { s.maxPosition = 10000001; })));
    TEST_ASSERT_FALSE(valid(with([](Settings& s) { s.maxSpeed = 99; })));
    TEST_ASSERT_FALSE(valid(with([](Settings& s) { s.maxSpeed = 5001; })));
    TEST_ASSERT_FALSE(valid(with([](Settings& s) { s.acceleration = 99; })));
    TEST_ASSERT_FALSE(valid(with([](Settings& s) { s.acceleration = 20001; })));
    TEST_ASSERT_FALSE(valid(with([](Settings& s) { s.correctStep = 99; })));
    TEST_ASSERT_FALSE(valid(with([](Settings& s) { s.correctStep = 10001; })));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(defaults_are_valid);
    RUN_TEST(every_field_is_checked_at_both_ends);
    return UNITY_END();
}
