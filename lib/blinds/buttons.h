#pragma once

// The two wall buttons, HIGH = pressed, read every 50 ms. The wires run along the wall without a
// pull-up in the firmware, so a press needs two samples in a row: a spike must not move the blind.
// A button that is already HIGH at boot counts only after it was released. A release needs two
// samples as well: while the blind moves every press is a stop, so a bounce must not look like a new one.
//
// While loop() is blocked by a network call nobody samples. EdgeLatch, fed by a GPIO interrupt,
// remembers a whole press from that time; poll() accepts it if it is at most 2.2 s old. Moving a
// blind long after the press is worse than ignoring it.

#include <stdint.h>

namespace blinds {

constexpr uint32_t kSampleMs = 50;
constexpr uint32_t kMinPressMs = 40;
constexpr uint32_t kBlockedMs = 100;                   // a longer pause between two polls: loop() was blocked
constexpr uint32_t kMaxPressAgeMs = 2200;              // a dead broker blocks for 2 s (TCP timeout)

struct EdgeLatch {
    volatile uint32_t riseAt = 0;
    volatile uint32_t pressedAt = 0;
    volatile bool high = false;
    volatile bool pressed = false;                     // a whole press since the last take()

    // Interrupt, on both edges.
    __attribute__((always_inline)) inline void edge(bool level, uint32_t now) {
        if (level) {
            if (!high) riseAt = now;
            high = true;
        } else if (high) {
            high = false;
            if (now - riseAt >= kMinPressMs) {
                pressedAt = riseAt;
                pressed = true;
            }
        }
    }

    // A press, finished or not, that a waiting network call should make room for.
    bool waiting(uint32_t now) const {
        const uint32_t age = now - riseAt;
        return pressed || (high && age >= kMinPressMs && age <= kMaxPressAgeMs);
    }
};

struct ButtonInput {
    bool level;
    bool high;                                         // EdgeLatch, copied with interrupts off
    uint32_t riseAt;
    bool pressed;
    uint32_t pressedAt;
};

// Both: a new press while the other button is held or stuck, or both at once. It names no direction,
// so it starts nothing, but it stops a moving blind.
enum class Press : uint8_t { None, Up, Down, Both };

class Buttons {
public:
    // Every iteration of loop().
    Press poll(uint32_t now, const ButtonInput& up, const ButtonInput& down) {
        const bool blocked = started_ && now - polledAt_ >= kBlockedMs;
        const bool sample = !started_ || now - sampledAt_ >= kSampleMs;
        started_ = true;
        polledAt_ = now;
        if (sample) sampledAt_ = now;

        const bool pressedUp = up_.update(now, up, blocked, sample);
        const bool pressedDown = down_.update(now, down, blocked, sample);
        if (!pressedUp && !pressedDown) return Press::None;
        if ((pressedUp && (pressedDown || down.level)) || (pressedDown && up.level)) return Press::Both;
        return pressedUp ? Press::Up : Press::Down;
    }

private:
    struct Side {
        bool armed = false;                            // seen released since the last press
        bool wasHigh = false;
        uint8_t lows = 0;                              // LOW samples in a row, up to 2

        bool update(uint32_t now, const ButtonInput& in, bool blocked, bool sample) {
            bool press = false;
            if (blocked && armed && in.pressed && now - in.pressedAt <= kMaxPressAgeMs) {
                press = true;
                armed = false;
                lows = 0;
            }
            if (sample) {
                lows = in.level ? 0 : lows < 2 ? lows + 1 : 2;
                if (lows == 2) {
                    armed = true;
                } else if (in.level && wasHigh && armed) {
                    armed = false;
                    // Pressed long ago and still held: dropped, it needs a new press
                    if (!in.high || now - in.riseAt <= kMaxPressAgeMs) press = true;
                }
                wasHigh = in.level;
            }
            return press;
        }
    };

    Side up_, down_;
    uint32_t polledAt_ = 0;
    uint32_t sampledAt_ = 0;
    bool started_ = false;
};

}  // namespace blinds
