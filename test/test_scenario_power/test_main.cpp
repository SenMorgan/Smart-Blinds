#include <algorithm>
#include <initializer_list>

#include <unity.h>

#include "boot_guard.h"
#include "app.h"                                       // PlatformIO finds libraries only through this file
#include "ha_discovery.h"
#include "sim.h"

void setUp() {}
void tearDown() {}

static void expectUnknownAndRefusing(Sim& s, const char* reason) {
    TEST_ASSERT_FALSE(s.known());
    s.online();
    EXPECT_TEXT("(nothing)", s.kept(kPosition));
    TEST_ASSERT_FALSE(s.broker.has(kPosition, "None"));
    EXPECT_TEXT("None", s.kept(kState));
    TEST_ASSERT_TRUE(s.documentHas("\"reference_needed\":\"ON\""));
    TEST_ASSERT_TRUE_MESSAGE(s.documentHas(reason), s.last(kDocument).c_str());
    const size_t states = s.broker.count(kState);
    s.command(kSet, "OPEN");
    s.command(kSet, "CLOSE");
    s.command(kPositionSet, "50");
    s.run(3000);
    TEST_ASSERT_EQUAL(0, s.driver().arms);
    TEST_ASSERT_EQUAL(states + 3, s.broker.count(kState));
}

static void power_loss_while_moving_is_unknown() {
    Sim s;
    s.boot();
    s.online();
    s.command(kSet, "OPEN");
    s.run(10000);
    s.powerLoss();
    expectUnknownAndRefusing(s, "\"stop_reason\":\"restart\"");
}

static void power_loss_while_holding_is_unknown() {
    Sim s;
    s.boot();
    s.online();
    s.command(kPositionSet, "10");
    TEST_ASSERT_TRUE(s.runUntil(Phase::Holding));
    s.powerLoss();
    expectUnknownAndRefusing(s, "\"stop_reason\":\"restart\"");
}

// "external" is also what a short dip of the supply can look like, with the RTC memory intact.
static void reset_while_the_motor_is_on_is_unknown() {
    for (const char* reason : {"external", "watchdog", "exception", "software"}) {
        for (Phase phase : {Phase::Moving, Phase::Holding}) {
            Sim s;
            s.boot();
            s.online();
            s.command(kPositionSet, "10");
            TEST_ASSERT_TRUE(s.runUntil(phase));
            s.run(1000);
            TEST_ASSERT_TRUE(s.phase() == phase);
            s.reset(reason);
            s.run(30000);
            expectUnknownAndRefusing(s, "\"stop_reason\":\"restart\"");
            s.reset(reason);                           // a second reset, at rest, does not make it known
            TEST_ASSERT_FALSE(s.known());
        }
    }
}

static void repeated_resets_in_motion_never_give_a_known_position() {
    Sim s;
    s.boot();
    for (int i = 0; i < 5; ++i) {
        s.online();
        s.command(kSet, "OPEN");
        s.command("smart-blinds/correct_up/set", "PRESS");
        s.run(300);
        s.reset("external");
        TEST_ASSERT_FALSE(s.known());
    }
}

static void reset_at_rest_keeps_the_position() {
    Sim s(true, 52000);
    s.boot();
    s.online();
    s.reset();
    TEST_ASSERT_TRUE(s.known());
    TEST_ASSERT_EQUAL(52000, s.motion().position());
}

static void power_loss_at_rest_keeps_the_position() {
    Sim s;
    s.boot();
    s.online();
    s.command(kPositionSet, "10");
    s.runUntil(Phase::Idle);
    s.powerLoss();
    TEST_ASSERT_TRUE(s.known());
    TEST_ASSERT_EQUAL(10400, s.motion().position());
    s.run(30000);
    TEST_ASSERT_EQUAL(0, s.driver().arms);
}

static void unknown_survives_moves_and_resets() {
    Sim s(false);
    s.boot();
    s.online();
    s.command("smart-blinds/correct_up/set", "PRESS");
    s.runUntil(Phase::Idle);
    TEST_ASSERT_FALSE(s.known());
    s.reset();
    TEST_ASSERT_FALSE(s.known());
    s.powerLoss();
    TEST_ASSERT_FALSE(s.known());
}

static void first_boot_converts_the_1x_settings_and_asks_for_a_reference() {
    Sim s(false);
    const LegacyImage image = makeLegacyImage(52000, 7, 98000, 1500.0f, 1800.0f, 1000, 0);
    std::copy(image.begin(), image.end(), s.eeprom.begin());
    s.boot("software");
    TEST_ASSERT_EQUAL(1, s.settingsFlash.writeCount);
    TEST_ASSERT_EQUAL(1, s.positionFlash.writeCount);
    s.run(12000);
    EXPECT_TEXT("98000", s.kept("smart-blinds/max_position/state"));
    EXPECT_TEXT("1500", s.kept("smart-blinds/max_speed/state"));
    expectUnknownAndRefusing(s, "\"storage_status\":\"migrated\"");
    s.powerLoss();
    expectUnknownAndRefusing(s, "\"storage_status\":\"ok\"");
    TEST_ASSERT_EQUAL(1, s.settingsFlash.writeCount);
    TEST_ASSERT_EQUAL(1, s.positionFlash.writeCount);
    TEST_ASSERT_TRUE(std::equal(image.begin(), image.end(), s.eeprom.begin()));
    s.command("smart-blinds/set_closed/set", "PRESS");       // the owner sees it closed
    s.powerLoss();
    TEST_ASSERT_TRUE(s.known());
    TEST_ASSERT_EQUAL(0, s.motion().position());
    s.online();
    s.command(kSet, "OPEN");
    s.runUntil(Phase::Idle);
    TEST_ASSERT_EQUAL(98000, s.motor());
}

static void a_power_cut_in_the_middle_of_the_conversion() {
    Sim s(false);
    const LegacyImage image = makeLegacyImage(52000, 7, 98000, 1500.0f, 1800.0f, 1000, 0);
    std::copy(image.begin(), image.end(), s.eeprom.begin());
    s.settingsFlash.failWrites = true;                 // the position is stored, the settings are not
    s.boot();
    s.settingsFlash.failWrites = false;
    s.powerLoss();
    TEST_ASSERT_EQUAL(98000, s.motion().settings().maxPosition);
    TEST_ASSERT_FALSE(s.known());
}

static void a_run_of_1x_in_between_needs_a_reference() {
    Sim s(true, 52000);
    s.boot();
    s.die();
    const LegacyImage image = makeLegacyImage(0, 8, 104000, 2000.0f, 1800.0f, 1000, 0);
    std::copy(image.begin(), image.end(), s.eeprom.begin());
    s.boot("software");
    expectUnknownAndRefusing(s, "\"storage_status\":\"ok\"");
}

static void erased_everything_gives_defaults_and_unknown() {
    Sim s(false);
    s.boot();
    TEST_ASSERT_EQUAL(0, s.settingsFlash.writeCount + s.positionFlash.writeCount);
    TEST_ASSERT_EQUAL(104000, s.motion().settings().maxPosition);
    expectUnknownAndRefusing(s, "\"storage_status\":\"defaults\"");
    s.command("smart-blinds/max_position/set", "104000");      // confirmed by the owner
    s.run(6000);
    TEST_ASSERT_TRUE(s.documentHas("\"storage_status\":\"ok\""));
}

static void corrupt_settings_make_the_position_unknown() {
    Sim s(true, 52000);
    s.settingsFlash.corrupt(0, 20);
    s.settingsFlash.corrupt(1, 20);
    s.boot();
    expectUnknownAndRefusing(s, "\"storage_status\":\"defaults\"");
}

static void corrupt_position_is_unknown() {
    Sim s(true, 52000);
    s.positionFlash.corrupt(0, 20);
    s.positionFlash.corrupt(1, 20);
    s.boot();
    expectUnknownAndRefusing(s, "\"storage_status\":\"ok\"");
}

static void a_failed_write_ahead_refuses_the_move() {
    Sim s;
    s.boot();
    s.online();
    s.positionFlash.failWrites = true;
    s.command(kSet, "OPEN");
    s.run(2000);
    TEST_ASSERT_EQUAL(0, s.driver().arms);
    TEST_ASSERT_FALSE(s.driver().enabled);
    TEST_ASSERT_TRUE(s.documentHas("\"storage_status\":\"error\""));
    EXPECT_TEXT("stopped", s.kept(kState));
}

static void flash_budget() {
    Sim s;
    s.boot();
    s.online();
    TEST_ASSERT_EQUAL(0, s.positionFlash.writeCount + s.settingsFlash.writeCount);
    s.command(kSet, "OPEN");
    s.runUntil(Phase::Idle);
    TEST_ASSERT_EQUAL(2, s.positionFlash.writeCount);
    s.run(3000000);                                    // ten heartbeats
    s.reset();
    s.powerLoss();
    s.online();
    TEST_ASSERT_EQUAL(2, s.positionFlash.writeCount);
    TEST_ASSERT_EQUAL(0, s.settingsFlash.writeCount);
}

static bool bootGuard(FakeRtc& rtc, const char* reason) {
    hakit::SafeModeCounter counter(rtc);
    return blinds::beginBootGuard(counter, rtc, reason, 0);
}

static void three_crashes_enter_safe_mode() {
    FakeRtc rtc(blinds::kRtcSafeModeBytes);
    const uint32_t foreign = 1;                        // a record of other firmware must not disable it
    hakit::saveBlob(rtc, 0x12345678, 1, foreign);
    TEST_ASSERT_FALSE(bootGuard(rtc, "exception"));
    TEST_ASSERT_FALSE(bootGuard(rtc, "watchdog"));
    TEST_ASSERT_TRUE(bootGuard(rtc, "exception"));
    TEST_ASSERT_FALSE(bootGuard(rtc, "software"));     // after an update
}

static void mains_flicker_does_not() {
    FakeRtc rtc(blinds::kRtcSafeModeBytes);
    for (int i = 0; i < 10; ++i) {
        rtc.powerLoss();
        TEST_ASSERT_FALSE(bootGuard(rtc, "power_on"));
        TEST_ASSERT_FALSE(bootGuard(rtc, "external"));
    }
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(power_loss_while_moving_is_unknown);
    RUN_TEST(power_loss_while_holding_is_unknown);
    RUN_TEST(reset_while_the_motor_is_on_is_unknown);
    RUN_TEST(repeated_resets_in_motion_never_give_a_known_position);
    RUN_TEST(reset_at_rest_keeps_the_position);
    RUN_TEST(power_loss_at_rest_keeps_the_position);
    RUN_TEST(unknown_survives_moves_and_resets);
    RUN_TEST(first_boot_converts_the_1x_settings_and_asks_for_a_reference);
    RUN_TEST(a_power_cut_in_the_middle_of_the_conversion);
    RUN_TEST(a_run_of_1x_in_between_needs_a_reference);
    RUN_TEST(erased_everything_gives_defaults_and_unknown);
    RUN_TEST(corrupt_settings_make_the_position_unknown);
    RUN_TEST(corrupt_position_is_unknown);
    RUN_TEST(a_failed_write_ahead_refuses_the_move);
    RUN_TEST(flash_budget);
    RUN_TEST(three_crashes_enter_safe_mode);
    RUN_TEST(mains_flicker_does_not);
    return UNITY_END();
}
