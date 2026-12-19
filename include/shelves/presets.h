#pragma once

#include "settings.h"

// The presets in the app: an effect with a look. Add one in presets.cpp
// and raise COUNT.

namespace presets
{
    constexpr uint8_t COUNT = 34;

    struct Preset
    {
        const char *name;
        uint8_t effect; // effects::Id
        int16_t look[settings::LOOK_COUNT];
        bool extra = false; // the app lists it under Extras, out of the way
    };
    extern const Preset LIST[COUNT];

    constexpr uint8_t FIRST = 16; // shown on the very first start: Beat cut
}
