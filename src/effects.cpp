#include "effects.h"
#include "layout.h"

// Effects are time based (ctx.now), so they run at the same speed whatever
// the frame rate. Each one renders into ctx.leds; brightness is applied later.

namespace
{
    const char *const PALETTE_NAMES[] = {
        "Heat", "Fire", "Ice", "Red & white", "Cloud", "Lava", "Ocean", "Forest", "Rainbow", "Rainbow stripes", "Party",
    };
    constexpr uint8_t NUM_PALETTES = sizeof(PALETTE_NAMES) / sizeof(PALETTE_NAMES[0]);

    const CRGBPalette16 &palette(uint8_t i)
    {
        static const CRGBPalette16 palettes[NUM_PALETTES] = {
            HeatColors_p,
            CRGBPalette16(CRGB::Black, CRGB::Red, CRGB::Yellow, CRGB::White),
            CRGBPalette16(CRGB::Black, CRGB::Blue, CRGB::Aqua, CRGB::White),
            CRGBPalette16(CRGB::Black, CRGB::Red, CRGB::White),
            CloudColors_p,
            LavaColors_p,
            OceanColors_p,
            ForestColors_p,
            RainbowColors_p,
            RainbowStripeColors_p,
            PartyColors_p,
        };
        return palettes[i < NUM_PALETTES ? i : 0];
    }

    // A full trip around the colour wheel takes 256 * 1024 / speed ms.
    uint8_t hueAt(uint32_t now, uint8_t speed) { return (uint64_t)now * speed / 1024; }

    // --- effects -------------------------------------------------------------

    void solid(RenderCtx &c) { fill_solid(c.leds, c.n, c.color); }

    void breathe(RenderCtx &c)
    {
        CRGB col = c.color;
        col.nscale8_video(beatsin8(c.p[0], 30, 255));
        fill_solid(c.leds, c.n, col);
    }

    void colorsweep(RenderCtx &c) { fill_solid(c.leds, c.n, CHSV(hueAt(c.now, c.p[0]), 255, 255)); }

    void rainbow(RenderCtx &c) { fill_rainbow(c.leds, c.n, hueAt(c.now, c.p[0]), c.p[1]); }

    // Two flames rising from the middle of the bottom edge up both sides.
    void fire(RenderCtx &c)
    {
        constexpr uint16_t MAX_HALF = 128;
        static uint8_t heat[2][MAX_HALF];
        const uint16_t half = min<uint16_t>(layout::halfLength(), MAX_HALF);
        const uint8_t spark = c.p[0], cool = c.p[1];
        if (c.first)
            memset(heat, 0, sizeof(heat));

        random16_add_entropy(random());
        for (uint8_t f = 0; f < 2; f++)
        {
            uint8_t *h = heat[f];
            for (uint16_t i = 0; i < half; i++) // cool down
                h[i] = qsub8(h[i], random8(0, ((cool * 10) / half) + 2));
            for (uint16_t k = half - 1; k >= 2; k--) // heat drifts up
                h[k] = (h[k - 1] + h[k - 2] + h[k - 2]) / 3;
            if (random8() < spark) // new sparks near the bottom
            {
                uint8_t y = random8(7);
                h[y] = qadd8(h[y], random8(160, 255));
            }
            for (uint16_t j = 0; j < half; j++)
                c.leds[layout::half(f, j)] = ColorFromPalette(palette(c.p[2]), scale8(h[j], 240));
        }
    }

    void confetti(RenderCtx &c)
    {
        fadeToBlackBy(c.leds, c.n, 10);
        c.leds[random16(c.n)] += CHSV(hueAt(c.now, c.p[0]) + random8(64), 200, 255);
    }

    // A dot sweeping back and forth with a fading trail.
    void sinelon(RenderCtx &c)
    {
        fadeToBlackBy(c.leds, c.n, 20);
        c.leds[beatsin16(c.p[0], 0, c.n - 1)] += CHSV(hueAt(c.now, c.p[1]), 255, 192);
    }

    // A dot running around the frame, p[0] laps per minute.
    void circle(RenderCtx &c)
    {
        fadeToBlackBy(c.leds, c.n, 20);
        uint16_t pos = ((uint64_t)c.now * c.p[0] * c.n / 60000) % c.n;
        c.leds[pos] += CHSV(hueAt(c.now, c.p[1]), 255, 192);
    }

    void pulse(RenderCtx &c)
    {
        uint8_t beat = beatsin8(c.p[0], 64, 255);
        uint8_t hue = hueAt(c.now, 20);
        for (uint16_t i = 0; i < c.n; i++)
            c.leds[i] = ColorFromPalette(palette(c.p[1]), hue + i * 2, beat - hue + i * 10);
    }

    void juggle(RenderCtx &c)
    {
        fadeToBlackBy(c.leds, c.n, 20);
        uint8_t hue = 0;
        for (uint8_t i = 0; i < c.p[0]; i++, hue += 32)
            c.leds[beatsin16(i + 7, 0, c.n - 1)] |= CHSV(hue, 200, 255);
    }
}

#define PARAM(id, name, min, max, def) {id, name, min, max, def, nullptr, 0}
#define SPEED PARAM("speed", "Speed", 1, 255, 20)
#define BPM(def) PARAM("bpm", "Beats per minute", 1, 120, def)
#define PALETTE(def) {"palette", "Palette", 0, NUM_PALETTES - 1, def, PALETTE_NAMES, NUM_PALETTES}

// Keep in sync with tools/mock-device/effects.mjs in the app.
const EffectDef EFFECTS[] = {
    {"solid", "Solid colour", true, {}, solid},
    {"breathe", "Breathe", true, {BPM(12)}, breathe},
    {"colorsweep", "Colour sweep", false, {SPEED}, colorsweep},
    {"rainbow", "Rainbow", false, {SPEED, PARAM("spread", "Spread", 1, 32, 7)}, rainbow},
    {"fire", "Fire", false, {PARAM("spark", "Sparking", 0, 255, 120), PARAM("cool", "Cooling", 20, 100, 55), PALETTE(0)}, fire},
    {"confetti", "Confetti", false, {SPEED}, confetti},
    {"sinelon", "Sinelon", false, {BPM(13), SPEED}, sinelon},
    {"circle", "Circle", false, {PARAM("bpm", "Laps per minute", 1, 120, 13), SPEED}, circle},
    {"pulse", "Pulse", false, {PARAM("bpm", "Beats per minute", 1, 220, 62), PALETTE(10)}, pulse},
    {"juggle", "Juggle", false, {PARAM("dots", "Dots", 1, 12, 8)}, juggle},
};
const uint8_t NUM_EFFECTS = sizeof(EFFECTS) / sizeof(EFFECTS[0]);
static_assert(sizeof(EFFECTS) / sizeof(EFFECTS[0]) <= MAX_EFFECTS, "raise MAX_EFFECTS");

int findEffect(const char *id)
{
    if (!id)
        return -1;
    for (uint8_t i = 0; i < NUM_EFFECTS; i++)
        if (strcmp(EFFECTS[i].id, id) == 0)
            return i;
    return -1;
}

void effectsToJson(JsonArray out)
{
    for (uint8_t i = 0; i < NUM_EFFECTS; i++)
    {
        const EffectDef &fx = EFFECTS[i];
        JsonObject o = out.add<JsonObject>();
        o["id"] = fx.id;
        o["name"] = fx.name;
        o["usesColor"] = fx.usesColor;
        JsonArray params = o["params"].to<JsonArray>();
        for (uint8_t k = 0; k < fx.numParams(); k++)
        {
            const ParamDef &p = fx.params[k];
            JsonObject po = params.add<JsonObject>();
            po["id"] = p.id;
            po["name"] = p.name;
            po["min"] = p.min;
            po["max"] = p.max;
            po["def"] = p.def;
            if (p.options)
            {
                JsonArray opts = po["options"].to<JsonArray>();
                for (uint8_t j = 0; j < p.numOptions; j++)
                    opts.add(p.options[j]);
            }
        }
    }
}
