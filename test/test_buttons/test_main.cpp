#include <initializer_list>

#include <unity.h>

#include "buttons.h"

using namespace blinds;

// Polls every millisecond; the pins and their interrupts are simulated.
struct Rig {
    Buttons buttons;
    EdgeLatch latch[2];
    bool pin[2] = {false, false};
    uint32_t now;
    bool moving = false;
    bool stopEnds = false;                             // the blind rests as soon as it is told to stop
    int ups = 0, downs = 0, stops = 0, turns = 0;

    explicit Rig(uint32_t start = 1000) : now(start) {}
    void set(int i, bool level) {
        if (pin[i] == level) return;
        pin[i] = level;
        latch[i].edge(level, now);
    }
    void poll() {
        const ButtonInput up = latch[0].take(pin[0]), down = latch[1].take(pin[1]);
        const Press press = buttons.poll(now, up, down, moving);
        if (stopEnds && press != Press::None) moving = false;
        ups += press == Press::Up;
        downs += press == Press::Down;
        stops += press == Press::Stop;
        turns += press == Press::TurnUp || press == Press::TurnDown;
    }
    void run(uint32_t ms) {
        while (ms--) {
            ++now;
            poll();
        }
    }
    void expect(int u, int d) {
        TEST_ASSERT_EQUAL(u, ups);
        TEST_ASSERT_EQUAL(d, downs);
    }
};

void setUp() {}
void tearDown() {}

static void one_press_per_push() {
    Rig r;
    r.run(200);
    r.set(0, true);
    r.run(10000);
    r.expect(1, 0);
    r.set(0, false);
    r.run(200);
    r.expect(1, 0);
    r.set(0, true);
    r.run(100);
    r.set(0, false);
    r.run(200);
    r.expect(2, 0);
    r.set(1, true);
    r.run(150);
    r.expect(2, 1);
}

static void high_at_boot_is_no_press() {
    Rig r;
    r.pin[0] = true;                                   // no edge: it was high before the interrupt was set up
    r.run(5000);
    r.expect(0, 0);
    r.set(0, false);
    r.run(200);
    r.set(0, true);
    r.run(200);
    r.expect(1, 0);
}

static void spikes_are_no_press() {
    for (uint32_t phase = 0; phase < 50; ++phase) {
        Rig r;
        r.run(200 + phase);
        for (int i = 0; i < 3; ++i) {
            r.set(0, true);
            r.run(20);
            r.set(0, false);
            r.run(133);
        }
        r.expect(0, 0);
    }
}

static void a_press_while_blocked_counts() {
    Rig r;
    r.run(200);
    r.now += 1700;
    r.set(0, true);
    r.now += 120;
    r.set(0, false);
    r.now += 180;
    r.poll();
    r.expect(1, 0);
    r.run(1000);
    r.expect(1, 0);
}

static void a_spike_while_blocked_does_not() {
    Rig r;
    r.run(200);
    r.now += 500;
    r.set(0, true);
    r.now += 20;
    r.set(0, false);
    r.now += 500;
    r.run(500);
    r.expect(0, 0);
}

static void an_old_press_is_dropped() {
    Rig r;
    r.run(200);
    r.set(0, true);
    r.now += 100;
    r.set(0, false);
    r.now += 2500;
    r.run(500);
    r.expect(0, 0);
}

static void held_since_long_ago_is_dropped() {
    Rig r;
    r.run(200);
    r.set(0, true);
    r.now += 4000;
    r.run(500);
    r.expect(0, 0);
    r.set(0, false);
    r.run(100);
    r.set(0, true);
    r.run(150);
    r.expect(1, 0);
}

static void still_held_after_a_short_block_counts_once() {
    Rig r;
    r.run(200);
    r.now += 900;
    r.set(1, true);
    r.now += 300;
    r.run(2000);
    r.set(1, false);
    r.run(200);
    r.expect(0, 1);
}

static void a_release_needs_two_samples() {
    Rig r;
    r.run(200);
    r.set(0, true);
    r.run(200);
    for (uint32_t gap = 5; gap < 50; gap += 5) {       // a contact that lets go for a moment
        r.set(0, false);
        r.run(gap);
        r.set(0, true);
        r.run(200);
    }
    r.expect(1, 0);
}

static void a_remembered_press_that_bounces_counts_once() {
    Rig r;
    r.run(200);
    r.now += 500;
    r.set(0, true);
    r.now += 100;
    r.set(0, false);
    r.now += 10;
    r.set(0, true);                                    // still held when loop() is back
    r.now += 100;
    r.run(300);
    r.expect(1, 0);
    r.set(0, false);
    r.run(200);
    r.set(0, true);
    r.run(150);
    r.expect(2, 0);
}

static void both_at_once_is_no_direction() {
    for (uint32_t apart = 0; apart < 50; apart += 7) {
        Rig r;
        r.run(200);
        r.set(0, true);
        r.run(apart);
        r.set(1, true);
        r.run(500);
        r.set(1, false);
        r.run(500);
        r.expect(0, 0);
        TEST_ASSERT_TRUE(r.stops > 0);
    }
}

static void a_press_beside_a_held_button_is_seen() {
    for (bool fromBoot : {false, true}) {
        for (int held : {0, 1}) {
            for (uint32_t phase = 0; phase < 50; phase += 7) {
                Rig r;
                if (fromBoot) r.pin[held] = true;
                r.run(200 + phase);
                r.set(held, true);
                r.run(1000);
                const int ups = r.ups, downs = r.downs;
                for (int i = 1; i <= 3; ++i) {
                    r.set(1 - held, true);
                    r.run(150);
                    r.set(1 - held, false);
                    r.run(150);
                    TEST_ASSERT_EQUAL(i, r.stops);
                }
                r.expect(ups, downs);
                TEST_ASSERT_EQUAL(fromBoot ? 0 : 1, ups + downs);
            }
        }
    }
}

static void a_remembered_press_beside_a_held_button() {
    Rig r;
    r.pin[0] = true;
    r.run(200);
    r.now += 500;
    r.set(1, true);
    r.now += 100;
    r.set(1, false);
    r.now += 100;
    r.run(500);
    r.expect(0, 0);
    TEST_ASSERT_EQUAL(1, r.stops);
}

// Every length of a tap from 20 ms on, in every phase of the sampling
static void a_tap_stops_a_moving_blind() {
    for (int tapped : {0, 1}) for (bool stuck : {false, true}) for (bool atOnce : {false, true})
        for (uint32_t length = 20; length <= 120; length += 5) for (uint32_t phase = 0; phase < 50; ++phase) {
            Rig r(0xFFFFFF00);                         // the clock rolls over on the way
            r.pin[1 - tapped] = stuck;
            r.run(200 + phase);
            r.moving = true;
            r.stopEnds = atOnce;
            r.run(130);
            r.set(tapped, true);
            r.run(length);
            r.set(tapped, false);
            r.run(1);
            TEST_ASSERT_EQUAL(1, r.stops);
            r.run(49);
            r.moving = false;
            r.run(500);                                // the release starts nothing
            r.expect(0, 0);
            TEST_ASSERT_EQUAL(1, r.stops);
        }
}

static void a_tap_in_a_blocked_loop_stops() {
    for (int tapped : {0, 1}) for (bool stuck : {false, true})
        for (uint32_t length = 20; length <= 120; length += 5) for (uint32_t before : {0, 5, 60, 230, 3000})
            for (uint32_t after : {0, 5, 60, 3000}) {
                Rig r;
                r.pin[1 - tapped] = stuck;
                r.run(200);
                r.moving = r.stopEnds = true;
                r.run(130);
                r.now += before;
                r.set(tapped, true);
                r.now += length;
                r.set(tapped, false);
                r.now += after;
                r.poll();
                TEST_ASSERT_EQUAL(1, r.stops);
                r.now += 2000;                         // the blind rests, the next call blocks
                r.run(500);
                r.expect(0, 0);
                TEST_ASSERT_EQUAL(1, r.stops);
            }
}

static void a_quick_second_tap_is_seen() {
    for (uint32_t gap = 50; gap <= 150; gap += 5) for (uint32_t phase = 0; phase < 50; ++phase) {
        Rig r;
        r.run(200 + phase);
        r.set(0, true);
        while (r.ups == 0) r.run(1);
        r.moving = true;                               // this push started the blind, the next one stops it
        r.run(100);
        r.set(0, false);
        r.run(gap);
        TEST_ASSERT_EQUAL(0, r.stops);
        r.set(0, true);
        r.run(30);
        r.set(0, false);
        r.run(1);
        TEST_ASSERT_EQUAL(1, r.stops);
    }
}

static void a_quick_second_tap_in_a_slow_loop_is_seen() {
    for (uint32_t pause : {20, 55, 60, 90, 120}) for (uint32_t gap = 50; gap <= 150; gap += 5)
        for (uint32_t phase = 0; phase < pause; ++phase) for (uint32_t length : {30, 200}) {
            Rig r;
            r.run(200);
            r.set(0, true);
            while (r.ups == 0) r.run(1);
            r.moving = true;
            r.run(100 + phase);
            uint32_t since = 0;
            const auto slowly = [&](uint32_t ms) {
                while (ms--) {
                    ++r.now;
                    if (++since % pause == 0) r.poll();
                }
            };
            r.set(0, false);
            slowly(gap);
            r.set(0, true);
            slowly(length);
            r.set(0, false);
            slowly(pause);
            TEST_ASSERT_EQUAL(1, r.stops);
        }
}

static void spikes_do_not_stop() {
    for (uint32_t width : {0, 1, 2, 5, 10}) {          // 10 ms on, 10 ms off: mains hum
        Rig r;
        r.run(200);
        r.moving = true;
        for (int i = 0; i < 100; ++i) {
            for (int side : {0, 1}) {
                r.set(side, true);
                r.run(width);
                r.set(side, false);
            }
            r.run(10);
        }
        TEST_ASSERT_EQUAL(0, r.stops);
        r.set(0, true);                                // a tap right after them is still seen
        r.run(30);
        r.set(0, false);
        r.run(1);
        TEST_ASSERT_EQUAL(1, r.stops);
    }
}

static void an_edge_after_the_clock_was_read_is_no_tap() {
    Rig r;
    r.run(200);
    r.moving = true;
    r.pin[0] = true;
    r.latch[0].edge(true, r.now + 1);                  // the interrupt came between millis() and take()
    r.poll();
    TEST_ASSERT_EQUAL(0, r.stops);
}

static void the_push_that_started_it_does_not_stop_it() {
    for (uint32_t phase = 0; phase < 50; ++phase) {
        Rig r;
        r.run(200 + phase);
        r.set(0, true);
        while (r.ups == 0) r.run(1);
        r.moving = true;
        r.run(500);
        for (uint32_t gap = 1; gap < 50; gap += 4) {
            r.set(0, false);
            r.run(gap);
            r.set(0, true);
            r.run(gap % 2 ? 60 : 3);
        }
        r.set(0, false);
        r.run(500);
        TEST_ASSERT_EQUAL(0, r.stops);
        r.expect(1, 0);
    }
}

static void presses_at_rest_do_not_stop_a_later_move() {
    Rig r;
    r.run(200);
    r.set(0, true);                                    // too short to start anything
    r.run(30);
    r.set(0, false);
    r.run(20);
    r.set(1, true);                                    // pressed in a long pause, dropped, still held
    r.now += 4000;
    r.run(300);
    r.expect(0, 0);
    r.moving = true;
    r.run(500);
    r.set(1, false);
    r.run(500);
    TEST_ASSERT_EQUAL(0, r.stops);
}

// A switch flipped during a long block of loop(): it stops the blind, it does not ask for the other way any more.
static void an_old_flip_is_no_turn() {
    for (uint32_t blocked : {200u, 450u, 700u, 2500u}) {
        Rig r;
        r.run(200);
        r.moving = true;
        r.run(500);
        r.set(1, true);
        r.now += blocked;
        r.run(1000);
        TEST_ASSERT_EQUAL(1, r.stops);
        TEST_ASSERT_EQUAL(blocked < 600 ? 1 : 0, r.turns);
        r.expect(0, 0);
    }
}

static void across_rollover() {
    Rig r(0xFFFFFF00);
    r.run(200);
    r.set(0, true);
    r.run(150);
    r.expect(1, 0);
    r.set(0, false);
    r.run(300);
    r.expect(1, 0);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(one_press_per_push);
    RUN_TEST(high_at_boot_is_no_press);
    RUN_TEST(spikes_are_no_press);
    RUN_TEST(a_press_while_blocked_counts);
    RUN_TEST(a_spike_while_blocked_does_not);
    RUN_TEST(an_old_press_is_dropped);
    RUN_TEST(held_since_long_ago_is_dropped);
    RUN_TEST(still_held_after_a_short_block_counts_once);
    RUN_TEST(a_release_needs_two_samples);
    RUN_TEST(a_remembered_press_that_bounces_counts_once);
    RUN_TEST(both_at_once_is_no_direction);
    RUN_TEST(a_press_beside_a_held_button_is_seen);
    RUN_TEST(a_remembered_press_beside_a_held_button);
    RUN_TEST(a_tap_stops_a_moving_blind);
    RUN_TEST(a_tap_in_a_blocked_loop_stops);
    RUN_TEST(a_quick_second_tap_is_seen);
    RUN_TEST(a_quick_second_tap_in_a_slow_loop_is_seen);
    RUN_TEST(spikes_do_not_stop);
    RUN_TEST(an_edge_after_the_clock_was_read_is_no_tap);
    RUN_TEST(the_push_that_started_it_does_not_stop_it);
    RUN_TEST(presses_at_rest_do_not_stop_a_later_move);
    RUN_TEST(an_old_flip_is_no_turn);
    RUN_TEST(across_rollover);
    return UNITY_END();
}
