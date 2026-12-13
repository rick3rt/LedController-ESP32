#pragma once

#include <ArduinoJson.h>

// The JSON the app and the device exchange ("LED Shelves" in PROTOCOL.md),
// without the network: api.cpp sends it. Plain C++ besides the settings, so
// it builds on a PC too.
namespace protocol
{
    // What the device has: effects, presets, microphone settings. Fixed.
    void info(JsonDocument &doc);
    // What it does now.
    void state(JsonDocument &doc);
    // A partial state, applied in this order: on, brightness, preset,
    // restore, look (for the preset current by then), mic. Values are
    // clamped; unknown keys are left alone. False if nothing was known.
    bool apply(JsonVariantConst in);
}
