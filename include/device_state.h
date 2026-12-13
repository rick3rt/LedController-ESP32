#pragma once

#include <FastLED.h>
#include <ArduinoJson.h>
#include "effects.h"

struct DeviceState
{
    bool on = true;
    uint8_t brightness = 40; // low on purpose: the full strip at high brightness browns out the ESP on a small supply
    CRGB color = CRGB(255, 170, 80);
    uint8_t effect = 0;     // index into EFFECTS
    bool streaming = false; // showing frames pushed by the app instead of `effect`
    uint8_t params[MAX_EFFECTS][MAX_PARAMS];
};

// Shared between the web server task and the render loop, so every access
// goes through these functions, which take a lock.
namespace state
{
    // Load from flash. safeBrightness drops the stored brightness back to the default,
    // for when the last run ended in a brownout.
    void begin(bool safeBrightness = false);
    DeviceState snapshot();

    // Apply a partial state from JSON (see PROTOCOL.md). Returns true if anything changed.
    bool apply(JsonVariantConst patch);
    void toJson(JsonObject out);

    // Params the effect changed itself while rendering (the story moving to its
    // next scene). Values someone changed in the meantime win. Not worth a
    // flash write on its own. Returns true if anything changed.
    bool effectUpdate(uint8_t effect, const uint8_t *before, const uint8_t *after);

    // Returns true if the mode actually changed.
    bool setStreaming(bool streaming);

    void loop(uint32_t now); // writes changes to flash, debounced
}
