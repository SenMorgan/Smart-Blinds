#pragma once

// The hardware of the motor and the wall buttons: timer1 makes the steps, GPIO interrupts remember
// button presses, RTC memory counts the steps of the running leg.

#include "buttons.h"
#include "motion.h"
#include "step_planner.h"

class StepperHal : public blinds::DriverPort {
public:
    // The first call in setup(): the driver is off, whatever happens later.
    static void driverOff();

    void begin(blinds::StepPlanner& planner);

    void enable(bool on) override;
    void setDirection(bool opening) override;
    void arm(uint32_t firstPauseTicks) override;

    static blinds::ButtonInput upButton();             // takes a remembered press
    static blinds::ButtonInput downButton();
    static bool buttonWaiting();                       // a press that loop() has not seen yet
};
