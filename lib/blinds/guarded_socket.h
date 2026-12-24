#pragma once

// A socket for PubSubClient that does not make loop() wait.
//
// PubSubClient waits up to 3 s for the rest of a packet that arrives in pieces, a write waits up to
// the TCP timeout for room in the send buffer, and stop() waits up to 300 ms for acknowledgements.
// This class sits between it and WiFiClient:
//  - available() reports a packet only when all of it is there, so reading never waits. Standing
//    still, a packet too large for the receive window is let through (it could never complete).
//  - setMoving(true): a write without room fails at once; stop() only marks the connection dead,
//    and the real stop() follows in setMoving(false).
//  - a pressed wall button ends the wait for the broker's answer to a connect (setCancel).
// connect() itself (name lookup and TCP) cannot be shortened: it is called only at rest.
//
// Base's functions call each other through the vtable and so reach this class. Nothing here may call
// a function of Base that calls back into the same function: see take().
//
// Base: WiFiClient, or a fake with the same virtual functions.

#include <stddef.h>
#include <stdint.h>

namespace blinds {

template <class Base>
class GuardedSocket : public Base {
public:
    static constexpr uint32_t kMaxHeldBytes = 1024;
    static constexpr uint32_t kMovingWriteMs = 5;      // a write that has room does not wait at all

    void setCancel(bool (*cancel)()) { cancel_ = cancel; }

    void setMoving(bool moving) {
        if (moving == moving_) return;
        moving_ = moving;
        if (moving) return;
        if (dead_) {
            Base::stop();
            forget();
        }
    }
    bool isDead() const { return dead_; }

    using Base::connect;
    int connect(const char* host, uint16_t port) override {
        if (moving_) return 0;
        if (dead_) Base::stop();
        forget();
        handshake_ = Base::connect(host, port) != 0;
        return handshake_ ? 1 : 0;
    }

    uint8_t connected() override { return dead_ ? 0 : Base::connected(); }

    int available() override {
        if (dead_) return 0;
        if (handshake_ && cancel_ != nullptr && cancel_()) cancelled_ = true;
        if (cancelled_) return 1;                      // read() fails, the client gives the connect up
        if (credit_ > 0) return static_cast<int>(credit_);
        while (!headComplete() && Base::available() > 0) {
            if (!take(head_[headLength_])) break;
            ++headLength_;
        }
        if (!headComplete()) return 0;
        const uint32_t rest = remainingLength();
        const uint32_t here = static_cast<uint32_t>(Base::available());
        if (here < rest && (moving_ || rest <= kMaxHeldBytes)) return 0;
        credit_ = headLength_ + rest;
        handshake_ = false;
        return static_cast<int>(credit_);
    }

    int read() override {
        if (dead_ || cancelled_) return -1;
        if (credit_ == 0 && available() == 0) return -1;
        uint8_t byte;
        if (headRead_ < headLength_) {
            byte = head_[headRead_++];
        } else if (!take(byte)) {
            return -1;                                 // only a packet that was let through incomplete
        }
        if (--credit_ == 0) headLength_ = headRead_ = 0;
        return byte;
    }

    int read(uint8_t* buffer, size_t size) override {
        size_t done = 0;
        while (done < size && available() > 0) {
            const int byte = read();
            if (byte < 0) break;
            buffer[done++] = static_cast<uint8_t>(byte);
        }
        return static_cast<int>(done);
    }

    size_t write(uint8_t byte) override { return write(&byte, 1); }
    size_t write(const uint8_t* data, size_t size) override {
        if (dead_ || cancelled_) return 0;
        if (!moving_) return Base::write(data, size);
        if (static_cast<size_t>(Base::availableForWrite()) < size) return 0;
        const unsigned long timeout = Base::getTimeout();
        Base::setTimeout(kMovingWriteMs);              // lwIP can also refuse for want of a segment
        const size_t written = Base::write(data, size);
        Base::setTimeout(timeout);
        return written;
    }

    int availableForWrite() override { return dead_ ? 0 : Base::availableForWrite(); }

    void flush() override {
        if (!moving_ && !dead_) Base::flush();
    }

    void stop() override {
        if (moving_) {
            dead_ = true;
            return;
        }
        Base::stop();
        forget();
    }

private:
    // One byte from the network. Never Base::read(): WiFiClient's asks the virtual available() first,
    // which is the one above, and that would call back here without end.
    bool take(uint8_t& byte) { return Base::available() > 0 && Base::read(&byte, 1) == 1; }

    // Fixed header: the packet type, then 1 to 4 length bytes; the last one has no top bit.
    bool headComplete() const { return headLength_ >= 2 && ((head_[headLength_ - 1] & 0x80) == 0 || headLength_ == sizeof head_); }
    uint32_t remainingLength() const {
        if ((head_[headLength_ - 1] & 0x80) != 0) return 0;      // malformed: the client drops the connection
        uint32_t length = 0;
        for (uint8_t i = headLength_ - 1; i > 0; --i) length = length << 7 | (head_[i] & 0x7F);
        return length;
    }
    void forget() {
        dead_ = cancelled_ = handshake_ = false;
        credit_ = 0;
        headLength_ = headRead_ = 0;
    }

    bool (*cancel_)() = nullptr;
    uint32_t credit_ = 0;                              // bytes of the current packet still to be read
    uint8_t head_[5] = {};
    uint8_t headLength_ = 0;
    uint8_t headRead_ = 0;
    bool moving_ = false;
    bool dead_ = false;
    bool handshake_ = false;
    bool cancelled_ = false;
};

}  // namespace blinds
