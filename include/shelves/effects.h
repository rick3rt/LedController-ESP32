#pragma once

#include <FastLED.h>

#include "analyzer.h"
#include "settings.h"

// What the strips show. Each effect draws one strip; main copies it to every
// strip. The current preset says which effect, and how it looks (settings.h).

namespace effects
{
    enum Id : uint8_t
    {
        RAINBOW,
        LEVEL,
        SPECTRUM,
        BEAT_FLASH,
        RIPPLES,
        FLOW,
        GLOW,
        STROBE,
        BEAT_CUT,
        SEGMENTS,
        BAND_HITS,
        COMETS,
        CONFETTI,
        COUNT
    };

    const char *id(uint8_t effect); // for the app: short, never changes
    const char *name(uint8_t effect);
    const char *category(uint8_t effect);
    // Whether an effect uses a look setting, and what it calls it.
    bool uses(uint8_t effect, settings::Look l);
    const char *label(uint8_t effect, settings::Look l);

    // leds keeps the last frame: effects may draw over it.
    void render(CRGB *leds, uint16_t n, const audio::Features &a, uint32_t now);
}
