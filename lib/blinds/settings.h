#pragma once

// The settings and the position record as they are stored, and the one-time conversion of the
// EEPROM image that firmware 1.x left behind.

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace blinds {

struct Settings {
    int32_t maxPosition;                 // travel in motor steps
    uint16_t maxSpeed;                   // steps/s
    uint16_t acceleration;               // steps/s^2
    uint16_t correctStep;                // steps of one correction
    uint16_t reserved;
};
constexpr Settings kDefaultSettings{104000, 2000, 1800, 1000, 0};

struct Range {
    long lo, hi;
    constexpr bool has(long value) const { return value >= lo && value <= hi; }
};
constexpr Range kMaxPositionRange{1000, 10000000};
constexpr Range kMaxSpeedRange{100, 5000};
constexpr Range kAccelerationRange{100, 20000};
constexpr Range kCorrectStepRange{100, 10000};

inline bool valid(const Settings& s) {
    return kMaxPositionRange.has(s.maxPosition) && kMaxSpeedRange.has(s.maxSpeed) &&
           kAccelerationRange.has(s.acceleration) && kCorrectStepRange.has(s.correctStep);
}

struct PositionRecord {
    int32_t position;                    // where the current leg started, or where the blind stands
    uint8_t known;
    uint8_t inMotion;                    // from the write-ahead before a move until the save after it
    int8_t direction;                    // RTC only: +1/-1 while steps change the position, else 0
    uint8_t reserved;
    uint32_t legacyCrc;                  // of the 1.x image: a change means that 1.x ran in between
};

constexpr size_t kLegacyImageSize = 512;
constexpr uint32_t kLegacyUnknownMarker = 0x504F533F;       // "POS?"
constexpr int32_t kLegacyPositionLimit = 10000000;

// Decision, false is the safe side: the first boot of 2.x asks for the reference procedure.
// 1.x called a position known after any completed move, even after a power cut in the one before.
// true: its word is taken once.
constexpr bool kTrustLegacyPosition = false;

namespace detail {
inline uint32_t legacyU32(const uint8_t* image, size_t offset) {
    return static_cast<uint32_t>(image[offset]) | static_cast<uint32_t>(image[offset + 1]) << 8 |
           static_cast<uint32_t>(image[offset + 2]) << 16 | static_cast<uint32_t>(image[offset + 3]) << 24;
}
inline uint16_t legacyFloat(const uint8_t* image, size_t offset, Range range, uint16_t fallback) {
    const uint32_t bits = legacyU32(image, offset);
    float value;
    memcpy(&value, &bits, sizeof value);
    if (!(value >= static_cast<float>(range.lo) && value <= static_cast<float>(range.hi))) return fallback;   // NaN too
    return static_cast<uint16_t>(lroundf(value));
}
}  // namespace detail

// Layout of the 1.x struct, read by offset because "long" has another size on a host.
// False: the image is erased or was never written by 1.x; the outputs are untouched.
inline bool convertLegacy(const uint8_t image[kLegacyImageSize], Settings& settings, PositionRecord& position,
                          bool trustPosition = kTrustLegacyPosition) {
    const uint32_t bootCounter = detail::legacyU32(image, 204);
    if (bootCounter == 0 || bootCounter == 0xFFFFFFFF) return false;

    Settings s = kDefaultSettings;
    const int32_t travel = static_cast<int32_t>(detail::legacyU32(image, 212));
    const int32_t step = static_cast<int32_t>(detail::legacyU32(image, 224));
    const bool travelValid = kMaxPositionRange.has(travel);
    if (travelValid) s.maxPosition = travel;
    s.maxSpeed = detail::legacyFloat(image, 216, kMaxSpeedRange, s.maxSpeed);
    s.acceleration = detail::legacyFloat(image, 220, kAccelerationRange, s.acceleration);
    if (kCorrectStepRange.has(step)) s.correctStep = static_cast<uint16_t>(step);

    PositionRecord p;
    memset(&p, 0, sizeof p);
    const int32_t saved = static_cast<int32_t>(detail::legacyU32(image, 0));
    // Without the real travel length a position means nothing
    if (saved >= -kLegacyPositionLimit && saved <= kLegacyPositionLimit && travelValid) {
        p.position = saved;
        p.known = trustPosition && detail::legacyU32(image, 228) != kLegacyUnknownMarker;
    }
    settings = s;
    position = p;
    return true;
}

}  // namespace blinds
