#include <unity.h>

#include <memory>
#include <string>

#include "motion.h"
#include "sim_driver.h"

using namespace blinds;

struct RecordingStore : PositionPort {
    std::string log;
    int marks = 0, saves = 0;
    bool failMark = false, failSave = false;
    int32_t saved = -1;
    bool savedKnown = false;
    bool markMoving(int32_t, bool) override {
        log += "mark ";
        ++marks;
        return !failMark;
    }
    void legStarted(int32_t, bool, int8_t) override { log += "leg "; }
    void legEnded(int32_t, bool) override {}
    bool saveResting(int32_t position, bool known) override {
        log += "save ";
        ++saves;
        saved = position;
        savedKnown = known;
        return !failSave;
    }
};

struct Rig {
    StepPlanner planner;
    SimDriver driver{planner};
    RecordingStore store;
    Motion motion{planner, driver, store};
    uint32_t now;

    Rig(int32_t position, Trust trust, uint32_t start = 0) : now(start) {
        motion.begin(kDefaultSettings, position, trust, StopReason::None);
    }
    void run(uint32_t ms) {
        while (ms--) {
            driver.advance(1);
            ++now;
            planner.kick();
            motion.tick(now);
        }
    }
    void runToIdle() {
        for (int i = 0; i < 200000 && motion.phase() != Phase::Idle; ++i) run(1);
        TEST_ASSERT_TRUE(motion.phase() == Phase::Idle);
        TEST_ASSERT_FALSE(driver.enabled);
        TEST_ASSERT_EQUAL(0, driver.faults);
    }
    void runToSteps(int32_t steps) {
        for (int i = 0; i < 200000 && driver.steps != steps && (driver.opening ? driver.steps < steps : driver.steps > steps); ++i) run(1);
    }
};

void setUp() {}
void tearDown() {}

#define ASSERT_REASON(expected, rig) TEST_ASSERT_EQUAL(static_cast<int>(StopReason::expected), static_cast<int>((rig).motion.stopReason()))
#define ASSERT_STATE(expected, rig) TEST_ASSERT_EQUAL(static_cast<int>(CoverState::expected), static_cast<int>((rig).motion.coverState()))

static void begin_starts_nothing() {
    for (Trust trust : {Trust::Known, Trust::Unknown}) {
        Rig r(52000, trust);
        r.run(10000);
        TEST_ASSERT_EQUAL(0, r.driver.arms);
        TEST_ASSERT_EQUAL_STRING("", r.store.log.c_str());
    }
}

static void open_from_closed() {
    Rig r(0, Trust::Known);
    ASSERT_STATE(Stopped, r);
    TEST_ASSERT_TRUE(r.motion.open());
    ASSERT_STATE(Opening, r);
    TEST_ASSERT_TRUE(r.driver.enabled);
    while (r.motion.phase() == Phase::Moving) r.run(1);
    ASSERT_STATE(Stopped, r);
    TEST_ASSERT_EQUAL(104000, r.motion.position());
    TEST_ASSERT_EQUAL(100, r.motion.percent());
    TEST_ASSERT_TRUE(r.driver.enabled);
    r.run(1999);
    TEST_ASSERT_TRUE(r.motion.phase() == Phase::Holding);
    TEST_ASSERT_TRUE(r.driver.enabled);
    r.run(1);
    TEST_ASSERT_TRUE(r.motion.phase() == Phase::Idle);
    TEST_ASSERT_FALSE(r.driver.enabled);
    TEST_ASSERT_EQUAL_STRING("mark leg save ", r.store.log.c_str());
    TEST_ASSERT_EQUAL(104000, r.store.saved);
    TEST_ASSERT_TRUE(r.store.savedKnown);
    TEST_ASSERT_EQUAL(104000, r.driver.steps);
    ASSERT_REASON(Target, r);
}

static void repeated_command_moves_once() {
    Rig r(0, Trust::Known);
    r.motion.open();
    r.runToIdle();
    for (int i = 0; i < 3; ++i) TEST_ASSERT_TRUE(r.motion.open());
    r.run(5000);
    TEST_ASSERT_EQUAL(1, r.driver.arms);
    TEST_ASSERT_EQUAL(1, r.store.marks);
}

static void go_to_percent() {
    Rig r(0, Trust::Known);
    TEST_ASSERT_TRUE(r.motion.goToPercent(50));
    r.runToIdle();
    TEST_ASSERT_EQUAL(52000, r.motion.position());
}

static void rejects_when_unknown() {
    Rig r(0, Trust::Unknown);
    TEST_ASSERT_FALSE(r.motion.open());
    TEST_ASSERT_FALSE(r.motion.close());
    TEST_ASSERT_FALSE(r.motion.goToPercent(10));
    r.run(5000);
    TEST_ASSERT_EQUAL(0, r.driver.arms);
    TEST_ASSERT_EQUAL(0, r.store.marks);
    ASSERT_STATE(Unknown, r);
    TEST_ASSERT_EQUAL(-1, r.motion.percent());
}

static void unknown_stays_unknown_after_a_move() {
    Rig r(0, Trust::Unknown);
    TEST_ASSERT_TRUE(r.motion.jog(1));
    ASSERT_STATE(Opening, r);
    r.runToIdle();
    TEST_ASSERT_EQUAL(1000, r.driver.steps);
    TEST_ASSERT_TRUE(r.motion.trust() == Trust::Unknown);
    TEST_ASSERT_FALSE(r.store.savedKnown);
}

static void jog_keeps_the_reported_position() {
    Rig r(52000, Trust::Known);
    TEST_ASSERT_TRUE(r.motion.jog(1));
    r.run(300);
    TEST_ASSERT_EQUAL(52000, r.motion.position());
    r.runToIdle();
    TEST_ASSERT_EQUAL(1000, r.driver.steps);
    TEST_ASSERT_EQUAL(52000, r.motion.position());
    r.motion.jog(-1);
    r.runToIdle();
    TEST_ASSERT_EQUAL(0, r.driver.steps);
}

static void jog_while_moving_waits_for_the_end() {
    Rig r(0, Trust::Known);
    r.motion.open();
    r.run(3000);
    TEST_ASSERT_TRUE(r.motion.jog(1));
    TEST_ASSERT_TRUE(r.motion.jog(1));
    TEST_ASSERT_EQUAL(1, r.driver.arms);
    r.runToIdle();
    TEST_ASSERT_EQUAL(106000, r.driver.steps);
    TEST_ASSERT_EQUAL(104000, r.motion.position());
}

static void stop_cancels_a_waiting_jog() {
    Rig r(0, Trust::Known);
    r.motion.open();
    r.run(3000);
    r.motion.jog(1);
    r.motion.stop(StopReason::Command);
    r.runToIdle();
    TEST_ASSERT_EQUAL(1, r.driver.arms);
    TEST_ASSERT_EQUAL(r.driver.steps, r.motion.position());
}

static void a_target_during_a_jog_follows_it() {
    Rig r(0, Trust::Known);
    r.motion.jog(1);
    r.run(200);
    TEST_ASSERT_TRUE(r.motion.goToPercent(50));
    r.runToIdle();
    TEST_ASSERT_EQUAL(53000, r.driver.steps);
    TEST_ASSERT_EQUAL(52000, r.motion.position());
}

static void set_closed_makes_known() {
    Rig r(777, Trust::Unknown);
    TEST_ASSERT_TRUE(r.motion.setClosed());
    TEST_ASSERT_TRUE(r.motion.trust() == Trust::Known);
    TEST_ASSERT_EQUAL(0, r.motion.position());
    TEST_ASSERT_EQUAL(0, r.store.saved);
    TEST_ASSERT_TRUE(r.store.savedKnown);
    TEST_ASSERT_EQUAL(0, r.driver.arms);
    r.motion.open();
    r.run(1000);
    TEST_ASSERT_FALSE(r.motion.setClosed());
}

static void set_closed_that_cannot_be_stored_stays_unknown() {
    Rig r(0, Trust::Unknown);
    r.store.failSave = true;
    TEST_ASSERT_FALSE(r.motion.setClosed());
    TEST_ASSERT_TRUE(r.motion.trust() == Trust::Unknown);
    TEST_ASSERT_TRUE(r.motion.storageFailed());
}

static void set_closed_while_holding() {
    Rig r(0, Trust::Unknown);
    r.motion.jog(-1);
    while (r.motion.phase() != Phase::Holding) r.run(1);
    TEST_ASSERT_TRUE(r.motion.setClosed());
    r.runToIdle();
    TEST_ASSERT_TRUE(r.store.savedKnown);
    TEST_ASSERT_EQUAL(0, r.store.saved);
}

static void stop_decelerates() {
    Rig r(0, Trust::Known);
    r.motion.open();
    r.runToSteps(20000);
    const int32_t at = r.driver.steps;
    r.motion.stop(StopReason::Command);
    r.runToIdle();
    TEST_ASSERT_INT_WITHIN(33, at + 1111, r.driver.steps);
    TEST_ASSERT_EQUAL(r.driver.steps, r.motion.position());
    ASSERT_REASON(Command, r);
    ASSERT_STATE(Stopped, r);
}

static void reverse_while_moving() {
    Rig r(0, Trust::Known);
    r.motion.open();
    r.run(5000);
    TEST_ASSERT_TRUE(r.motion.close());
    ASSERT_STATE(Closing, r);
    r.runToIdle();                                   // SimDriver counts a direction change under power as a fault
    TEST_ASSERT_EQUAL(0, r.driver.steps);
    TEST_ASSERT_EQUAL(0, r.motion.position());
    TEST_ASSERT_EQUAL(1, r.store.marks);
    TEST_ASSERT_EQUAL(1, r.store.saves);
}

static void retarget_same_direction() {
    Rig r(0, Trust::Known);
    r.motion.goToPercent(20);
    r.run(5000);
    r.motion.goToPercent(60);
    r.runToIdle();
    TEST_ASSERT_EQUAL(1, r.driver.arms);
    TEST_ASSERT_EQUAL(62400, r.driver.steps);
}

static void retarget_short_overshoots_and_returns() {
    Rig r(0, Trust::Known);
    r.motion.open();
    r.runToSteps(10300);
    r.motion.goToPercent(10);
    r.runToIdle();
    TEST_ASSERT_EQUAL(2, r.driver.arms);
    TEST_ASSERT_EQUAL(10400, r.driver.steps);
    TEST_ASSERT_EQUAL(10400, r.motion.position());
}

static void a_new_command_takes_a_stop_back() {
    Rig r(0, Trust::Known);
    r.motion.open();
    r.run(5000);
    r.motion.stop(StopReason::Command);
    r.run(100);
    r.motion.open();
    r.runToIdle();
    TEST_ASSERT_EQUAL(104000, r.driver.steps);
    ASSERT_REASON(Target, r);
}

static void command_while_holding() {
    Rig r(0, Trust::Known);
    r.motion.goToPercent(10);
    while (r.motion.phase() != Phase::Holding) r.run(1);
    r.run(500);
    r.motion.goToPercent(20);
    r.run(1);
    TEST_ASSERT_TRUE(r.driver.enabled);
    r.runToIdle();
    TEST_ASSERT_EQUAL_STRING("mark leg leg save ", r.store.log.c_str());
}

static void write_ahead_failure_refuses() {
    Rig r(0, Trust::Known);
    r.store.failMark = true;
    TEST_ASSERT_FALSE(r.motion.open());
    TEST_ASSERT_FALSE(r.motion.jog(1));
    r.store.failMark = false;
    r.run(5000);                                     // and it is not started later
    TEST_ASSERT_EQUAL(0, r.driver.arms);
    TEST_ASSERT_FALSE(r.driver.enabled);
    TEST_ASSERT_TRUE(r.motion.storageFailed());
    TEST_ASSERT_TRUE(r.motion.trust() == Trust::Known);
}

static void dead_man_ends_the_move() {
    Rig r(0, Trust::Known);
    r.motion.open();
    r.run(5000);
    r.motion.jog(1);
    r.driver.advance(400);
    TEST_ASSERT_TRUE(r.driver.pulsing());
    TEST_ASSERT_FALSE(r.motion.open());
    TEST_ASSERT_FALSE(r.motion.jog(1));
    r.driver.advance(3000);
    TEST_ASSERT_FALSE(r.driver.pulsing());
    r.runToIdle();
    ASSERT_REASON(LoopStall, r);
    TEST_ASSERT_EQUAL(1, r.driver.arms);
    TEST_ASSERT_EQUAL(r.driver.steps, r.motion.position());
}

static void a_press_starts_and_any_press_while_moving_stops() {
    for (int second : {1, -1}) {
        for (uint32_t after : {100, 500, 1500, 5000}) {
            Rig r(52000, Trust::Known);
            r.motion.press(1, r.now);
            ASSERT_STATE(Opening, r);
            r.run(after);
            r.motion.press(second, r.now);
            r.run(50);
            r.motion.press(second, r.now);             // while it slows down: still a stop
            r.runToIdle();
            ASSERT_REASON(Button, r);
            TEST_ASSERT_EQUAL(1, r.driver.arms);
            TEST_ASSERT_EQUAL(52000 + r.driver.steps, r.motion.position());
        }
    }
}

static void a_press_stops_a_move_from_home_assistant() {
    Rig r(0, Trust::Known);
    r.motion.open();
    r.run(200);
    r.motion.press(-1, r.now);
    r.runToIdle();
    ASSERT_REASON(Button, r);
    TEST_ASSERT_EQUAL(1, r.driver.arms);
}

static void a_press_after_the_stop_starts_a_new_move() {
    Rig r(0, Trust::Known);
    r.motion.press(1, r.now);
    r.run(3000);
    r.motion.press(-1, r.now);
    while (r.motion.phase() == Phase::Moving) r.run(1);
    TEST_ASSERT_TRUE(r.motion.phase() == Phase::Holding);
    r.motion.press(-1, r.now);
    ASSERT_STATE(Closing, r);
    r.runToIdle();
    TEST_ASSERT_EQUAL(0, r.driver.steps);
}

static void a_new_reference_ends_the_time_for_turning() {
    Rig r(52000, Trust::Known);
    r.motion.press(-1, r.now);
    r.run(200);
    r.motion.press(1, r.now);
    while (r.motion.phase() == Phase::Moving) r.run(1);
    TEST_ASSERT_TRUE(r.motion.setClosed());
    r.motion.turn(1, r.now);
    r.runToIdle();
    TEST_ASSERT_EQUAL(1, r.driver.arms);
    // Without it the turn is still possible here
    Rig t(52000, Trust::Known);
    t.motion.press(-1, t.now);
    t.run(200);
    t.motion.press(1, t.now);
    while (t.motion.phase() == Phase::Moving) t.run(1);
    t.motion.turn(1, t.now);
    ASSERT_STATE(Opening, t);
}

static void buttons_unknown_jog() {
    Rig r(0, Trust::Unknown);
    r.motion.press(1, r.now);
    r.runToIdle();
    TEST_ASSERT_EQUAL(1000, r.driver.steps);
    r.motion.press(-1, r.now);
    r.run(300);
    r.motion.press(-1, r.now);
    r.runToIdle();
    TEST_ASSERT_TRUE(r.driver.steps > 0 && r.driver.steps < 1000);
    ASSERT_REASON(Button, r);
    TEST_ASSERT_TRUE(r.motion.trust() == Trust::Unknown);
}

static void apply_settings() {
    Rig r(0, Trust::Known);
    Settings s = kDefaultSettings;
    s.maxPosition = 90000;
    r.motion.open();
    r.run(1000);
    TEST_ASSERT_FALSE(r.motion.applySettings(s));
    r.runToIdle();
    TEST_ASSERT_FALSE(r.motion.applySettings(s));    // it stands at 104000
    r.motion.close();
    r.runToIdle();
    TEST_ASSERT_TRUE(r.motion.applySettings(s));
    r.motion.open();
    r.runToIdle();
    TEST_ASSERT_EQUAL(90000, r.driver.steps);
}

static void other_settings_above_the_travel() {      // 1.x could leave the position behind the travel
    Rig r(105000, Trust::Known);
    Settings s = kDefaultSettings;
    s.maxSpeed = 1000;
    TEST_ASSERT_TRUE(r.motion.applySettings(s));
}

static void disabled_moves_nothing() {
    Rig r(0, Trust::Known);
    r.motion.disable();
    TEST_ASSERT_FALSE(r.motion.open());
    TEST_ASSERT_FALSE(r.motion.jog(1));
    TEST_ASSERT_FALSE(r.motion.setClosed());
    r.motion.press(1, r.now);
    r.run(100);
    r.motion.enable();
    r.run(5000);
    TEST_ASSERT_EQUAL(0, r.driver.arms);
    TEST_ASSERT_TRUE(r.motion.open());
}

static void timers_across_rollover() {
    Rig r(0, Trust::Known, 0xFFFFF800);
    r.motion.goToPercent(1);
    while (r.motion.phase() != Phase::Holding) r.run(1);
    const uint32_t held = r.now;
    r.runToIdle();
    TEST_ASSERT_EQUAL(2000, r.now - held);
    TEST_ASSERT_TRUE(r.now < 0x80000000);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(begin_starts_nothing);
    RUN_TEST(open_from_closed);
    RUN_TEST(repeated_command_moves_once);
    RUN_TEST(go_to_percent);
    RUN_TEST(rejects_when_unknown);
    RUN_TEST(unknown_stays_unknown_after_a_move);
    RUN_TEST(jog_keeps_the_reported_position);
    RUN_TEST(jog_while_moving_waits_for_the_end);
    RUN_TEST(stop_cancels_a_waiting_jog);
    RUN_TEST(a_target_during_a_jog_follows_it);
    RUN_TEST(set_closed_makes_known);
    RUN_TEST(set_closed_that_cannot_be_stored_stays_unknown);
    RUN_TEST(set_closed_while_holding);
    RUN_TEST(stop_decelerates);
    RUN_TEST(reverse_while_moving);
    RUN_TEST(retarget_same_direction);
    RUN_TEST(retarget_short_overshoots_and_returns);
    RUN_TEST(a_new_command_takes_a_stop_back);
    RUN_TEST(command_while_holding);
    RUN_TEST(write_ahead_failure_refuses);
    RUN_TEST(dead_man_ends_the_move);
    RUN_TEST(a_press_starts_and_any_press_while_moving_stops);
    RUN_TEST(a_press_stops_a_move_from_home_assistant);
    RUN_TEST(a_press_after_the_stop_starts_a_new_move);
    RUN_TEST(a_new_reference_ends_the_time_for_turning);
    RUN_TEST(buttons_unknown_jog);
    RUN_TEST(apply_settings);
    RUN_TEST(other_settings_above_the_travel);
    RUN_TEST(disabled_moves_nothing);
    RUN_TEST(timers_across_rollover);
    return UNITY_END();
}
