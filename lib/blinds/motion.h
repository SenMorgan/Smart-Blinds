#pragma once

// What the blind does: targets, corrections, the wall buttons and the trust in the position.
// There is no end stop and no sensor: the position is a step count from a reference point that the
// owner confirms by eye ("Set closed position").
//
// - A move starts only inside open(), close(), goToPercent(), jog() or a button press, or as the
//   continuation of one of them (a reversal, a correction that waited for the end of a move).
//   begin() starts nothing.
// - An unknown position stays unknown whatever moves; only setClosed() makes it known. While it is
//   unknown OPEN, CLOSE and positions are refused, and the wall buttons move one correction step.
// - Before the driver is switched on, the flash says "in motion". If that write fails, nothing moves.
//
// - A wall switch with two positions: for kTurnMs after a button started the blind, the other button
//   does not only stop it but turns it round, see turn().
//
// Everything runs in loop(); the steps themselves are made by the timer interrupt.

#include <stdint.h>

#include "settings.h"
#include "step_planner.h"
#include "units.h"

namespace blinds {

enum class Phase : uint8_t { Idle, Moving, Holding };      // Holding: stopped, the driver still holds the motor
enum class Trust : uint8_t { Unknown, Known };
enum class StopReason : uint8_t { None, Target, Command, Button, LoopStall, Restart };
enum class CoverState : uint8_t { Opening, Closing, Stopped, Unknown };

struct DriverPort {                                        // src/stepper_hal, SimDriver in tests
    virtual ~DriverPort() = default;
    virtual void enable(bool on) = 0;
    virtual void setDirection(bool opening) = 0;
    virtual void arm(uint32_t firstPauseTicks) = 0;        // starts the timer
};

struct PositionPort {                                      // PositionStore
    virtual ~PositionPort() = default;
    virtual bool markMoving(int32_t position, bool known) = 0;                         // flash; false: do not move
    virtual void legStarted(int32_t position, bool known, int8_t direction) = 0;       // RTC memory
    virtual void legEnded(int32_t position, bool known) = 0;                           // RTC memory
    virtual bool saveResting(int32_t position, bool known) = 0;                        // flash
};

constexpr uint32_t kHoldMs = 2000;                         // the motor is held after a stop against drifting
constexpr uint32_t kTurnMs = 1000;                         // as in 1.x (CHANGE_DIRRECTION_DELAY)
constexpr int32_t kMaxPendingJog = 100000;

class Motion {
public:
    Motion(StepPlanner& planner, DriverPort& driver, PositionPort& store)
        : planner_(planner), driver_(driver), store_(store) {}

    void begin(const Settings& settings, int32_t position, Trust trust, StopReason reason) {
        settings_ = settings;
        position_ = position;
        trust_ = trust;
        stopReason_ = reason;
        phase_ = Phase::Idle;
        driver_.enable(false);
        planner_.configure(settings_.maxSpeed, settings_.acceleration);
        changed_ = true;
    }

    // False: refused, nothing will move because of this call.
    bool open() { return command(settings_.maxPosition); }
    bool close() { return command(0); }
    bool goToPercent(int percent) { return command(stepsOf(percent, settings_.maxPosition)); }

    // Decelerates and forgets everything that was still to be done.
    void stop(StopReason why) {
        if (why != StopReason::Button || now_ - pressedAt_ > kTurnMs) pressed_ = 0;
        hasTarget_ = false;
        pendingJog_ = 0;
        if (phase_ != Phase::Moving) return;
        endReason_ = why;
        planner_.requestStop();
    }

    // The wall switch stops the blind; now decides whether it may still turn it round, see turn().
    void stopByButton(uint32_t now) {
        now_ = now;
        stop(StopReason::Button);
    }

    // Moves the blind by one correction step, direction +1 up, -1 down, without changing the
    // reported position. During a move it waits for the end; stop() cancels it.
    bool jog(int direction) {
        pressed_ = 0;
        if (!enabled_ || planner_.stallStopping()) return false;
        const int32_t wanted = pendingJog_ + (direction > 0 ? settings_.correctStep : -settings_.correctStep);
        if (wanted > kMaxPendingJog || wanted < -kMaxPendingJog) return false;
        pendingJog_ = wanted;
        if (phase_ == Phase::Moving) return true;
        endReason_ = StopReason::Target;
        return next();
    }

    // The owner sees that the blind is fully closed.
    bool setClosed() {
        if (!enabled_ || phase_ == Phase::Moving) return false;
        pressed_ = 0;
        position_ = 0;
        trust_ = Trust::Known;
        changed_ = true;
        if (phase_ == Phase::Holding) {
            store_.legEnded(position_, true);              // the flash follows at the end of the hold
            return true;
        }
        if (save()) return true;
        trust_ = Trust::Unknown;                           // would not survive a power cut
        return false;
    }

    // A wall button, direction +1 up, -1 down. While the blind moves either button only stops it, also
    // when it slows down already: that is what a person expects when the blind runs into something.
    void press(int direction, uint32_t now) {
        now_ = now;
        if (!enabled_) return;
        if (phase_ == Phase::Moving) stop(StopReason::Button);
        else if (trust_ == Trust::Unknown) jog(direction);
        else go(direction);
    }

    // The button that has just stopped the blind is still held, direction as in press(). Turns the blind
    // round if the other button had started it at most kTurnMs before the stop and nothing else came in
    // between. The same button never does: hammering it must stop the blind. Nor after the dead-man rule ended the move.
    void turn(int direction, uint32_t now) {
        now_ = now;
        if (pressed_ == 0 || (direction > 0) == (pressed_ > 0) || phase_ == Phase::Idle || planner_.stalled()) return;
        go(direction);
    }

    bool applySettings(const Settings& settings) {
        if (phase_ != Phase::Idle || !valid(settings)) return false;
        const bool shorter = settings.maxPosition != settings_.maxPosition;
        if (shorter && trust_ == Trust::Known && position_ > settings.maxPosition) return false;
        settings_ = settings;
        planner_.configure(settings_.maxSpeed, settings_.acceleration);
        return true;
    }

    void tick(uint32_t now) {
        now_ = now;
        if (phase_ == Phase::Moving && !planner_.running()) {
            finishLeg();
            next();
        }
        if (phase_ == Phase::Holding && now - holdSince_ >= kHoldMs) {
            driver_.enable(false);
            phase_ = Phase::Idle;
            changed_ = true;
            save();
        }
    }

    // Before an update: nothing may start until enable(). Only in phase Idle.
    void disable() {
        enabled_ = false;
        hasTarget_ = false;
        pendingJog_ = 0;
        driver_.enable(false);
    }
    void enable() { enabled_ = true; }

    Phase phase() const { return phase_; }
    Trust trust() const { return trust_; }
    StopReason stopReason() const { return stopReason_; }
    const Settings& settings() const { return settings_; }
    bool storageFailed() const { return storageFailed_; }  // the last write to the flash failed

    int32_t position() const {
        if (phase_ != Phase::Moving || jogging_) return position_;
        return position_ + direction_ * static_cast<int32_t>(planner_.stepsDone());
    }
    int percent() const { return trust_ == Trust::Known ? percentOf(position(), settings_.maxPosition) : -1; }

    CoverState coverState() const {
        if (phase_ == Phase::Moving) {
            const bool opening = hasTarget_ && !jogging_ && target_ != position() ? target_ > position() : direction_ > 0;
            return opening ? CoverState::Opening : CoverState::Closing;
        }
        return trust_ == Trust::Known ? CoverState::Stopped : CoverState::Unknown;
    }

    // True once after the phase, the trust, the stop reason or the storage result changed.
    bool takeChanged() {
        const bool changed = changed_;
        changed_ = false;
        return changed;
    }

private:
    bool command(int32_t target) {
        pressed_ = 0;
        return goTo(target);
    }

    // A button starts a move or turns it round
    void go(int direction) {
        const bool started = goTo(direction > 0 ? settings_.maxPosition : 0);
        pressed_ = !started ? 0 : direction > 0 ? 1 : -1;
        pressedAt_ = now_;
    }

    bool goTo(int32_t target) {
        if (!enabled_ || trust_ != Trust::Known || planner_.stallStopping()) return false;
        hasTarget_ = true;
        target_ = target;
        endReason_ = StopReason::Target;
        if (phase_ != Phase::Moving) return next();
        if (jogging_) return true;                         // the correction ends first, it is short
        const int32_t ahead = (target_ - position_) * direction_;
        // Ahead: the running move gets a new length. Behind: stop, next() turns round. A move that
        // has just ended is picked up by tick()
        if (ahead > 0) planner_.setTotal(static_cast<uint32_t>(ahead));
        else planner_.requestStop();
        return true;
    }

    void finishLeg() {
        if (!jogging_) position_ += direction_ * static_cast<int32_t>(planner_.stepsDone());
        jogging_ = false;
        if (planner_.stalled()) {                          // never resumed: nobody could have stopped it
            hasTarget_ = false;
            pendingJog_ = 0;
            endReason_ = StopReason::LoopStall;
        }
        store_.legEnded(position_, trust_ == Trust::Known);
    }

    // The motor stands. Starts what is still to be done, or ends the move.
    bool next() {
        if (hasTarget_ && target_ != position_) {
            const bool up = target_ > position_;
            return startLeg(up ? 1 : -1, static_cast<uint32_t>(up ? target_ - position_ : position_ - target_), false);
        }
        hasTarget_ = false;
        if (pendingJog_ != 0) {
            const int32_t steps = pendingJog_;
            pendingJog_ = 0;
            return startLeg(steps > 0 ? 1 : -1, static_cast<uint32_t>(steps > 0 ? steps : -steps), true);
        }
        if (phase_ == Phase::Moving) {
            phase_ = Phase::Holding;
            holdSince_ = now_;
            stopReason_ = endReason_;
            changed_ = true;
        }
        return true;
    }

    bool startLeg(int8_t direction, uint32_t steps, bool jog) {
        const bool known = trust_ == Trust::Known;
        if (phase_ == Phase::Idle) {
            noteStorage(store_.markMoving(position_, known));
            if (storageFailed_) {
                hasTarget_ = false;
                pendingJog_ = 0;
                return false;
            }
            driver_.enable(true);
        }
        direction_ = direction;
        jogging_ = jog;
        phase_ = Phase::Moving;
        changed_ = true;
        // A correction shifts the reference point: its steps never change the position
        store_.legStarted(position_, known, jog || !known ? 0 : direction);
        driver_.setDirection(direction > 0);
        driver_.arm(planner_.start(steps));
        return true;
    }

    bool save() {
        noteStorage(store_.saveResting(position_, trust_ == Trust::Known));
        return !storageFailed_;
    }

    void noteStorage(bool ok) {
        if (storageFailed_ == ok) changed_ = true;
        storageFailed_ = !ok;
    }

    StepPlanner& planner_;
    DriverPort& driver_;
    PositionPort& store_;
    Settings settings_ = kDefaultSettings;
    int32_t position_ = 0;                                 // where the current leg started, or the blind stands
    int32_t target_ = 0;
    int32_t pendingJog_ = 0;
    uint32_t now_ = 0;
    uint32_t holdSince_ = 0;
    uint32_t pressedAt_ = 0;
    int8_t pressed_ = 0;                                   // the button that started the move, 0: none, or too late
    int8_t direction_ = 1;
    Phase phase_ = Phase::Idle;
    Trust trust_ = Trust::Unknown;
    StopReason stopReason_ = StopReason::None;
    StopReason endReason_ = StopReason::None;
    bool hasTarget_ = false;
    bool jogging_ = false;
    bool enabled_ = true;
    bool storageFailed_ = false;
    bool changed_ = false;
};

}  // namespace blinds
