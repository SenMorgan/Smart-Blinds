#include <math.h>
#include <unity.h>

#include "legacy_image.h"
#include "settings.h"

using namespace blinds;

static Settings s;
static PositionRecord p;

void setUp() {
    s = Settings{1, 1, 1, 1, 0};
    memset(&p, 0x55, sizeof p);
}
void tearDown() {}

static bool convert(const LegacyImage& image) { return convertLegacy(image.data(), s, p, true); }

static void converts_a_plain_image() {
    TEST_ASSERT_TRUE(convert(makeLegacyImage(52000, 7, 98000, 1500.0f, 1200.0f, 500, 0)));
    TEST_ASSERT_EQUAL(98000, s.maxPosition);
    TEST_ASSERT_EQUAL(1500, s.maxSpeed);
    TEST_ASSERT_EQUAL(1200, s.acceleration);
    TEST_ASSERT_EQUAL(500, s.correctStep);
    TEST_ASSERT_EQUAL(52000, p.position);
    TEST_ASSERT_EQUAL(1, p.known);
    TEST_ASSERT_EQUAL(0, p.inMotion);
    TEST_ASSERT_EQUAL(0, p.direction);
}

static void the_position_of_1x_is_not_trusted_by_default() {
    TEST_ASSERT_TRUE(convertLegacy(makeLegacyImage(52000, 7, 98000, 1500.0f, 1200.0f, 500, 0).data(), s, p));
    TEST_ASSERT_EQUAL(98000, s.maxPosition);
    TEST_ASSERT_EQUAL(0, p.known);
}

static void unknown_marker_gives_unknown_position() {
    TEST_ASSERT_TRUE(convert(makeLegacyImage(52000, 7, 98000, 1500, 1200, 500, kLegacyUnknownMarker)));
    TEST_ASSERT_EQUAL(0, p.known);
}

static void erased_flash_is_rejected() {
    LegacyImage image;
    image.fill(0xFF);
    TEST_ASSERT_FALSE(convert(image));
    TEST_ASSERT_EQUAL(1, s.maxPosition);
}

static void zero_filled_image_is_rejected() {
    LegacyImage image;
    image.fill(0);
    TEST_ASSERT_FALSE(convert(image));
}

static void nan_speed_becomes_default() {
    TEST_ASSERT_TRUE(convert(makeLegacyImage(0, 7, 98000, NAN, 1200, 500, 0)));
    TEST_ASSERT_EQUAL(2000, s.maxSpeed);
    TEST_ASSERT_EQUAL(98000, s.maxPosition);
    TEST_ASSERT_EQUAL(1200, s.acceleration);
    TEST_ASSERT_EQUAL(500, s.correctStep);
}

static void values_above_the_new_ranges_become_defaults() {
    TEST_ASSERT_TRUE(convert(makeLegacyImage(0, 7, 98000, 8000, 50000, 500, 0)));
    TEST_ASSERT_EQUAL(2000, s.maxSpeed);
    TEST_ASSERT_EQUAL(1800, s.acceleration);
}

static void pre_1_1_image_without_correct_step() {
    TEST_ASSERT_TRUE(convert(makeLegacyImage(52000, 7, 98000, 1500, 1200, 0, 0)));
    TEST_ASSERT_EQUAL(1000, s.correctStep);
    TEST_ASSERT_EQUAL(52000, p.position);
}

static void position_out_of_range_is_unknown() {
    TEST_ASSERT_TRUE(convert(makeLegacyImage(0xF0000000, 7, 98000, 1500, 1200, 500, 0)));
    TEST_ASSERT_EQUAL(0, p.known);
    TEST_ASSERT_EQUAL(0, p.position);
}

static void position_above_travel_is_kept_known() {
    TEST_ASSERT_TRUE(convert(makeLegacyImage(105000, 7, 104000, 2000, 1800, 1000, 0)));
    TEST_ASSERT_EQUAL(1, p.known);
    TEST_ASSERT_EQUAL(105000, p.position);
}

static void position_without_a_valid_travel_is_unknown() {
    TEST_ASSERT_TRUE(convert(makeLegacyImage(52000, 7, -1, 2000, 1800, 1000, 0)));
    TEST_ASSERT_EQUAL(104000, s.maxPosition);
    TEST_ASSERT_EQUAL(0, p.known);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(converts_a_plain_image);
    RUN_TEST(the_position_of_1x_is_not_trusted_by_default);
    RUN_TEST(unknown_marker_gives_unknown_position);
    RUN_TEST(erased_flash_is_rejected);
    RUN_TEST(zero_filled_image_is_rejected);
    RUN_TEST(nan_speed_becomes_default);
    RUN_TEST(values_above_the_new_ranges_become_defaults);
    RUN_TEST(pre_1_1_image_without_correct_step);
    RUN_TEST(position_out_of_range_is_unknown);
    RUN_TEST(position_above_travel_is_kept_known);
    RUN_TEST(position_without_a_valid_travel_is_unknown);
    return UNITY_END();
}
