#pragma once

#include <FastLED.h>
#include <ArduinoJson.h>
#include "effects.h"

struct DeviceState
{
    bool on = true;
    uint8_t brightness = 180;
    CRGB color = CRGB(255, 170, 80);
    uint8_t effect = 0;     // index into EFFECTS
    bool streaming = false; // showing frames pushed by the app instead of `effect`
    uint8_t params[MAX_EFFECTS][MAX_PARAMS];
};

// Shared between the web server task and the render loop, so every access
// goes through these functions, which take a lock.
namespace state
{
    void begin(); // load from flash
    DeviceState snapshot();

    // Apply a partial state from JSON (see PROTOCOL.md). Returns true if anything changed.
    bool apply(JsonVariantConst patch);
    void toJson(JsonObject out);

    // Returns true if the mode actually changed.
    bool setStreaming(bool streaming);

    void loop(uint32_t now); // writes changes to flash, debounced
}
