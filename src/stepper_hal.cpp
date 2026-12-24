#include "stepper_hal.h"

#include <Arduino.h>

#include <hakit/esp/platform.h>

#include "def.h"
#include "position_store.h"

static blinds::StepPlanner* activePlanner = nullptr;
static blinds::EdgeLatch upLatch, downLatch;

// timer1 at 80 MHz / 16 = 5 ticks per microsecond, the unit of StepPlanner. Everything here is in
// IRAM and calls nothing in flash, so the steps go on whatever loop() is waiting for.
static void IRAM_ATTR onStepTimer() {
    // Not reloaded, the counter wraps and fires again 1.7 s after the last step
    if (!activePlanner->running()) return;
    const uint32_t start = esp_get_cycle_count();
    GPOS = 1 << PIN_STEP;
    const uint32_t pause = activePlanner->onTimer();
    // The position after a reset: PositionStore adds this to the start of the leg
    const uint32_t done = activePlanner->stepsDone();
    RTC_USER_MEM[blinds::kRtcStepsBlock] = done;
    RTC_USER_MEM[blinds::kRtcStepsBlock + 1] = ~done;
    while (esp_get_cycle_count() - start < F_CPU / 1000000 * 3) {}      // STEP is HIGH for at least 3 us
    GPOC = 1 << PIN_STEP;
    if (pause != 0) timer1_write(pause);
}

static void IRAM_ATTR onUpEdge() { upLatch.edge(GPIP(PIN_BUTTON_UP), millis()); }
static void IRAM_ATTR onDownEdge() { downLatch.edge(GPIP(PIN_BUTTON_DOWN), millis()); }

void StepperHal::driverOff() {
    digitalWrite(PIN_ENABLE, HIGH);                    // the level first: no short "on" when the pin becomes an output
    pinMode(PIN_ENABLE, OUTPUT);
}

void StepperHal::begin(blinds::StepPlanner& planner) {
    activePlanner = &planner;
    digitalWrite(PIN_STEP, LOW);
    pinMode(PIN_STEP, OUTPUT);
    digitalWrite(PIN_DIR, LOW);
    pinMode(PIN_DIR, OUTPUT);
    pinMode(PIN_BUTTON_UP, INPUT);
    pinMode(PIN_BUTTON_DOWN, INPUT);
    attachInterrupt(digitalPinToInterrupt(PIN_BUTTON_UP), onUpEdge, CHANGE);
    attachInterrupt(digitalPinToInterrupt(PIN_BUTTON_DOWN), onDownEdge, CHANGE);
    timer1_attachInterrupt(onStepTimer);
    timer1_enable(TIM_DIV16, TIM_EDGE, TIM_SINGLE);
}

void StepperHal::enable(bool on) { digitalWrite(PIN_ENABLE, on ? LOW : HIGH); }
void StepperHal::setDirection(bool opening) { digitalWrite(PIN_DIR, opening ? HIGH : LOW); }
void StepperHal::arm(uint32_t firstPauseTicks) { timer1_write(firstPauseTicks); }

static blinds::ButtonInput take(blinds::EdgeLatch& latch, uint8_t pin) {
    blinds::IrqGuard guard;
    const blinds::ButtonInput input = {digitalRead(pin) == HIGH, latch.high, latch.riseAt, latch.pressed, latch.pressedAt};
    latch.pressed = false;
    return input;
}
blinds::ButtonInput StepperHal::upButton() { return take(upLatch, PIN_BUTTON_UP); }
blinds::ButtonInput StepperHal::downButton() { return take(downLatch, PIN_BUTTON_DOWN); }
bool StepperHal::buttonWaiting() {
    const uint32_t now = millis();
    return upLatch.waiting(now) || downLatch.waiting(now);
}
