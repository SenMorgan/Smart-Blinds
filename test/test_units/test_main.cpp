#include <unity.h>

#include "units.h"

using blinds::percentOf;
using blinds::stepsOf;

void setUp() {}
void tearDown() {}

static void percent() {
    TEST_ASSERT_EQUAL(0, percentOf(0, 104000));
    TEST_ASSERT_EQUAL(50, percentOf(52000, 104000));
    TEST_ASSERT_EQUAL(100, percentOf(104000, 104000));
    TEST_ASSERT_EQUAL(0, percentOf(519, 104000));
    TEST_ASSERT_EQUAL(1, percentOf(520, 104000));
    TEST_ASSERT_EQUAL(0, percentOf(-500, 104000));
    TEST_ASSERT_EQUAL(100, percentOf(110000, 104000));
    TEST_ASSERT_EQUAL(100, percentOf(9999999, 10000000));
}

static void steps() {
    TEST_ASSERT_EQUAL(0, stepsOf(0, 104000));
    TEST_ASSERT_EQUAL(1040, stepsOf(1, 104000));
    TEST_ASSERT_EQUAL(104000, stepsOf(100, 104000));
    TEST_ASSERT_EQUAL(10000000, stepsOf(100, 10000000));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(percent);
    RUN_TEST(steps);
    return UNITY_END();
}
