#pragma once

// The two wall buttons, HIGH = pressed, read every 50 ms. The wires run along the wall without a
// pull-up in the firmware, so a press needs two samples in a row: a spike must not move the blind.
// A button that is already HIGH at boot counts only after it was released. A release needs two
// samples as well: while the blind moves every press is a stop, so a bounce must not look like a new one.
//
// Stopping is quicker than starting: a false stop is harmless, a false start is not. While the blind moves,
// one HIGH of kMinStopMs on either line stops it, timed by the interrupt and so independent of the samples
// and of a blocked loop(). Shorter pulses are taken for noise: spikes, contact bounce and mains hum (10 ms).
// The interrupt numbers the pushes; each one is used once, so the push that started the blind does not stop it.
//
// Turning round (a wall switch with two positions has no other way to ask for it): when the push that stopped the
// blind is still HIGH after kTurnHoldMs, it is reported once more with its direction, TurnUp or TurnDown.
// Motion decides whether it is in time. It starts a movement, so it needs as much proof as any other start.
//
// While loop() is blocked by a network call nobody samples. EdgeLatch, fed by a GPIO interrupt,
// remembers a whole press from that time; poll() accepts it if it is at most 2.2 s old. Moving a
// blind long after the press is worse than ignoring it.

#include <stdint.h>

namespace blinds {

constexpr uint32_t kSampleMs = 50;
constexpr uint32_t kMinPressMs = 40;
constexpr uint32_t kMinStopMs = 15;                    // must be over 10 (hum) and under a 30 ms tap with bounce
constexpr uint32_t kTurnHoldMs = 100;                  // two samples, like any start
constexpr uint32_t kTurnWaitMs = 500;                  // bounce included; later the push only was a stop
constexpr uint32_t kReleaseMs = 50;                    // a shorter LOW is a bounce inside the same push
constexpr uint32_t kBlockedMs = 100;                   // a longer pause between two polls: loop() was blocked
constexpr uint32_t kMaxPressAgeMs = 2200;              // a dead broker blocks for 2 s (TCP timeout)

struct ButtonInput {
    bool level;
    bool high;                                         // EdgeLatch, copied with interrupts off
    uint32_t riseAt;
    bool pressed;
    uint32_t pressedAt;
    uint32_t push;                                     // number of the last push
    uint32_t tapped;                                   // the last push that had a finished HIGH of kMinStopMs
};

struct EdgeLatch {
    volatile uint32_t riseAt = 0;
    volatile uint32_t pressedAt = 0;
    volatile uint32_t lowSince = 0;                    // end of the last HIGH that was no spike
    volatile uint32_t push = 0;
    volatile uint32_t tapped = 0;
    volatile bool high = false;
    volatile bool pressed = false;                     // a whole press since the last take()

    // Interrupt, on both edges.
    __attribute__((always_inline)) inline void edge(bool level, uint32_t now) {
        if (level) {
            if (!high) {
                riseAt = now;
                if (now - lowSince >= kReleaseMs) push = push + 1;
            }
            high = true;
        } else if (high) {
            high = false;
            if (now - riseAt >= kMinStopMs) {
                lowSince = now;
                tapped = push;
            }
            if (now - riseAt >= kMinPressMs) {
                pressedAt = riseAt;
                pressed = true;
            }
        } else {
            lowSince = now;                            // it was HIGH since the boot
        }
    }

    // The state for one poll(). With interrupts off.
    ButtonInput take(bool level) {
        const ButtonInput in = {level, high, riseAt, pressed, pressedAt, push, tapped};
        pressed = false;
        return in;
    }

    // A press, finished or not, that a waiting network call should make room for.
    bool waiting(uint32_t now) const {
        const uint32_t age = now - riseAt;
        return pressed || (high && age >= kMinPressMs && age <= kMaxPressAgeMs);
    }
};

// Stop: any press while the blind moves; at rest a press while the other button is held or stuck, or both
// at once. It names no direction, so it never starts anything.
// TurnUp, TurnDown: follow a Stop, see above.
enum class Press : uint8_t { None, Up, Down, Stop, TurnUp, TurnDown };

class Buttons {
public:
    // Every iteration of loop().
    Press poll(uint32_t now, const ButtonInput& up, const ButtonInput& down, bool moving) {
        const bool blocked = started_ && now - polledAt_ >= kBlockedMs;
        const bool sample = !started_ || now - sampledAt_ >= kSampleMs;
        started_ = true;
        polledAt_ = now;
        if (sample) sampledAt_ = now;

        const bool tapUp = moving && up_.tap(now, up), tapDown = moving && down_.tap(now, down);
        const bool pressedUp = up_.update(now, up, blocked, sample);
        const bool pressedDown = down_.update(now, down, blocked, sample);
        if (tapUp != tapDown) turn_ = {tapUp ? int8_t{1} : int8_t{-1}, tapUp ? up.push : down.push, now};
        else if (tapUp) turn_.direction = 0;
        if (moving && (tapUp || tapDown || pressedUp || pressedDown)) return Press::Stop;
        const Press turn = turnRound(now, up, down);
        if (moving || turn != Press::None) return turn;
        up_.forget(up);
        down_.forget(down);
        if (!pressedUp && !pressedDown) return Press::None;
        if ((pressedUp && (pressedDown || down.level)) || (pressedDown && up.level)) return Press::Stop;
        return pressedUp ? Press::Up : Press::Down;
    }

private:
    struct Side {
        bool armed = false;                            // seen released since the last press
        bool wasHigh = false;
        uint8_t lows = 0;                              // LOW samples in a row, up to 2
        uint32_t used = 0;                             // pushes up to this number are dealt with

        static bool newer(uint32_t a, uint32_t b) { return static_cast<int32_t>(a - b) > 0; }

        // While the blind moves: a new push, finished or not. It must not start anything afterwards.
        bool tap(uint32_t now, const ButtonInput& in) {
            // Signed: the interrupt may be newer than now
            const bool held = in.level && in.high && static_cast<int32_t>(now - in.riseAt) >= static_cast<int32_t>(kMinStopMs);
            if (!newer(in.tapped, used) && !(held && newer(in.push, used))) return false;
            used = in.push;
            armed = false;
            lows = 0;
            return true;
        }
        // At rest: a tap too short to start the blind, or a button still held, must not stop a later move
        void forget(const ButtonInput& in) {
            if (newer(in.tapped, used)) used = in.tapped;
            if (in.level && wasHigh && !armed) used = in.push;
        }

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

    // The push that stopped the blind, while it may still turn it round
    struct Turn {
        int8_t direction = 0;                          // 0: none
        uint32_t push = 0;
        uint32_t since = 0;
    };
    Press turnRound(uint32_t now, const ButtonInput& up, const ButtonInput& down) {
        if (turn_.direction == 0) return Press::None;
        const ButtonInput& in = turn_.direction > 0 ? up : down;
        const ButtonInput& other = turn_.direction > 0 ? down : up;
        if (in.push != turn_.push || other.level || now - turn_.since > kTurnWaitMs) {
            turn_.direction = 0;
            return Press::None;
        }
        // Signed: the interrupt may be newer than now
        if (!in.level || !in.high || static_cast<int32_t>(now - in.riseAt) < static_cast<int32_t>(kTurnHoldMs)) return Press::None;
        // Older: loop() was blocked meanwhile
        const bool late = now - in.riseAt > kTurnHoldMs + kTurnWaitMs;
        const Press press = late ? Press::None : turn_.direction > 0 ? Press::TurnUp : Press::TurnDown;
        turn_.direction = 0;
        return press;
    }

    Side up_, down_;
    Turn turn_;
    uint32_t polledAt_ = 0;
    uint32_t sampledAt_ = 0;
    bool started_ = false;
};

}  // namespace blinds
