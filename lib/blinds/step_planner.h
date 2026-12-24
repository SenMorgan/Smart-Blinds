#pragma once

// The speed ramp of one move, computed step by step in the timer interrupt (David Austin's
// integer approximation). onTimer() uses 32-bit integers only: no float, no 64-bit division, no
// call into flash. Everything else runs in loop().
//
// Dead-man rule: loop() calls kick() in every iteration. After 250 ms without it the ramp ends in
// a normal stop. A stuck loop cannot read the wall buttons or STOP, so the motor must not run on.

#include <math.h>
#include <stdint.h>

#if defined(ESP8266)
#include <Arduino.h>
#endif

namespace blinds {

constexpr uint32_t kTicksPerSecond = 5000000;          // timer1 with TIM_DIV16
constexpr uint32_t kLoopStallTicks = 1250000;          // 250 ms

// The interrupt must not see a half-written plan.
class IrqGuard {
#if defined(ESP8266)
public:
    IrqGuard() : saved_(xt_rsil(15)) {}
    ~IrqGuard() { xt_wsr_ps(saved_); }

private:
    uint32_t saved_;
#else
public:
    IrqGuard() {}
    ~IrqGuard() {}
#endif
};

class StepPlanner {
public:
    // Only while !running().
    void configure(uint16_t maxSpeed, uint16_t acceleration) {
        fastest_ = (kTicksPerSecond << kShift) / maxSpeed;
        slowest_ = static_cast<uint32_t>(0.676f * static_cast<float>(kTicksPerSecond) *
                                         sqrtf(2.0f / static_cast<float>(acceleration)) * (1 << kShift));
        if (slowest_ < fastest_) slowest_ = fastest_;
    }

    // Returns the pause before the first step in ticks; 0: nothing to do.
    uint32_t start(uint32_t steps) {
        IrqGuard guard;
        done_ = 0;
        total_ = steps;
        ramp_ = 0;
        rest_ = 0;
        pause_ = slowest_;
        sinceKick_ = 0;
        stopping_ = false;
        stalled_ = false;
        running_ = steps != 0;
        return running_ ? pause_ >> kShift : 0;
    }

    // A new length of the running move, counted from its start. Takes a requested stop back. When it
    // is nearer than the stopping distance the move overshoots; stepsDone() tells the truth.
    // False: the move has ended, or the dead-man rule is ending it.
    bool setTotal(uint32_t steps) {
        IrqGuard guard;
        if (!running_ || stalled_) return false;
        total_ = steps;
        stopping_ = false;
        return true;
    }

    void requestStop() { stopping_ = true; }
    void kick() { sinceKick_ = 0; }

    bool running() const { return running_; }
    uint32_t stepsDone() const { return done_; }       // of the current or the last move
    bool stalled() const { return stalled_; }          // the dead-man rule ended the last move
    bool stallStopping() const { return running_ && stalled_; }

    // Interrupt: one step is being made. Returns the pause before the next one, 0: finished.
    __attribute__((always_inline)) inline uint32_t onTimer() {
        const uint32_t done = done_ + 1;
        done_ = done;
        sinceKick_ = sinceKick_ + (pause_ >> kShift);
        if (sinceKick_ > kLoopStallTicks && !stalled_) {
            stalled_ = true;
            stopping_ = true;
        }
        const uint32_t total = total_;
        const uint32_t left = stopping_ || total <= done ? 0 : total - done;
        // ramp_ steps are needed to stop after a step at the present speed
        if (left == 0 && ramp_ == 0) {
            running_ = false;
            return 0;
        }
        if (left >= ramp_ + 2 && pause_ > fastest_) {
            if (rest_ < 0) rest_ = 0;
            ++ramp_;
            const uint32_t divisor = 4 * ramp_ + 1;
            const uint32_t dividend = 2 * pause_ + static_cast<uint32_t>(rest_);
            const uint32_t change = dividend / divisor;
            rest_ = static_cast<int32_t>(dividend - change * divisor);
            pause_ -= change;
            if (pause_ <= fastest_) {
                pause_ = fastest_;
                rest_ = 0;
            }
        } else if (left < ramp_ + 1) {
            if (rest_ > 0) rest_ = 0;
            const uint32_t divisor = 4 * ramp_ - 1;
            const uint32_t dividend = 2 * pause_ + static_cast<uint32_t>(-rest_);
            const uint32_t change = dividend / divisor;
            rest_ = -static_cast<int32_t>(dividend - change * divisor);
            pause_ += change;
            if (pause_ > slowest_) pause_ = slowest_;
            --ramp_;
        }
        return pause_ >> kShift;
    }

private:
    static constexpr uint32_t kShift = 8;              // pauses are kept in 1/256 tick

    uint32_t fastest_ = (kTicksPerSecond << kShift) / 2000;
    uint32_t slowest_ = 112667u << kShift;
    volatile uint32_t done_ = 0;
    volatile uint32_t total_ = 0;
    volatile uint32_t sinceKick_ = 0;
    volatile bool running_ = false;
    volatile bool stopping_ = false;
    volatile bool stalled_ = false;
    uint32_t ramp_ = 0;                                // interrupt only, after start()
    uint32_t pause_ = 0;
    int32_t rest_ = 0;                                 // remainder, positive speeding up, negative slowing down
};

}  // namespace blinds
