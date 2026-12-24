#pragma once

// The EEPROM image of firmware 1.x, for tests.

#include <stdint.h>
#include <string.h>

#include <array>

#include "settings.h"

typedef std::array<uint8_t, blinds::kLegacyImageSize> LegacyImage;

inline LegacyImage makeLegacyImage(uint32_t savedPos, uint32_t bootCounter, int32_t travel, float speed, float acceleration,
                                   int32_t correctStep, uint32_t unknown) {
    LegacyImage image;
    image.fill(0);
    memcpy(&image[0], &savedPos, 4);
    memcpy(&image[204], &bootCounter, 4);
    memcpy(&image[212], &travel, 4);
    memcpy(&image[216], &speed, 4);
    memcpy(&image[220], &acceleration, 4);
    memcpy(&image[224], &correctStep, 4);
    memcpy(&image[228], &unknown, 4);
    return image;
}
