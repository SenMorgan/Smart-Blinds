#include <initializer_list>
#include <stdlib.h>

#include <unity.h>

#include "app.h"                                       // PlatformIO finds libraries only through this file
#include "ha_discovery.h"
#include "sim.h"

void setUp() {}
void tearDown() {}

static const char* const kCommands[] = {
    "smart-blinds/cover/set", "smart-blinds/cover/position/set", "smart-blinds/correct_up/set",
    "smart-blinds/correct_down/set", "smart-blinds/set_closed/set", "smart-blinds/correct_step/set",
    "smart-blinds/max_position/set", "smart-blinds/max_speed/set", "smart-blinds/acceleration/set"};
static const char* const kStates[] = {
    "smart-blinds/cover/position", "smart-blinds/cover/state", "smart-blinds/correct_step/state",
    "smart-blinds/max_position/state", "smart-blinds/max_speed/state", "smart-blinds/acceleration/state"};

static void retainCommands(Sim& s) {
    for (const char* topic : kCommands) s.broker.setRetained(topic, "PRESS");
    s.broker.setRetained(kSet, "OPEN");
    s.broker.setRetained(kPositionSet, "100");
    s.broker.setRetained("smart-blinds/max_speed/set", "500");
}

static void retained_commands_are_deleted_and_do_not_move() {
    Sim s;
    retainCommands(s);
    s.boot();
    s.run(30000);
    TEST_ASSERT_EQUAL(0, s.driver().arms);
    TEST_ASSERT_EQUAL(2000, s.motion().settings().maxSpeed);
    for (const char* topic : kCommands) TEST_ASSERT_NULL_MESSAGE(s.broker.retained(topic), topic);
}

// A broker whose rules refuse the deletion replays them on every connect.
static void retained_commands_that_cannot_be_deleted_do_not_move() {
    Sim s;
    retainCommands(s);
    s.broker.denyPublish = [](const std::string&, const Message& m) { return m.payload.empty(); };
    s.boot();
    s.run(10000);
    s.wifi = false;
    s.run(1000);
    s.wifi = true;
    s.run(30000);
    TEST_ASSERT_TRUE(s.mqtt().connectAttempts >= 2);
    TEST_ASSERT_EQUAL(0, s.driver().arms);
    TEST_ASSERT_EQUAL(2000, s.motion().settings().maxSpeed);
}

static void everything_is_announced() {
    Sim s;
    s.boot();
    s.run(10);
    EXPECT_TEXT("online", s.kept(kAvailability));
    TEST_ASSERT_NOT_NULL(s.broker.retained("homeassistant/device/smart_blinds/config"));
    for (const char* topic : kStates) TEST_ASSERT_NOT_NULL_MESSAGE(s.broker.retained(topic), topic);
    TEST_ASSERT_EQUAL(0, s.broker.violations);
}

static void no_connect_while_moving() {
    Sim s;
    s.boot();
    s.online();
    s.command(kSet, "OPEN");
    s.run(3000);
    s.broker.up = false;
    s.broker.restart(true);
    const int attempts = s.mqtt().connectAttempts;
    TEST_ASSERT_TRUE(s.runUntil(Phase::Holding));
    s.run(1900);
    TEST_ASSERT_EQUAL(attempts, s.mqtt().connectAttempts);
    TEST_ASSERT_EQUAL(104000, s.motor());
    s.broker.up = true;
    s.run(65000);
    EXPECT_TEXT("100", s.kept(kPosition));
    EXPECT_TEXT("stopped", s.kept(kState));
}

static void reconnect_pauses_grow_from_5_to_60_s() {
    Sim s;
    s.broker.up = false;
    s.boot();
    s.run(300000);
    const std::vector<uint32_t>& t = s.mqtt().connectTimes;
    const uint32_t pauses[] = {5000, 10000, 20000, 40000, 60000, 60000};
    for (size_t i = 0; i < 6; ++i) TEST_ASSERT_UINT32_WITHIN(5, pauses[i], t.at(i + 1) - t.at(i));
}

static void wall_buttons_work_without_wifi_and_without_a_broker() {
    for (bool wifi : {false, true}) {
        Sim s;
        s.wifi = wifi;
        s.broker.up = false;
        s.boot();
        s.mqtt().connectBlocksMs = 2000;
        s.run(500);
        s.press(&Sim::up);
        TEST_ASSERT_TRUE(s.phase() == Phase::Moving);
        s.run(3000);
        s.press(&Sim::up);
        TEST_ASSERT_TRUE(s.runUntil(Phase::Idle, 4000));
        TEST_ASSERT_TRUE(s.motor() > 1000);
        TEST_ASSERT_EQUAL(s.motor(), s.motion().position());
    }
}

static void a_press_during_a_blocking_connect_counts() {
    Sim s;
    s.broker.up = false;
    s.boot();
    s.run(4000);
    s.stall(500);                                      // stands for the connect
    s.device->latchUp.edge(true, s.clock.now());
    s.stall(120);
    s.device->latchUp.edge(false, s.clock.now());
    s.stall(1000);
    s.run(5);
    TEST_ASSERT_TRUE(s.phase() == Phase::Moving);
}

static void ha_online_repeats_the_states() {
    Sim s;
    s.boot();
    s.run(20000);
    s.broker.clearLog();
    s.broker.publishFrom("homeassistant/status", "online");
    s.run(5100);
    for (const char* topic : kStates) TEST_ASSERT_EQUAL_MESSAGE(1, s.broker.count(topic), topic);
    TEST_ASSERT_EQUAL(1, s.broker.count(kDocument));
}

static void a_failed_discovery_closes_the_connection() {
    Sim s;
    s.boot();
    s.mqtt().failWriteAfterBytes = 300;
    s.run(100);
    TEST_ASSERT_EQUAL(1, s.device->socket.stops);
    TEST_ASSERT_FALSE(s.broker.has(kAvailability, "online"));
    s.mqtt().failWriteAfterBytes = -1;
    s.run(6000);
    EXPECT_TEXT("online", s.kept(kAvailability));
}

static void a_full_send_buffer_skips_messages() {
    Sim s;
    s.boot();
    s.online();
    s.run(10000);                                      // past the repetition 10 s after the connect
    s.command(kSet, "OPEN");
    s.run(2000);
    s.device->socket.writable = 10;
    s.broker.clearLog();
    TEST_ASSERT_TRUE(s.runUntil(Phase::Holding));
    s.run(100);
    TEST_ASSERT_EQUAL(0, s.broker.log.size());
    TEST_ASSERT_EQUAL(104000, s.motor());
    s.device->socket.writable = 1072;
    s.run(5);
    TEST_ASSERT_EQUAL(2, s.broker.log.size());
    EXPECT_TEXT("100", s.broker.log.at(0).payload);
    EXPECT_TEXT("stopped", s.broker.log.at(1).payload);
}

static void a_stalled_loop_stops_the_motor() {
    Sim s;
    s.boot();
    s.online();
    s.command(kSet, "OPEN");
    for (int i = 0; i < 20000 && s.motor() < 20000; ++i) s.run(1);
    TEST_ASSERT_TRUE(s.driver().pulsing());
    s.stall(250 + 1111 + 40);
    TEST_ASSERT_FALSE(s.driver().pulsing());
    s.stall(1600);
    TEST_ASSERT_TRUE(s.runUntil(Phase::Idle, 2100));
    TEST_ASSERT_EQUAL(s.motor(), s.motion().position());
    s.run(20000);
    TEST_ASSERT_EQUAL(1, s.driver().arms);
    TEST_ASSERT_TRUE(s.documentHas("\"stop_reason\":\"loop_stall\""));
    TEST_ASSERT_TRUE(s.app().longestPauseMs() >= 3000);
}

static void stop_command_during_a_move() {
    Sim s;
    s.boot();
    s.online();
    s.command(kSet, "OPEN");
    s.run(5000);
    s.command(kSet, "STOP");
    TEST_ASSERT_TRUE(s.runUntil(Phase::Idle, 3300));
    s.run(10);
    TEST_ASSERT_TRUE(s.documentHas("\"stop_reason\":\"command\""));
    EXPECT_TEXT("stopped", s.kept(kState));
}

static void stop_is_obeyed_right_after_a_connect() {
    Sim s;
    s.broker.up = false;
    s.boot();
    s.run(100);
    s.press(&Sim::up, 100);
    s.press(&Sim::up, 100);
    TEST_ASSERT_TRUE(s.phase() == Phase::Moving);
    s.runUntil(Phase::Idle);
    s.broker.up = true;
    for (int i = 0; i < 70000 && !s.device->link.connected(); ++i) s.run(1);
    s.press(&Sim::down, 100);
    TEST_ASSERT_TRUE(s.phase() == Phase::Moving);
    s.command(kSet, "OPEN");                           // within the guard: ignored
    s.run(500);
    EXPECT_TEXT("closing", s.last(kState));
    s.command(kSet, "STOP");
    TEST_ASSERT_TRUE(s.runUntil(Phase::Holding, 1500));
}

static void wifi_lost_during_a_move() {
    Sim s;
    s.boot();
    s.online();
    s.command(kSet, "OPEN");
    s.run(5000);
    s.wifi = false;
    TEST_ASSERT_TRUE(s.runUntil(Phase::Idle));
    TEST_ASSERT_EQUAL(104000, s.motor());
    s.wifi = true;
    s.run(70000);
    EXPECT_TEXT("100", s.kept(kPosition));
    TEST_ASSERT_EQUAL(1, s.driver().arms);             // the reconnection repeats nothing
}

static void a_command_from_before_a_loss_is_not_carried_out() {
    Sim s;
    s.boot();
    s.online();
    s.wifi = false;
    s.broker.publishFrom(kSet, "OPEN");
    s.run(10000);
    s.wifi = true;
    s.run(70000);
    TEST_ASSERT_EQUAL(0, s.driver().arms);
}

static void an_update_goes_offline_and_starts_nothing() {
    Sim s;
    s.boot();
    s.online();
    s.command("smart-blinds/max_speed/set", "1500");
    s.app().prepareForUpdate();
    EXPECT_TEXT("offline", s.kept(kAvailability));
    TEST_ASSERT_EQUAL(1, s.settingsFlash.writeCount);
    TEST_ASSERT_FALSE(s.driver().enabled);
    s.press(&Sim::up);
    TEST_ASSERT_EQUAL(0, s.driver().arms);
    s.app().resume();                                  // the update failed
    s.run(4000);
    EXPECT_TEXT("online", s.kept(kAvailability));
    TEST_ASSERT_EQUAL(0, s.driver().arms);
    s.command(kSet, "OPEN");
    TEST_ASSERT_TRUE(s.phase() == Phase::Moving);
}

static void a_refused_update_during_a_move_changes_nothing() {
    Sim s;
    s.boot();
    s.online();
    s.command(kSet, "OPEN");
    s.run(3000);
    s.app().resume();
    TEST_ASSERT_TRUE(s.runUntil(Phase::Idle));
    TEST_ASSERT_EQUAL(104000, s.motor());
}

static void the_socket_knows_when_the_motor_turns() {
    Sim s;
    s.boot();
    s.online();
    TEST_ASSERT_FALSE(s.device->socket.moving);
    s.broker.publishFrom(kSet, "OPEN");
    for (int i = 0; i < 10 && s.phase() == Phase::Idle; ++i) s.run(1);
    TEST_ASSERT_TRUE(s.device->socket.moving);
    s.runUntil(Phase::Idle);
    s.run(1);
    TEST_ASSERT_FALSE(s.device->socket.moving);
}

static void a_connection_that_breaks_during_a_move_is_closed_at_rest() {
    Sim s;
    s.boot();
    s.online();
    s.command(kSet, "OPEN");
    s.run(2000);
    s.mqtt().failPublishes = 1;
    s.run(2000);
    TEST_ASSERT_TRUE(s.device->socket.isDead());
    TEST_ASSERT_EQUAL(0, s.device->socket.stops);
    TEST_ASSERT_TRUE(s.runUntil(Phase::Idle));
    TEST_ASSERT_EQUAL(104000, s.motor());
    s.run(30000);
    TEST_ASSERT_TRUE(s.device->socket.stops >= 1);
    EXPECT_TEXT("100", s.kept(kPosition));
    EXPECT_TEXT("stopped", s.kept(kState));
    TEST_ASSERT_EQUAL(1, s.driver().arms);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(retained_commands_are_deleted_and_do_not_move);
    RUN_TEST(retained_commands_that_cannot_be_deleted_do_not_move);
    RUN_TEST(everything_is_announced);
    RUN_TEST(no_connect_while_moving);
    RUN_TEST(reconnect_pauses_grow_from_5_to_60_s);
    RUN_TEST(wall_buttons_work_without_wifi_and_without_a_broker);
    RUN_TEST(a_press_during_a_blocking_connect_counts);
    RUN_TEST(ha_online_repeats_the_states);
    RUN_TEST(a_failed_discovery_closes_the_connection);
    RUN_TEST(a_full_send_buffer_skips_messages);
    RUN_TEST(a_stalled_loop_stops_the_motor);
    RUN_TEST(stop_command_during_a_move);
    RUN_TEST(stop_is_obeyed_right_after_a_connect);
    RUN_TEST(wifi_lost_during_a_move);
    RUN_TEST(a_command_from_before_a_loss_is_not_carried_out);
    RUN_TEST(an_update_goes_offline_and_starts_nothing);
    RUN_TEST(a_refused_update_during_a_move_changes_nothing);
    RUN_TEST(the_socket_knows_when_the_motor_turns);
    RUN_TEST(a_connection_that_breaks_during_a_move_is_closed_at_rest);
    return UNITY_END();
}
