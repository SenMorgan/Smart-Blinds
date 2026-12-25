#include <initializer_list>
#include <stdlib.h>

#include <unity.h>

#include "app.h"                                       // PlatformIO finds libraries only through this file
#include "ha_discovery.h"
#include "sim.h"

void setUp() {}
void tearDown() {}

static const int32_t kTravel = 104000;

static void full_move_publishes_in_order() {
    Sim s;
    s.boot();
    s.online();
    s.broker.clearLog();
    s.broker.publishFrom(kSet, "OPEN");
    TEST_ASSERT_TRUE(s.runUntil(Phase::Moving, 10));
    TEST_ASSERT_TRUE(s.runUntil(Phase::Holding));
    TEST_ASSERT_EQUAL(0, s.broker.count(kDocument));
    s.run(10);
    EXPECT_TEXT("opening", s.broker.log.at(0).topic == kState ? s.broker.log.at(0).payload : s.broker.log.at(1).payload);
    int before = -1;
    for (const Message& m : s.broker.log) {
        if (m.topic != kPosition) continue;
        const int percent = atoi(m.payload.c_str());
        TEST_ASSERT_TRUE(percent >= before);
        before = percent;
        TEST_ASSERT_TRUE(m.retained);
    }
    TEST_ASSERT_EQUAL(100, before);
    const size_t n = s.broker.log.size();
    EXPECT_TEXT("smart-blinds/cover/position 100", s.broker.log.at(n - 2).topic + " " + s.broker.log.at(n - 2).payload);
    EXPECT_TEXT("smart-blinds/cover/state stopped", s.broker.log.at(n - 1).topic + " " + s.broker.log.at(n - 1).payload);
    TEST_ASSERT_EQUAL(kTravel, s.motor());
    TEST_ASSERT_TRUE(s.runUntil(Phase::Idle, 2100));
    TEST_ASSERT_FALSE(s.driver().enabled);
    s.run(10);
    TEST_ASSERT_TRUE(s.documentHas("\"stop_reason\":\"target\""));
    TEST_ASSERT_EQUAL(0, s.driver().faults);
    s.command(kSet, "CLOSE");
    s.runUntil(Phase::Idle);
    TEST_ASSERT_EQUAL(0, s.motor());
    EXPECT_TEXT("0", s.kept(kPosition));
}

static void position_at_most_once_per_second() {
    Sim s;
    s.boot();
    s.online();
    s.command(kSet, "OPEN");
    uint32_t lastAt = 0;
    size_t seen = s.broker.count(kPosition);
    while (s.phase() == Phase::Moving) {
        s.run(1);
        const size_t count = s.broker.count(kPosition);
        if (count == seen || s.phase() != Phase::Moving) continue;
        TEST_ASSERT_EQUAL(seen + 1, count);
        if (lastAt != 0) TEST_ASSERT_TRUE(s.clock.now() - lastAt >= 1000);
        lastAt = s.clock.now();
        seen = count;
    }
    TEST_ASSERT_TRUE(seen > 40);
}

static void stop_then_new_command() {
    Sim s;
    s.boot();
    s.online();
    s.command(kSet, "OPEN");
    s.run(5000);
    s.command(kSet, "STOP");
    TEST_ASSERT_TRUE(s.runUntil(Phase::Holding, 1300));
    const int32_t stoppedAt = s.motor();
    s.run(500);
    TEST_ASSERT_EQUAL(stoppedAt, s.motor());
    s.command(kSet, "CLOSE");                          // while holding
    TEST_ASSERT_TRUE(s.phase() == Phase::Moving);
    s.runUntil(Phase::Idle);
    TEST_ASSERT_EQUAL(0, s.motor());
    TEST_ASSERT_EQUAL(0, s.driver().faults);
}

static void set_position() {
    Sim s;
    s.boot();
    s.online();
    s.command(kPositionSet, "50");
    s.runUntil(Phase::Idle);
    TEST_ASSERT_EQUAL(kTravel / 2, s.motor());
    s.run(10);
    EXPECT_TEXT("50", s.kept(kPosition));
}

static void invalid_commands_are_refused_and_the_state_repeated() {
    Sim s(true, 52000);
    s.boot();
    s.online();
    for (const char* bad : {"250", "abc", "", "-1", "50.5"}) {
        const size_t positions = s.broker.count(kPosition), states = s.broker.count(kState);
        s.command(kPositionSet, bad);
        TEST_ASSERT_EQUAL_MESSAGE(positions + 1, s.broker.count(kPosition), bad);
        TEST_ASSERT_EQUAL(states + 1, s.broker.count(kState));
        EXPECT_TEXT("50", s.last(kPosition));
    }
    s.command(kSet, "open");
    TEST_ASSERT_EQUAL(0, s.driver().arms);
}

static void a_correction_moves_1000_steps_and_keeps_the_percent() {
    Sim s(true, 52000);
    s.boot();
    s.online();
    s.command("smart-blinds/correct_up/set", "PRESS");
    s.runUntil(Phase::Idle);
    TEST_ASSERT_EQUAL(53000, s.motor());
    TEST_ASSERT_EQUAL(52000, s.motion().position());
    s.command("smart-blinds/correct_down/set", "PRESS");
    s.runUntil(Phase::Idle);
    TEST_ASSERT_EQUAL(52000, s.motor());
    EXPECT_TEXT("50", s.kept(kPosition));
}

static void a_correction_waits_for_the_end_of_the_move() {
    Sim s;
    s.boot();
    s.online();
    s.command(kPositionSet, "10");
    s.command("smart-blinds/correct_up/set", "PRESS");
    s.runUntil(Phase::Idle);
    TEST_ASSERT_EQUAL(kTravel / 10 + 1000, s.motor());
    TEST_ASSERT_EQUAL(kTravel / 10, s.motion().position());
}

static void numbers_are_stored_and_survive_a_power_cut() {
    Sim s;
    s.boot();
    s.online();
    s.command("smart-blinds/max_position/set", "98000");
    s.command("smart-blinds/max_speed/set", "1500");
    EXPECT_TEXT("98000", s.kept("smart-blinds/max_position/state"));
    s.run(4900);
    TEST_ASSERT_EQUAL(0, s.settingsFlash.writeCount);
    s.run(200);
    TEST_ASSERT_EQUAL(1, s.settingsFlash.writeCount);
    s.command("smart-blinds/max_speed/set", "1500");
    s.run(6000);
    TEST_ASSERT_EQUAL(1, s.settingsFlash.writeCount);
    s.powerLoss();
    TEST_ASSERT_EQUAL(98000, s.motion().settings().maxPosition);
    TEST_ASSERT_EQUAL(1500, s.motion().settings().maxSpeed);
    TEST_ASSERT_TRUE(s.app().storageStatus() == blinds::StorageStatus::Ok);
}

static void a_number_is_refused_while_moving() {
    Sim s;
    s.boot();
    s.online();
    s.command(kSet, "OPEN");
    const size_t before = s.broker.count("smart-blinds/max_speed/state");
    s.command("smart-blinds/max_speed/set", "500");
    TEST_ASSERT_EQUAL(before + 1, s.broker.count("smart-blinds/max_speed/state"));
    EXPECT_TEXT("2000", s.last("smart-blinds/max_speed/state"));
    s.runUntil(Phase::Idle);
    s.run(6000);
    TEST_ASSERT_EQUAL(0, s.settingsFlash.writeCount);
    s.command("smart-blinds/max_position/set", "1000");      // below the present position
    EXPECT_TEXT("104000", s.last("smart-blinds/max_position/state"));
}

static void wall_buttons_known() {
    Sim s;
    s.boot();
    s.online();
    s.press(&Sim::up);
    TEST_ASSERT_TRUE(s.phase() == Phase::Moving);
    EXPECT_TEXT("opening", s.last(kState));
    s.run(3000);
    s.press(&Sim::down);                               // either button stops
    TEST_ASSERT_TRUE(s.runUntil(Phase::Idle, 4000));
    TEST_ASSERT_TRUE(s.motion().stopReason() == blinds::StopReason::Button);
    TEST_ASSERT_EQUAL(1, s.driver().arms);
    s.press(&Sim::down);                               // a new press, a new move
    s.run(1500);
    EXPECT_TEXT("closing", s.last(kState));
    s.runUntil(Phase::Idle);
    TEST_ASSERT_EQUAL(0, s.motor());
}

// What a person does when the blind runs into something: 30 presses in 24 s.
static void hammering_a_button_never_lets_the_blind_run_on() {
    Sim s(true, 104000);
    s.boot();
    s.online();
    uint32_t running = 0, longest = 0;
    for (int press = 0; press < 30; ++press) {
        const bool moving = s.phase() == Phase::Moving;
        const int arms = s.driver().arms;
        for (int ms = 0; ms < 800; ++ms) {
            s.down = ms < 200;
            s.run(1);
            running = s.driver().pulsing() ? running + 1 : 0;
            if (running > longest) longest = running;
        }
        if (moving) TEST_ASSERT_EQUAL_MESSAGE(arms, s.driver().arms, "a press while moving started a move");
    }
    TEST_ASSERT_TRUE(longest < 1800);                  // one pause between presses and the ramp down
}

// One push whose contact bounces at both ends is one press.
static void a_bouncing_contact_is_one_press() {
    for (uint32_t offset = 0; offset < 50; offset += 7) {
        Sim s;
        s.boot();
        s.online();
        s.run(offset);
        for (int push = 1; push <= 2; ++push) {        // the first starts, the second stops
            for (bool level : {true, false, true, false, true}) {
                s.up = level;
                s.run(level ? 13 : 9);
            }
            s.run(200);
            for (bool level : {false, true, false, true, false}) {
                s.up = level;
                s.run(level ? 60 : 9);                 // slow bounce, longer than a sample
            }
            s.run(400);
            TEST_ASSERT_EQUAL(1, s.driver().arms);
            if (push == 1) TEST_ASSERT_TRUE(s.motion().stopReason() == blinds::StopReason::None);
        }
        TEST_ASSERT_TRUE(s.runUntil(Phase::Idle, 5000));
        TEST_ASSERT_TRUE(s.motion().stopReason() == blinds::StopReason::Button);
        TEST_ASSERT_EQUAL(1, s.driver().arms);
    }
}

// A wall switch with two positions and no middle: one line is always HIGH, a flip lets go of it and
// closes the other one 15 ms later, with some bounce.
static void flip(Sim& s, bool up) {
    s.up = s.down = false;
    s.run(15);
    bool Sim::*line = up ? &Sim::up : &Sim::down;
    for (int i = 0; i < 3; ++i) {
        s.*line = true;
        s.run(2);
        s.*line = false;
        s.run(1);
    }
    s.*line = true;
}
static void bootWithSwitchDown(Sim& s) {
    s.down = true;
    s.boot();
    s.online();
}

static void a_two_position_switch_turns_the_blind_round() {
    for (uint32_t after = 200; after <= 900; after += 25) {
        Sim s(true, 52000);
        bootWithSwitchDown(s);
        flip(s, true);
        s.run(after);
        TEST_ASSERT_TRUE(s.motion().coverState() == blinds::CoverState::Opening);
        flip(s, false);
        s.run(2500);
        TEST_ASSERT_TRUE(s.motion().coverState() == blinds::CoverState::Closing);
        TEST_ASSERT_TRUE(s.runUntil(Phase::Idle));
        TEST_ASSERT_EQUAL(0, s.motor());
        TEST_ASSERT_EQUAL(0, s.motion().position());
        TEST_ASSERT_EQUAL(0, s.driver().faults);
    }
}

static void a_two_position_switch_stops_a_longer_move() {
    for (uint32_t after : {1200u, 1500u, 5000u}) {
        Sim s(true, 52000);
        bootWithSwitchDown(s);
        flip(s, true);
        s.run(after);
        const int arms = s.driver().arms;
        flip(s, false);
        TEST_ASSERT_TRUE(s.runUntil(Phase::Idle));
        s.run(5000);
        TEST_ASSERT_EQUAL(arms, s.driver().arms);
        TEST_ASSERT_TRUE(s.motion().stopReason() == blinds::StopReason::Button);
        TEST_ASSERT_EQUAL(s.motor(), s.motion().position());
        // The switch stands on "down" now: up and at once down again goes down
        flip(s, true);
        s.run(400);
        flip(s, false);
        TEST_ASSERT_TRUE(s.runUntil(Phase::Holding));
        TEST_ASSERT_EQUAL(0, s.motor());
    }
}

static void quick_flips_end_in_the_last_direction() {
    for (int flips = 2; flips <= 7; ++flips) {
        Sim s(true, 52000);
        bootWithSwitchDown(s);
        for (int i = 0; i < flips; ++i) {
            flip(s, i % 2 == 0);
            s.run(400);
        }
        TEST_ASSERT_TRUE(s.runUntil(Phase::Idle));
        TEST_ASSERT_EQUAL(flips % 2 ? kTravel : 0, s.motor());
        TEST_ASSERT_EQUAL(s.motor(), s.motion().position());
    }
}

static void a_flip_only_stops_a_move_it_did_not_start() {
    for (const char* command : {"OPEN", "CLOSE"}) for (bool down : {true, false}) {
        Sim s(true, 52000);
        s.up = !down;
        s.down = down;
        s.boot();
        s.online();
        s.command(kSet, command);
        s.run(300);
        const int arms = s.driver().arms;
        flip(s, down);
        TEST_ASSERT_TRUE(s.runUntil(Phase::Idle));
        s.run(3000);
        TEST_ASSERT_EQUAL(arms, s.driver().arms);
    }
}

static void a_command_ends_the_time_for_turning() {
    for (const char* command : {"STOP", "OPEN"}) {
        Sim s(true, 52000);
        bootWithSwitchDown(s);
        flip(s, true);
        s.run(300);
        s.command(kSet, command);
        flip(s, false);
        TEST_ASSERT_TRUE(s.runUntil(Phase::Idle));
        s.run(3000);
        TEST_ASSERT_TRUE(s.motor() > 52000);
        TEST_ASSERT_EQUAL(1, s.driver().arms);
    }
}

// loop() hangs while the motor runs, the switch is flipped meanwhile: nothing may start once it is back.
static void a_flip_in_a_blocked_loop_never_turns_late() {
    struct Case { uint32_t after, block, flipAt; };
    for (const Case& c : {Case{300, 2500, 100}, Case{300, 2500, 2300}, Case{300, 700, 400}, Case{1000, 1000, 500}, Case{950, 200, 60}, Case{980, 240, 200}}) {
        Sim s(true, 52000);
        bootWithSwitchDown(s);
        flip(s, true);
        s.run(100 + c.after);                          // the start takes up to 100 ms
        TEST_ASSERT_EQUAL(1, s.driver().arms);
        s.stall(c.flipAt);
        s.up = false;
        s.edges();
        s.stall(15);
        s.down = true;
        s.edges();
        s.stall(c.block - c.flipAt - 15);
        TEST_ASSERT_TRUE(s.runUntil(Phase::Idle));
        s.run(3000);
        TEST_ASSERT_EQUAL(1, s.driver().arms);
        TEST_ASSERT_EQUAL(s.motor(), s.motion().position());
        TEST_ASSERT_EQUAL(0, s.driver().faults);
    }
}

static void a_short_tap_never_turns_the_blind() {
    for (uint32_t length = 20; length <= 90; length += 5) {
        Sim s(true, 52000);
        s.boot();
        s.online();
        s.press(&Sim::up);
        s.press(&Sim::down, length);
        TEST_ASSERT_TRUE(s.runUntil(Phase::Idle));
        s.run(3000);
        TEST_ASSERT_EQUAL(1, s.driver().arms);
        TEST_ASSERT_TRUE(s.motion().stopReason() == blinds::StopReason::Button);
    }
}

static void a_held_button_does_not_disable_the_other() {
    for (bool Sim::*held : {&Sim::up, &Sim::down}) {
        bool Sim::*other = held == &Sim::up ? &Sim::down : &Sim::up;
        Sim s(true, 52000);
        s.boot();
        s.online();
        s.*held = true;                                // starts the blind and stays pressed
        s.run(2000);
        TEST_ASSERT_TRUE(s.phase() == Phase::Moving);
        s.press(other);
        TEST_ASSERT_TRUE(s.runUntil(Phase::Idle, 4000));
        TEST_ASSERT_TRUE(s.motion().stopReason() == blinds::StopReason::Button);
        s.press(other);                                // at rest, two buttons give no direction
        s.run(3000);
        TEST_ASSERT_EQUAL(1, s.driver().arms);
    }
}

static void a_short_tap_stops() {
    for (bool Sim::*tapped : {&Sim::up, &Sim::down}) for (bool stuck : {false, true})
        for (uint32_t blocked : {0, 1}) for (uint32_t phase = 0; phase < 50; phase += 3) {
            Sim s(true, 52000);
            s.*(tapped == &Sim::up ? &Sim::down : &Sim::up) = stuck;
            s.boot();
            s.online();
            s.command(kSet, "OPEN");
            s.run(1500 + phase);
            TEST_ASSERT_TRUE(s.phase() == Phase::Moving);
            s.*tapped = true;
            if (blocked) {
                s.edges();
                s.stall(30);
                s.*tapped = false;
                s.edges();
                s.stall(60);
            } else {
                s.run(30);
                s.*tapped = false;
            }
            TEST_ASSERT_TRUE(s.runUntil(Phase::Idle, 5000));
            TEST_ASSERT_TRUE(s.motion().stopReason() == blinds::StopReason::Button);
            s.run(5000);
            TEST_ASSERT_EQUAL(1, s.driver().arms);
        }
}

static void a_button_stuck_from_boot_does_not_disable_the_other() {
    for (bool Sim::*stuck : {&Sim::up, &Sim::down}) {
        bool Sim::*other = stuck == &Sim::up ? &Sim::down : &Sim::up;
        for (const char* payload : {"0", "100"}) {
            Sim s(true, 52000);
            s.*stuck = true;
            s.boot();
            s.run(15000);
            TEST_ASSERT_EQUAL(0, s.driver().arms);
            s.command(kPositionSet, payload);
            s.run(2000);
            TEST_ASSERT_TRUE(s.phase() == Phase::Moving);
            s.press(other);
            TEST_ASSERT_TRUE(s.runUntil(Phase::Idle, 4000));
            TEST_ASSERT_TRUE(s.motion().stopReason() == blinds::StopReason::Button);
            s.*stuck = false;
            s.run(3000);
            TEST_ASSERT_EQUAL(1, s.driver().arms);     // letting go starts nothing
        }
    }
}

static void both_buttons_stop_a_correction_while_unknown() {
    Sim s(false);
    s.up = true;
    s.boot();
    s.online();
    s.command("smart-blinds/correct_step/set", "10000");
    s.command("smart-blinds/correct_down/set", "PRESS");
    s.run(1000);
    s.press(&Sim::down);
    TEST_ASSERT_TRUE(s.runUntil(Phase::Idle, 4000));
    TEST_ASSERT_TRUE(s.motor() > -5000);
    TEST_ASSERT_EQUAL(1, s.driver().arms);
    TEST_ASSERT_FALSE(s.known());
}

static void wall_buttons_unknown_move_one_step() {
    Sim s(false);
    s.boot();
    s.online();
    s.up = true;
    s.run(20000);                                      // held down
    TEST_ASSERT_EQUAL(1000, s.motor());
    TEST_ASSERT_FALSE(s.known());
}

static void a_switch_held_at_boot_moves_nothing() {
    Sim s;
    s.up = true;
    s.boot();
    s.run(20000);
    TEST_ASSERT_EQUAL(0, s.driver().arms);
}

static void reference_procedure() {
    Sim s(false);
    s.boot();
    s.online();
    EXPECT_TEXT("(nothing)", s.kept(kPosition));
    TEST_ASSERT_FALSE(s.broker.has(kPosition, "None"));
    EXPECT_TEXT("None", s.kept(kState));
    TEST_ASSERT_TRUE(s.documentHas("\"reference_needed\":\"ON\""));
    for (const char* refused : {"OPEN", "CLOSE"}) s.command(kSet, refused);
    s.command(kPositionSet, "50");
    TEST_ASSERT_EQUAL(0, s.driver().arms);
    for (int i = 0; i < 2; ++i) {
        s.command("smart-blinds/correct_down/set", "PRESS");
        TEST_ASSERT_TRUE(s.phase() == Phase::Moving);
        s.runUntil(Phase::Idle);
    }
    TEST_ASSERT_EQUAL(-2000, s.motor());
    TEST_ASSERT_FALSE(s.known());
    s.run(10);
    EXPECT_TEXT("None", s.kept(kState));
    s.command("smart-blinds/set_closed/set", "PRESS");
    EXPECT_TEXT("0", s.kept(kPosition));
    EXPECT_TEXT("stopped", s.kept(kState));
    TEST_ASSERT_TRUE(s.documentHas("\"reference_needed\":\"OFF\""));
    s.command(kSet, "OPEN");
    s.runUntil(Phase::Idle);
    TEST_ASSERT_EQUAL(kTravel - 2000, s.motor());
}

static void state_document() {
    Sim s;
    s.boot();
    s.run(10);
    EXPECT_TEXT("{\"rssi\":-61,\"restart_reason\":\"power_on\",\"uptime\":1,\"reference_needed\":\"OFF\","
                "\"stop_reason\":\"none\",\"storage_status\":\"ok\"}", s.last(kDocument));
    TEST_ASSERT_FALSE(s.broker.last(kDocument)->retained);
    s.run(20000);
    const size_t count = s.broker.count(kDocument);
    s.run(270000);
    TEST_ASSERT_EQUAL(count, s.broker.count(kDocument));
    s.run(30000);
    TEST_ASSERT_EQUAL(count + 1, s.broker.count(kDocument));
}

static void rssi_never_causes_a_publish() {
    Sim s;
    s.boot();
    s.run(20000);
    const size_t count = s.broker.count(kDocument);
    for (int i = 0; i < 27; ++i) {
        rssiNow() = i % 2 ? -90 : -40;
        s.run(10000);
    }
    const size_t swung = s.broker.count(kDocument);
    rssiNow() = -77;
    s.run(30000);
    rssiNow() = -61;
    TEST_ASSERT_EQUAL(count, swung);
    TEST_ASSERT_EQUAL(count + 1, s.broker.count(kDocument));
    TEST_ASSERT_TRUE(s.last(kDocument).find("\"rssi\":-77,") != std::string::npos);
}

static void timers_across_rollover() {
    Sim s(true, 0, 0xFFFFFFFF - 20000);
    s.boot();
    s.online();
    s.command(kSet, "OPEN");
    s.runUntil(Phase::Idle);
    TEST_ASSERT_TRUE(s.clock.now() < 0x80000000);
    TEST_ASSERT_EQUAL(kTravel, s.motor());
    TEST_ASSERT_TRUE(s.motion().stopReason() == blinds::StopReason::Target);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(full_move_publishes_in_order);
    RUN_TEST(position_at_most_once_per_second);
    RUN_TEST(stop_then_new_command);
    RUN_TEST(set_position);
    RUN_TEST(invalid_commands_are_refused_and_the_state_repeated);
    RUN_TEST(a_correction_moves_1000_steps_and_keeps_the_percent);
    RUN_TEST(a_correction_waits_for_the_end_of_the_move);
    RUN_TEST(numbers_are_stored_and_survive_a_power_cut);
    RUN_TEST(a_number_is_refused_while_moving);
    RUN_TEST(wall_buttons_known);
    RUN_TEST(hammering_a_button_never_lets_the_blind_run_on);
    RUN_TEST(a_bouncing_contact_is_one_press);
    RUN_TEST(a_two_position_switch_turns_the_blind_round);
    RUN_TEST(a_two_position_switch_stops_a_longer_move);
    RUN_TEST(quick_flips_end_in_the_last_direction);
    RUN_TEST(a_flip_only_stops_a_move_it_did_not_start);
    RUN_TEST(a_command_ends_the_time_for_turning);
    RUN_TEST(a_flip_in_a_blocked_loop_never_turns_late);
    RUN_TEST(a_short_tap_never_turns_the_blind);
    RUN_TEST(a_held_button_does_not_disable_the_other);
    RUN_TEST(a_short_tap_stops);
    RUN_TEST(a_button_stuck_from_boot_does_not_disable_the_other);
    RUN_TEST(both_buttons_stop_a_correction_while_unknown);
    RUN_TEST(wall_buttons_unknown_move_one_step);
    RUN_TEST(a_switch_held_at_boot_moves_nothing);
    RUN_TEST(reference_procedure);
    RUN_TEST(state_document);
    RUN_TEST(rssi_never_causes_a_publish);
    RUN_TEST(timers_across_rollover);
    return UNITY_END();
}
