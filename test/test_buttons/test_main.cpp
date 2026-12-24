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
    int ups = 0, downs = 0, both = 0;

    explicit Rig(uint32_t start = 1000) : now(start) {}
    void set(int i, bool level) {
        if (pin[i] == level) return;
        pin[i] = level;
        latch[i].edge(level, now);
    }
    ButtonInput take(int i) {
        const ButtonInput in = {pin[i], latch[i].high, latch[i].riseAt, latch[i].pressed, latch[i].pressedAt};
        latch[i].pressed = false;
        return in;
    }
    void poll() {
        const ButtonInput up = take(0), down = take(1);
        const Press press = buttons.poll(now, up, down);
        ups += press == Press::Up;
        downs += press == Press::Down;
        both += press == Press::Both;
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
        TEST_ASSERT_TRUE(r.both > 0);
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
                    TEST_ASSERT_EQUAL(i, r.both);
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
    TEST_ASSERT_EQUAL(1, r.both);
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
    RUN_TEST(across_rollover);
    return UNITY_END();
}
