#include "settings.h"
#include "config.h"
#include "presets.h"

#include <Arduino.h>
#include <Preferences.h>
#include <atomic>

namespace settings
{
    // The labels show in the app, in this order.
    const Def GLOBALS[GLOBAL_COUNT] = {
        {"on", "On", 0, 1, 1},
        {"brightness", "Brightness", 0, 255, DEFAULT_BRIGHTNESS},
        {"gate", "Noise gate (dB)", -90, 0, -19}, // silence is -25 to -19.5 here, music -16 and up
        {"beat", "Beat threshold (dB)", 1, 20, 11},
        {"tilt", "Treble boost (dB/octave)", 0, 9, 3},
        {"dim", "Dim in quiet parts (%)", 0, 100, 60},
    };

    // Effects may call Amount and Colour change something else.
    const Def LOOKS[LOOK_COUNT] = {
        {"hue", "Colour", 0, 255, 0},
        {"speed", "Speed", 0, 255, 0},
        {"fade", "Fade", 0, 255, 0},
        {"mirror", "From the centre", 0, 1, 0},
        {"range", "Range (dB)", 6, 60, 0},
        {"amount", "Amount", 0, 255, 0},
        {"spread", "Colour change", 0, 255, 0},
    };
}

namespace
{
    using namespace settings;
    using presets::LIST;

    constexpr uint32_t SAVE_DELAY_MS = 3000; // sliders send many changes: write once they stop

    std::atomic<int> globals[GLOBAL_COUNT];
    std::atomic<int> looks[presets::COUNT][LOOK_COUNT];
    std::atomic<int> current{presets::FIRST};
    std::atomic<bool> dirty{false};
    std::atomic<uint32_t> changedAt{0};

    // What flash holds, to write only what changed.
    int savedGlobals[GLOBAL_COUNT];
    int16_t savedLooks[presets::COUNT][LOOK_COUNT];
    int savedCurrent;
    Preferences prefs;

    // Presets are stored by name, so adding or moving one keeps the others.
    uint32_t nameHash(const char *s)
    {
        uint32_t h = 2166136261u; // FNV-1a
        while (*s)
            h = (h ^ (uint8_t)*s++) * 16777619u;
        return h;
    }
    String lookKey(int p)
    {
        char key[12];
        snprintf(key, sizeof(key), "p%08lx", (unsigned long)nameHash(LIST[p].name));
        return key;
    }

    void markDirty()
    {
        changedAt = millis();
        dirty = true;
    }
}

namespace settings
{
    void begin()
    {
        prefs.begin("shelves", false);
        for (int i = 0; i < GLOBAL_COUNT; i++)
        {
            int v = prefs.getInt(GLOBALS[i].id, GLOBALS[i].def);
            if (v < GLOBALS[i].min || v > GLOBALS[i].max) // the range changed since it was saved
                v = GLOBALS[i].def;
            globals[i] = savedGlobals[i] = v;
        }

        uint32_t stored = prefs.getUInt("preset", nameHash(LIST[presets::FIRST].name));
        for (int p = 0; p < presets::COUNT; p++)
        {
            if (nameHash(LIST[p].name) == stored)
                current = p;

            int16_t v[LOOK_COUNT];
            bool ok = prefs.getBytesLength(lookKey(p).c_str()) == sizeof(v) &&
                      prefs.getBytes(lookKey(p).c_str(), v, sizeof(v)) == sizeof(v);
            for (int k = 0; k < LOOK_COUNT; k++)
            {
                if (!ok || v[k] < LOOKS[k].min || v[k] > LOOKS[k].max)
                    v[k] = LIST[p].look[k];
                looks[p][k] = savedLooks[p][k] = v[k];
            }
        }
        savedCurrent = current;
    }

    int get(Global g) { return globals[g]; }
    int get(Look l) { return looks[current][l]; }
    int preset() { return current; }

    void set(Global g, int value)
    {
        globals[g] = constrain(value, GLOBALS[g].min, GLOBALS[g].max);
        markDirty();
    }

    void set(Look l, int value)
    {
        looks[current][l] = constrain(value, LOOKS[l].min, LOOKS[l].max);
        markDirty();
    }

    void setPreset(int p)
    {
        current = constrain(p, 0, presets::COUNT - 1);
        markDirty();
    }

    void restore()
    {
        int p = current;
        for (int k = 0; k < LOOK_COUNT; k++)
            looks[p][k] = LIST[p].look[k];
        markDirty();
    }

    void loop(uint32_t now)
    {
        if (!dirty || now - changedAt < SAVE_DELAY_MS)
            return;
        dirty = false;

        for (int i = 0; i < GLOBAL_COUNT; i++)
            if (globals[i] != savedGlobals[i])
                prefs.putInt(GLOBALS[i].id, savedGlobals[i] = globals[i]);
        if (current != savedCurrent)
            prefs.putUInt("preset", nameHash(LIST[savedCurrent = current].name));
        for (int p = 0; p < presets::COUNT; p++)
        {
            int16_t v[LOOK_COUNT];
            bool changed = false;
            for (int k = 0; k < LOOK_COUNT; k++)
            {
                v[k] = looks[p][k];
                changed |= v[k] != savedLooks[p][k];
            }
            if (!changed)
                continue;
            prefs.putBytes(lookKey(p).c_str(), v, sizeof(v));
            memcpy(savedLooks[p], v, sizeof(v));
        }
    }
}
