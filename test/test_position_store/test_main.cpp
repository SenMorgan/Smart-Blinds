#include <initializer_list>

#include <unity.h>

#include <hakit/testing/fake_storage.h>

#include "position_store.h"

using namespace blinds;
using hakit::testing::FakeFlash;
using hakit::testing::FakeRtc;

static const uint32_t kCrc = 0x1234;

struct Rig {
    FakeRtc rtc{kRtcPositionBytes}, steps{kRtcStepsBytes};
    FakeFlash flash;
    PositionStore store{rtc, steps, flash, true};      // these tests cover the trusting variant as well

    void live(uint32_t count) {                        // the interrupt
        const uint32_t pair[2] = {count, ~count};
        steps.write(0, reinterpret_cast<const uint8_t*>(pair), sizeof pair);
    }
    void rest(int32_t position, bool known) {
        store.load(nullptr, kCrc, true);
        TEST_ASSERT_TRUE(store.saveResting(position, known));
    }
    void moveFrom(int32_t position, bool known, int8_t direction) {
        rest(position, known);
        TEST_ASSERT_TRUE(store.markMoving(position, known));
        store.legStarted(position, known, direction);
    }
    BootPosition reset(uint32_t crc = kCrc) { return PositionStore(rtc, steps, flash, true).load(nullptr, crc, false); }
    BootPosition powerLoss() {
        rtc.powerLoss();
        steps.powerLoss();
        return PositionStore(rtc, steps, flash).load(nullptr, kCrc, true);
    }
};

static void expect(const BootPosition& boot, bool known, int32_t position, StopReason reason) {
    TEST_ASSERT_EQUAL(known, boot.trust == Trust::Known);
    if (known) TEST_ASSERT_EQUAL(position, boot.position);
    TEST_ASSERT_EQUAL(static_cast<int>(reason), static_cast<int>(boot.reason));
}

void setUp() {}
void tearDown() {}

static void power_loss_while_moving_is_unknown() {
    Rig r;
    r.moveFrom(0, true, 1);
    r.live(93600);
    expect(r.powerLoss(), false, 0, StopReason::Restart);
    expect(r.powerLoss(), false, 0, StopReason::Restart);          // and it stays so
}

static void a_short_power_cut_that_spares_the_rtc_memory_is_unknown() {
    Rig r;
    r.moveFrom(0, true, 1);
    r.live(93600);
    expect(PositionStore(r.rtc, r.steps, r.flash).load(nullptr, kCrc, true), false, 0, StopReason::Restart);
}

static void reset_while_moving_keeps_the_exact_position() {
    Rig r;
    r.moveFrom(100, true, 1);
    r.live(93600);
    expect(r.reset(), true, 93700, StopReason::Restart);
    expect(r.powerLoss(), true, 93700, StopReason::None);          // the flash was corrected
    Rig down;
    down.moveFrom(50000, true, -1);
    down.live(1234);
    expect(down.reset(), true, 48766, StopReason::Restart);
}

// The default: the count is exact, the shaft may have slipped.
static void reset_while_moving_is_unknown() {
    for (int8_t direction : {1, 0, -1}) {
        Rig r;
        r.moveFrom(50000, true, direction);
        r.live(1234);
        expect(PositionStore(r.rtc, r.steps, r.flash).load(nullptr, kCrc, false), false, 0, StopReason::Restart);
        r.store.legEnded(51234, true);                 // the hold after the move
        expect(PositionStore(r.rtc, r.steps, r.flash).load(nullptr, kCrc, false), false, 0, StopReason::Restart);
        expect(r.powerLoss(), false, 0, StopReason::Restart);
    }
}

static void reset_during_a_correction_keeps_the_position() {
    Rig r;
    r.moveFrom(52000, true, 0);
    r.live(400);
    expect(r.reset(), true, 52000, StopReason::Restart);
}

static void reset_with_a_damaged_step_count_is_unknown() {
    Rig r;
    r.moveFrom(0, true, 1);
    r.live(500);
    r.steps.raw()[1] ^= 1;
    expect(r.reset(), false, 0, StopReason::Restart);
}

static void reset_between_two_legs() {
    Rig r;
    r.moveFrom(0, true, 1);
    r.live(5000);
    r.store.legEnded(5000, true);
    expect(r.reset(), true, 5000, StopReason::Restart);            // not 10000
}

static void rest_survives_power_loss() {
    Rig r;
    r.rest(52000, true);
    expect(r.powerLoss(), true, 52000, StopReason::None);
}

static void unknown_stays_unknown() {
    Rig r;
    r.moveFrom(0, false, 0);
    r.live(1000);
    expect(r.reset(), false, 0, StopReason::Restart);
    r.rest(1000, false);
    expect(r.powerLoss(), false, 0, StopReason::None);
    expect(r.reset(), false, 0, StopReason::None);
}

static void torn_rest_write_is_unknown() {
    Rig r;
    r.moveFrom(0, true, 1);
    r.flash.tearNextWriteAfter = 10;
    TEST_ASSERT_FALSE(r.store.saveResting(93600, true));
    expect(r.powerLoss(), false, 0, StopReason::Restart);
}

static void torn_write_ahead_refuses() {
    Rig r;
    r.rest(52000, true);
    r.flash.tearNextWriteAfter = 10;
    TEST_ASSERT_FALSE(r.store.markMoving(52000, true));
    expect(r.powerLoss(), true, 52000, StopReason::None);
}

static void a_dead_flash_refuses() {
    Rig r;
    r.rest(52000, true);
    r.flash.failWrites = true;
    TEST_ASSERT_FALSE(r.store.markMoving(52000, true));
}

static void flash_budget() {
    Rig r;
    r.rest(0, true);
    r.flash.writeCount = 0;
    r.store.markMoving(0, true);
    r.store.legStarted(0, true, 1);
    for (uint32_t i = 1; i <= 500; ++i) r.live(i);
    r.store.legEnded(500, true);
    r.store.saveResting(500, true);
    TEST_ASSERT_EQUAL(2, r.flash.writeCount);
    r.store.saveResting(500, true);
    r.reset();
    r.powerLoss();
    TEST_ASSERT_EQUAL(2, r.flash.writeCount);
}

static void legacy_is_used_only_when_flash_is_empty() {
    PositionRecord legacy = {52000, 1, 0, 0, 0, 0};
    Rig r;
    expect(r.store.load(&legacy, kCrc, true), true, 52000, StopReason::None);
    TEST_ASSERT_EQUAL(1, r.flash.writeCount);
    r.store.saveResting(1000, true);
    expect(r.store.load(&legacy, kCrc, true), true, 1000, StopReason::None);
    r.flash.corrupt(0, 20);
    r.flash.corrupt(1, 20);
    expect(r.store.load(&legacy, kCrc, true), false, 0, StopReason::None);
}

static void a_run_of_1x_in_between_is_unknown() {
    Rig r;
    r.rest(52000, true);
    expect(r.reset(0x9999), false, 0, StopReason::None);
    // It stays unknown until the reference, then the new image counts
    PositionStore next(r.rtc, r.steps, r.flash);
    expect(next.load(nullptr, 0x9999, true), false, 0, StopReason::None);
    next.saveResting(0, true);
    expect(PositionStore(r.rtc, r.steps, r.flash).load(nullptr, 0x9999, true), true, 0, StopReason::None);
}

static void nothing_valid_is_unknown() {
    Rig r;
    expect(r.store.load(nullptr, kCrc, true), false, 0, StopReason::None);
    TEST_ASSERT_EQUAL(0, r.flash.writeCount);
}

static void corrupt_both_slots_is_unknown() {
    Rig r;
    r.rest(1, true);
    r.rest(52000, true);
    r.flash.corrupt(0, 17);
    r.flash.corrupt(1, 17);
    expect(r.powerLoss(), false, 0, StopReason::None);
}

static void a_foreign_blob_does_not_block_the_store() {
    Rig r;
    const uint32_t other = 7;
    TEST_ASSERT_TRUE(hakit::saveBlob(r.flash, 0x11111111, 1, other));
    TEST_ASSERT_TRUE(hakit::saveBlob(r.rtc, 0x11111111, 1, other));
    r.moveFrom(0, true, 1);
    r.live(10);
    expect(r.reset(), true, 10, StopReason::Restart);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(power_loss_while_moving_is_unknown);
    RUN_TEST(a_short_power_cut_that_spares_the_rtc_memory_is_unknown);
    RUN_TEST(reset_while_moving_keeps_the_exact_position);
    RUN_TEST(reset_while_moving_is_unknown);
    RUN_TEST(reset_during_a_correction_keeps_the_position);
    RUN_TEST(reset_with_a_damaged_step_count_is_unknown);
    RUN_TEST(reset_between_two_legs);
    RUN_TEST(rest_survives_power_loss);
    RUN_TEST(unknown_stays_unknown);
    RUN_TEST(torn_rest_write_is_unknown);
    RUN_TEST(torn_write_ahead_refuses);
    RUN_TEST(a_dead_flash_refuses);
    RUN_TEST(flash_budget);
    RUN_TEST(legacy_is_used_only_when_flash_is_empty);
    RUN_TEST(a_run_of_1x_in_between_is_unknown);
    RUN_TEST(nothing_valid_is_unknown);
    RUN_TEST(corrupt_both_slots_is_unknown);
    RUN_TEST(a_foreign_blob_does_not_block_the_store);
    return UNITY_END();
}
