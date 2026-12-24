#include <unity.h>

#include <vector>

#include "step_planner.h"

using namespace blinds;

struct Run {
    uint32_t steps = 0;
    uint64_t ticks = 0;
    std::vector<uint32_t> intervals;     // [i] = the pause before step i + 1
    uint32_t shortest() const {
        uint32_t best = UINT32_MAX;
        for (uint32_t i : intervals) best = i < best ? i : best;
        return best;
    }
};

static StepPlanner planner;

void setUp() {
    planner = StepPlanner();
    planner.configure(2000, 1800);
}
void tearDown() {}

// at: before this step number, call action once
template <class F>
static Run run(uint32_t steps, uint32_t at, F action, bool kick = true) {
    Run r;
    for (uint32_t next = planner.start(steps); next != 0; next = planner.onTimer()) {
        r.ticks += next;
        r.intervals.push_back(next);
        if (++r.steps == at) action();
        if (kick) planner.kick();
        if (r.steps > 20000000) break;
    }
    return r;
}
static Run run(uint32_t steps) { return run(steps, 0, [] {}); }

static void first_interval() { TEST_ASSERT_UINT32_WITHIN(1127, 112667, planner.start(1000)); }

static void nothing_to_do() {
    TEST_ASSERT_EQUAL(0, planner.start(0));
    TEST_ASSERT_FALSE(planner.running());
}

static void exact_step_count() {
    for (uint32_t steps : {1u, 2u, 3u, 100u, 1111u, 2222u, 104000u}) {
        TEST_ASSERT_EQUAL(steps, run(steps).steps);
        TEST_ASSERT_EQUAL(steps, planner.stepsDone());
        TEST_ASSERT_FALSE(planner.running());
        TEST_ASSERT_FALSE(planner.stalled());
    }
}

static void never_faster_than_max_speed() { TEST_ASSERT_TRUE(run(104000).shortest() >= 2500); }

static void full_travel_time() { TEST_ASSERT_DOUBLE_WITHIN(2655500.0, 265550000.0, static_cast<double>(run(104000).ticks)); }

static void ramp_length() {
    const Run r = run(104000);
    uint32_t i = 0;
    while (r.intervals[i] > 2500) ++i;
    TEST_ASSERT_UINT32_WITHIN(33, 1111, i);
}

static void intervals_are_monotonic() {
    const Run r = run(104000);
    size_t i = 1;
    while (i < r.intervals.size() && r.intervals[i] <= r.intervals[i - 1]) ++i;
    TEST_ASSERT_UINT32_WITHIN(33, 104000 - 1111, i);         // the first slower one starts the stop ramp
    while (i < r.intervals.size() && r.intervals[i] >= r.intervals[i - 1]) ++i;
    TEST_ASSERT_EQUAL(r.intervals.size(), i);
}

static void short_move_is_a_triangle() {
    const Run r = run(100);
    TEST_ASSERT_TRUE(r.shortest() > 2500);
    size_t at = 0;
    while (r.intervals[at] != r.shortest()) ++at;
    TEST_ASSERT_UINT32_WITHIN(2, 50, at + 1);
}

static void stop_from_cruise() { TEST_ASSERT_UINT32_WITHIN(33, 6111, run(104000, 5000, [] { planner.requestStop(); }).steps); }

static void stop_during_acceleration() { TEST_ASSERT_UINT32_WITHIN(4, 400, run(104000, 200, [] { planner.requestStop(); }).steps); }

static void set_total_extends_without_a_jump() {
    const Run r = run(2000, 1500, [] { TEST_ASSERT_TRUE(planner.setTotal(6500)); });
    TEST_ASSERT_EQUAL(6500, r.steps);
    for (size_t i = 100; i < r.intervals.size() - 100; ++i) {
        TEST_ASSERT_INT_WITHIN(r.intervals[i - 1] / 100, r.intervals[i - 1], r.intervals[i]);
    }
}

static void set_total_behind_the_stopping_distance_overshoots() {
    TEST_ASSERT_UINT32_WITHIN(33, 6111, run(104000, 5000, [] { TEST_ASSERT_TRUE(planner.setTotal(5010)); }).steps);
    TEST_ASSERT_UINT32_WITHIN(33, 6111, planner.stepsDone());
}

static void a_new_total_takes_a_stop_back() {
    TEST_ASSERT_EQUAL(8000, run(104000, 5000, [] {
        planner.requestStop();
        TEST_ASSERT_TRUE(planner.setTotal(8000));
    }).steps);
}

static void set_total_after_the_end_is_refused() {
    run(10);
    TEST_ASSERT_FALSE(planner.setTotal(20));
    TEST_ASSERT_EQUAL(10, planner.stepsDone());
}

static void dead_man() {
    uint64_t silent = 0;
    const Run r = run(104000, 0, [] {}, false);
    size_t i = 0;
    while (silent <= kLoopStallTicks) silent += r.intervals[i++];
    // From there on it only gets slower, and it stops
    for (size_t k = i + 1; k < r.intervals.size(); ++k) TEST_ASSERT_TRUE(r.intervals[k] >= r.intervals[k - 1]);
    TEST_ASSERT_TRUE(planner.stalled());
    TEST_ASSERT_FALSE(planner.running());
    TEST_ASSERT_UINT32_WITHIN(4, 2 * i, r.steps);            // still accelerating: the same way back
}

static void a_stalled_move_cannot_be_extended() {
    planner.start(104000);
    while (!planner.stalled()) planner.onTimer();
    TEST_ASSERT_TRUE(planner.running());
    planner.kick();
    TEST_ASSERT_FALSE(planner.setTotal(50000));
}

static void kick_keeps_it_running() {
    TEST_ASSERT_EQUAL(104000, run(104000).steps);
    TEST_ASSERT_FALSE(planner.stalled());
}

static void limits_of_the_ranges() {
    const uint16_t speeds[] = {100, 5000}, accelerations[] = {100, 20000};
    for (uint16_t speed : speeds) {
        for (uint16_t acceleration : accelerations) {
            planner.configure(speed, acceleration);
            const Run r = run(300000);
            TEST_ASSERT_EQUAL(300000, r.steps);
            TEST_ASSERT_EQUAL(kTicksPerSecond / speed, r.shortest());
            for (uint32_t i : r.intervals) TEST_ASSERT_TRUE(i <= 8388607);
            // The time of a trapezoid: distance / speed + speed / acceleration
            const double expected = 5e6 * (300000.0 / speed + static_cast<double>(speed) / acceleration);
            TEST_ASSERT_DOUBLE_WITHIN(expected / 50, expected, static_cast<double>(r.ticks));
        }
    }
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(first_interval);
    RUN_TEST(nothing_to_do);
    RUN_TEST(exact_step_count);
    RUN_TEST(never_faster_than_max_speed);
    RUN_TEST(full_travel_time);
    RUN_TEST(ramp_length);
    RUN_TEST(intervals_are_monotonic);
    RUN_TEST(short_move_is_a_triangle);
    RUN_TEST(stop_from_cruise);
    RUN_TEST(stop_during_acceleration);
    RUN_TEST(set_total_extends_without_a_jump);
    RUN_TEST(set_total_behind_the_stopping_distance_overshoots);
    RUN_TEST(a_new_total_takes_a_stop_back);
    RUN_TEST(set_total_after_the_end_is_refused);
    RUN_TEST(dead_man);
    RUN_TEST(a_stalled_move_cannot_be_extended);
    RUN_TEST(kick_keeps_it_running);
    RUN_TEST(limits_of_the_ranges);
    return UNITY_END();
}
