#include <initializer_list>

#include <unity.h>

#include <deque>
#include <string>

#include "guarded_socket.h"

using namespace blinds;

// WiFiClient of core 3.1.2. Its functions call each other through the vtable, so a derived class is
// called back: read() and connected() ask available(), connect() by name calls stop(). The fake does
// the same, or a recursion would show only on the device. read(buffer) goes straight to the data.
struct FakeClient {
    virtual ~FakeClient() = default;
    std::deque<uint8_t> in;
    std::string out;
    int room = 1072, stops = 0, flushes = 0;
    bool open = false, closing = false;                // closing: the other end has closed, data may be left
    unsigned long timeout = 2000, timeoutAtWrite = 0;

    void feed(const std::string& bytes) { in.insert(in.end(), bytes.begin(), bytes.end()); }
    void setTimeout(unsigned long ms) { timeout = ms; }
    unsigned long getTimeout() const { return timeout; }

    virtual int connect(const char*, uint16_t) {
        if (open) stop();
        open = true;
        return 1;
    }
    virtual uint8_t connected() { return open && (!closing || available() > 0); }
    virtual int available() { return static_cast<int>(in.size()); }
    virtual int read() {
        if (available() == 0) return -1;
        const int byte = in.front();
        in.pop_front();
        return byte;
    }
    virtual int read(uint8_t* buffer, size_t size) {
        size_t n = 0;
        for (; n < size && !in.empty(); ++n) {
            buffer[n] = in.front();
            in.pop_front();
        }
        return static_cast<int>(n);
    }
    virtual size_t write(uint8_t byte) { return write(&byte, 1); }
    virtual size_t write(const uint8_t* data, size_t size) {
        timeoutAtWrite = timeout;
        out.append(reinterpret_cast<const char*>(data), size);
        return size;
    }
    virtual int availableForWrite() { return room; }
    virtual void flush() { ++flushes; }
    virtual void stop() { ++stops; open = closing = false; in.clear(); }
};

typedef GuardedSocket<FakeClient> Sock;

static bool cancelWanted;

void setUp() { cancelWanted = false; }
void tearDown() {}

static std::string readAll(Sock& s) {
    std::string bytes;
    while (s.available() > 0) {
        const int byte = s.read();
        if (byte < 0) break;
        bytes.push_back(static_cast<char>(byte));
    }
    return bytes;
}
static void handshake(Sock& s) {
    s.connect("broker", 1883);
    s.feed(std::string("\x20\x02\x00\x00", 4));
    TEST_ASSERT_EQUAL(4, readAll(s).size());
}

static void a_packet_shows_only_when_complete() {
    for (bool moving : {false, true}) {
        Sock s;
        handshake(s);
        s.setMoving(moving);
        const std::string packet = std::string("\x30\x05", 2) + "abcde";
        for (size_t i = 0; i + 1 < packet.size(); ++i) {
            s.feed(packet.substr(i, 1));
            TEST_ASSERT_EQUAL(0, s.available());
        }
        s.feed(packet.substr(6));
        s.feed("\x30");                                // the beginning of the next one
        TEST_ASSERT_EQUAL(7, s.available());
        for (size_t i = 0; i < packet.size(); ++i) {
            TEST_ASSERT_EQUAL(packet.size() - i, s.available());
            TEST_ASSERT_EQUAL(static_cast<uint8_t>(packet[i]), s.read());
        }
        TEST_ASSERT_EQUAL(0, s.available());
        TEST_ASSERT_EQUAL(-1, s.read());
    }
}

static void several_packets_and_an_empty_one() {
    Sock s;
    handshake(s);
    s.feed(std::string("\xD0\x00\x30\x01x", 5));
    TEST_ASSERT_EQUAL(2, s.available());
    TEST_ASSERT_EQUAL(5, readAll(s).size());
}

static void long_length_field() {
    Sock s;
    handshake(s);
    s.feed("\x30\xC8\x01");                             // 200 bytes
    s.feed(std::string(199, 'x'));
    TEST_ASSERT_EQUAL(0, s.available());
    s.feed("x");
    TEST_ASSERT_EQUAL(203, s.available());
}

static void a_huge_packet_waits_only_while_moving() {
    Sock s;
    handshake(s);
    s.setMoving(true);
    s.feed("\x30\x88\x27");                             // 5000 bytes, more than the receive window
    s.feed(std::string(100, 'x'));
    TEST_ASSERT_EQUAL(0, s.available());
    s.setMoving(false);
    TEST_ASSERT_TRUE(s.available() > 0);
}

static void a_malformed_length_reaches_the_client() {
    Sock s;
    handshake(s);
    s.feed("\x30\xFF\xFF\xFF\xFF\xFF");
    TEST_ASSERT_EQUAL(5, s.available());
}

static void moving_writes_do_not_wait() {
    Sock s;
    handshake(s);
    s.setMoving(true);
    s.room = 9;
    TEST_ASSERT_EQUAL(0, s.write(reinterpret_cast<const uint8_t*>("0123456789"), 10));
    TEST_ASSERT_EQUAL(0, s.out.size());
    TEST_ASSERT_EQUAL(9, s.write(reinterpret_cast<const uint8_t*>("012345678"), 9));
    TEST_ASSERT_EQUAL(Sock::kMovingWriteMs, s.timeoutAtWrite);
    TEST_ASSERT_EQUAL(2000, s.timeout);
    s.setMoving(false);
    s.room = 0;
    TEST_ASSERT_EQUAL(1, s.write(reinterpret_cast<const uint8_t*>("x"), 1));
    TEST_ASSERT_EQUAL(2000, s.timeoutAtWrite);
}

static void moving_stop_is_postponed() {
    Sock s;
    handshake(s);
    s.setMoving(true);
    s.flush();
    s.stop();
    s.feed(std::string("\xD0\x00", 2));
    TEST_ASSERT_EQUAL(0, s.stops);
    TEST_ASSERT_EQUAL(0, s.flushes);
    TEST_ASSERT_EQUAL(0, s.connected());
    TEST_ASSERT_EQUAL(0, s.available());
    TEST_ASSERT_EQUAL(0, s.availableForWrite());
    TEST_ASSERT_EQUAL(0, s.write(1));
    TEST_ASSERT_EQUAL(0, s.connect("broker", 1883));
    s.setMoving(false);
    TEST_ASSERT_EQUAL(1, s.stops);
    handshake(s);
    TEST_ASSERT_EQUAL(1, s.connected());
}

static void a_button_ends_the_wait_for_the_broker() {
    Sock s;
    s.setCancel([] { return cancelWanted; });
    s.connect("broker", 1883);
    TEST_ASSERT_EQUAL(0, s.available());
    cancelWanted = true;
    TEST_ASSERT_TRUE(s.available() > 0);                // PubSubClient leaves its loop ...
    TEST_ASSERT_EQUAL(-1, s.read());                    // ... fails to read and calls stop()
    s.stop();
    TEST_ASSERT_EQUAL(1, s.stops);
    cancelWanted = false;
    handshake(s);
    cancelWanted = true;                                // an open connection is not given up
    TEST_ASSERT_EQUAL(0, s.available());
    TEST_ASSERT_EQUAL(1, s.connected());
}

static void data_left_after_the_other_end_closed() {
    Sock s;
    handshake(s);
    s.feed(std::string("\x30\x01x\x30", 4));           // a packet, and the first byte of one that never ends
    s.closing = true;
    TEST_ASSERT_EQUAL(1, s.connected());
    TEST_ASSERT_EQUAL(3, readAll(s).size());
    TEST_ASSERT_EQUAL(0, s.connected());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(a_packet_shows_only_when_complete);
    RUN_TEST(several_packets_and_an_empty_one);
    RUN_TEST(long_length_field);
    RUN_TEST(a_huge_packet_waits_only_while_moving);
    RUN_TEST(a_malformed_length_reaches_the_client);
    RUN_TEST(moving_writes_do_not_wait);
    RUN_TEST(moving_stop_is_postponed);
    RUN_TEST(a_button_ends_the_wait_for_the_broker);
    RUN_TEST(data_left_after_the_other_end_closed);
    return UNITY_END();
}
