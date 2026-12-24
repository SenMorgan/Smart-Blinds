#pragma once

// Command topics and the strings of the retained states. A payload is accepted exactly as
// documented or refused as a whole (rule 4.8): nothing is trimmed or limited.

#include <stdint.h>
#include <string.h>

#include "def.h"

#include <hakit/discovery_macros.h>
#include <hakit/parse.h>

#include "motion.h"
#include "settings.h"

namespace blinds {

enum class CommandKind : uint8_t {
    Invalid, Open, Close, Stop, Position, CorrectUp, CorrectDown, SetClosed, CorrectStep, MaxPosition, MaxSpeed, Acceleration
};
// Which retained state answers the command, also a refused one.
enum class Control : uint8_t { None, Cover, CorrectStep, MaxPosition, MaxSpeed, Acceleration };

struct Command {
    CommandKind kind;
    Control control;
    long value;
};

inline Command parseCommand(const char* topic, const uint8_t* payload, size_t length) {
    struct Number { const char* topic; Range range; CommandKind kind; Control control; };
    static const Number kNumbers[] = {
        {HA_TOPIC_COVER_POSITION_SET, {0, 100}, CommandKind::Position, Control::Cover},
        {HA_TOPIC_SET(correct_step), kCorrectStepRange, CommandKind::CorrectStep, Control::CorrectStep},
        {HA_TOPIC_SET(max_position), kMaxPositionRange, CommandKind::MaxPosition, Control::MaxPosition},
        {HA_TOPIC_SET(max_speed), kMaxSpeedRange, CommandKind::MaxSpeed, Control::MaxSpeed},
        {HA_TOPIC_SET(acceleration), kAccelerationRange, CommandKind::Acceleration, Control::Acceleration},
    };
    struct Word { const char* topic; const char* payload; CommandKind kind; Control control; };
    static const Word kWords[] = {
        {HA_TOPIC_COVER_SET, "OPEN", CommandKind::Open, Control::Cover},
        {HA_TOPIC_COVER_SET, "CLOSE", CommandKind::Close, Control::Cover},
        {HA_TOPIC_COVER_SET, "STOP", CommandKind::Stop, Control::Cover},
        {HA_TOPIC_SET(correct_up), "PRESS", CommandKind::CorrectUp, Control::None},
        {HA_TOPIC_SET(correct_down), "PRESS", CommandKind::CorrectDown, Control::None},
        {HA_TOPIC_SET(set_closed), "PRESS", CommandKind::SetClosed, Control::Cover},
    };
    Command command = {CommandKind::Invalid, Control::None, 0};
    if (topic == nullptr) return command;
    for (const Number& n : kNumbers) {
        if (strcmp(topic, n.topic) != 0) continue;
        command.control = n.control;
        if (hakit::parseIntInRange(payload, length, n.range.lo, n.range.hi, command.value)) command.kind = n.kind;
        return command;
    }
    for (const Word& w : kWords) {
        if (strcmp(topic, w.topic) != 0) continue;
        command.control = w.control;
        if (hakit::payloadEquals(payload, length, w.payload)) {
            command.kind = w.kind;
            return command;
        }
    }
    return command;
}

inline const char* coverStateText(CoverState state) {
    switch (state) {
        case CoverState::Opening: return "opening";
        case CoverState::Closing: return "closing";
        case CoverState::Stopped: return "stopped";
        case CoverState::Unknown: break;
    }
    return "None";                                     // Home Assistant shows "unknown"
}

inline const char* stopReasonText(StopReason reason) {
    switch (reason) {
        case StopReason::None: break;
        case StopReason::Target: return "target";
        case StopReason::Command: return "command";
        case StopReason::Button: return "button";
        case StopReason::LoopStall: return "loop_stall";
        case StopReason::Restart: return "restart";
    }
    return "none";
}

}  // namespace blinds
