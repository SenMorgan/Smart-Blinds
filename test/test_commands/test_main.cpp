#include <initializer_list>

#include <unity.h>

#include "commands.h"

using namespace blinds;

void setUp() {}
void tearDown() {}

static Command parse(const char* topic, const char* payload) {
    return parseCommand(topic, reinterpret_cast<const uint8_t*>(payload), strlen(payload));
}
static void expect(CommandKind kind, const char* topic, const char* payload) {
    TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(kind), static_cast<int>(parse(topic, payload).kind), payload);
}

static void cover_words() {
    const char* topic = "smart-blinds/cover/set";
    expect(CommandKind::Open, topic, "OPEN");
    expect(CommandKind::Close, topic, "CLOSE");
    expect(CommandKind::Stop, topic, "STOP");
    for (const char* bad : {"open", "OPEN ", "", "PRESS", "OPENX"}) expect(CommandKind::Invalid, topic, bad);
    TEST_ASSERT_TRUE(parse(topic, "x").control == Control::Cover);
}

static void positions() {
    const char* topic = "smart-blinds/cover/position/set";
    for (const char* good : {"0", "50", "100", "50.0"}) expect(CommandKind::Position, topic, good);
    TEST_ASSERT_EQUAL(50, parse(topic, "50.0").value);
    for (const char* bad : {"250", "-1", "101", "50.5", "abc", "nan", "", "None"}) expect(CommandKind::Invalid, topic, bad);
    TEST_ASSERT_TRUE(parse(topic, "250").control == Control::Cover);
}

static void buttons_take_only_press() {
    const struct { const char* topic; CommandKind kind; } all[] = {
        {"smart-blinds/correct_up/set", CommandKind::CorrectUp},
        {"smart-blinds/correct_down/set", CommandKind::CorrectDown},
        {"smart-blinds/set_closed/set", CommandKind::SetClosed}};
    for (const auto& b : all) {
        expect(b.kind, b.topic, "PRESS");
        for (const char* bad : {"press", "", "ON", "1"}) expect(CommandKind::Invalid, b.topic, bad);
    }
}

static void numbers() {
    const struct { const char* topic; CommandKind kind; const char *lo, *hi, *below, *above; } all[] = {
        {"smart-blinds/correct_step/set", CommandKind::CorrectStep, "100", "10000", "99", "10001"},
        {"smart-blinds/max_position/set", CommandKind::MaxPosition, "1000", "10000000", "999", "10000001"},
        {"smart-blinds/max_speed/set", CommandKind::MaxSpeed, "100", "5000", "99", "5001"},
        {"smart-blinds/acceleration/set", CommandKind::Acceleration, "100", "20000", "99", "20001"}};
    for (const auto& n : all) {
        expect(n.kind, n.topic, n.lo);
        expect(n.kind, n.topic, n.hi);
        expect(CommandKind::Invalid, n.topic, n.below);
        expect(CommandKind::Invalid, n.topic, n.above);
        TEST_ASSERT_TRUE(parse(n.topic, n.above).control != Control::None);
    }
}

static void unknown_topics() {
    expect(CommandKind::Invalid, "smart-blinds/other/set", "OPEN");
    expect(CommandKind::Invalid, "blinds/set", "OPEN");
    TEST_ASSERT_TRUE(parseCommand(nullptr, nullptr, 0).kind == CommandKind::Invalid);
}

static void texts() {
    TEST_ASSERT_EQUAL_STRING("opening", coverStateText(CoverState::Opening));
    TEST_ASSERT_EQUAL_STRING("closing", coverStateText(CoverState::Closing));
    TEST_ASSERT_EQUAL_STRING("stopped", coverStateText(CoverState::Stopped));
    TEST_ASSERT_EQUAL_STRING("None", coverStateText(CoverState::Unknown));
    TEST_ASSERT_EQUAL_STRING("none", stopReasonText(StopReason::None));
    TEST_ASSERT_EQUAL_STRING("loop_stall", stopReasonText(StopReason::LoopStall));
    TEST_ASSERT_EQUAL_STRING("restart", stopReasonText(StopReason::Restart));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(cover_words);
    RUN_TEST(positions);
    RUN_TEST(buttons_take_only_press);
    RUN_TEST(numbers);
    RUN_TEST(unknown_topics);
    RUN_TEST(texts);
    return UNITY_END();
}
