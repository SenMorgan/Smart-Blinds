#pragma once

// Percent <-> motor steps. 0 % = closed = step 0, 100 % = open = maxPosition.

#include <stdint.h>

namespace blinds {

// Rounded and limited to 0..100: corrections may leave the position outside the travel.
inline int percentOf(int32_t position, int32_t maxPosition) {
    if (position <= 0 || maxPosition <= 0) return 0;
    if (position >= maxPosition) return 100;
    return static_cast<int>((static_cast<int64_t>(position) * 100 + maxPosition / 2) / maxPosition);
}

inline int32_t stepsOf(int percent, int32_t maxPosition) {
    return static_cast<int32_t>(static_cast<int64_t>(maxPosition) * percent / 100);
}

}  // namespace blinds
