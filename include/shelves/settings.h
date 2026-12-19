#pragma once

#include <stdint.h>

// What the app can change (api.cpp). A preset picks an effect and its look; each
// preset keeps its own look, so changing one leaves the others alone, and
// "restore" puts the current one back to how it came (presets.cpp). Safe to
// read and set from any task; saved to flash a few seconds after the last
// change.

namespace settings
{
    // The strip and the room: the same for every preset.
    enum Global : uint8_t
    {
        ON, // 0 or 1
        BRIGHTNESS,
        GATE, // the microphone: from here to the end
        BEAT,
        TILT,
        DIM,
        GLOBAL_COUNT
    };
    constexpr uint8_t MIC_FIRST = GATE;

    // The look: each preset has its own. Effects say which ones they use.
    enum Look : uint8_t
    {
        HUE,
        SPEED,
        FADE,
        MIRROR,
        RANGE,
        AMOUNT, // means something different per effect: see its label
        SPREAD, // how far the colour changes, per flash or across the strip
        LOOK_COUNT
    };

    struct Def
    {
        const char *id; // in JSON and flash: at most 15 characters
        const char *label;
        int16_t min, max, def; // def: globals only, the presets set the looks
    };
    extern const Def GLOBALS[GLOBAL_COUNT];
    extern const Def LOOKS[LOOK_COUNT];

    void begin();
    int get(Global g);
    int get(Look l); // of the current preset
    int preset();

    // Clamped to the setting's range.
    void set(Global g, int value);
    void set(Look l, int value); // of the current preset
    void setPreset(int p);
    void restore(); // puts the current preset back to how it came

    void loop(uint32_t now);
}
