#pragma once

// The stepper hardware on the host: advance() makes the timer interrupts of that time, whether or
// not the program's loop runs. steps is what a real motor would have done.

#include <stdint.h>
#include <string.h>

#include <functional>

#include "motion.h"
#include "step_planner.h"

struct SimDriver : blinds::DriverPort {
    explicit SimDriver(blinds::StepPlanner& p) : planner(p) {}

    blinds::StepPlanner& planner;
    bool enabled = false;
    bool opening = false;
    int32_t steps = 0;
    int arms = 0;
    int faults = 0;                                 // things the real driver must never see
    std::function<void(uint32_t)> onStep;           // stepsDone, like the write to RTC memory

    void enable(bool on) override {
        if (!on && armed_) ++faults;
        enabled = on;
    }
    void setDirection(bool up) override {
        if (armed_) ++faults;
        opening = up;
    }
    void arm(uint32_t first) override {
        if (!enabled || armed_ || first == 0) ++faults;
        ++arms;
        armed_ = true;
        pause_ = first;
        elapsed_ = 0;
    }

    void advance(uint32_t ms) {
        elapsed_ += static_cast<uint64_t>(ms) * 5000;
        while (armed_ && elapsed_ >= pause_) {
            elapsed_ -= pause_;
            steps += opening ? 1 : -1;
            pause_ = planner.onTimer();
            if (onStep) onStep(planner.stepsDone());
            if (pause_ == 0) armed_ = false;
        }
    }
    void cut() { armed_ = false; enabled = false; }  // a reset or a power cut
    bool pulsing() const { return armed_; }

private:
    bool armed_ = false;
    uint32_t pause_ = 0;
    uint64_t elapsed_ = 0;
};
