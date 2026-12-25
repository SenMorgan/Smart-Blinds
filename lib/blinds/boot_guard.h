#pragma once

// Safe mode (rule 9.7) on the kit's SafeModeCounter: after three crashes in a row, each within a
// minute of the boot, only WiFi and OTA start. The count lives in RTC memory, so mains flicker
// cannot trigger it.

#include <stdint.h>

#include <hakit/persist.h>
#include <hakit/safe_mode.h>

namespace blinds {

// True: start in safe mode. A record that is not the counter's own (1.x, garbage) is erased first:
// the counter would fail to store over it, without a message, and never trigger.
inline bool beginBootGuard(hakit::SafeModeCounter& counter, hakit::Storage& rtc, const char* restartReason, uint32_t now) {
    uint32_t record;
    if (hakit::loadBlob(rtc, hakit::SafeModeCounter::kMagic, hakit::SafeModeCounter::kVersion, record) !=
        hakit::LoadResult::Ok) {
        (void)hakit::eraseStorage(rtc);
    }
    return counter.begin(restartReason, now);
}

}  // namespace blinds
