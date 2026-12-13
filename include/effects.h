#pragma once

#include <FastLED.h>
#include <ArduinoJson.h>

constexpr uint8_t MAX_PARAMS = 4;
constexpr uint8_t MAX_EFFECTS = 32;

// An effect parameter. Values are uint8_t; with `options` it is a choice and
// the value indexes into that list.
struct ParamDef
{
    const char *id;
    const char *name;
    uint8_t min, max, def;
    const char *const *options;
    uint8_t numOptions;
};

struct RenderCtx
{
    CRGB *leds;
    uint16_t n;
    uint32_t now;     // millis()
    uint8_t *p;       // param values, in ParamDef order. An effect may change them (the story
                      // moves its scene along); the device then tells the apps.
    CRGB color;       // primary colour from state
    bool first;       // first frame since this effect was selected
};

// How lively an effect is, so the app can group them. Listed in this order.
enum class Category : uint8_t { Basics, Mellow, Lively, Energetic, Story };

struct EffectDef
{
    const char *id; // also the NVS key for its params: keep it under 16 chars
    const char *name;
    Category category;
    bool usesColor;
    ParamDef params[MAX_PARAMS]; // unused slots have id == nullptr
    void (*render)(RenderCtx &);

    uint8_t numParams() const
    {
        uint8_t n = 0;
        while (n < MAX_PARAMS && params[n].id)
            n++;
        return n;
    }
};

extern const EffectDef EFFECTS[];
extern const uint8_t NUM_EFFECTS;

void effectsBegin();            // after layout::begin()
int findEffect(const char *id); // -1 when unknown
void effectsToJson(JsonArray out);
