#include "effects.h"
#include "config.h"
#include "fxmath.h"
#include "layout.h"
#include "story.h"

// Effects are time based (ctx.now), so they run at the same speed whatever
// the frame rate. Each one renders into ctx.leds; brightness is applied later.
//
// The strip is a loop round the painting, so nothing treats its two ends (at
// the bottom-right corner) as special: things that move go round the corners,
// and patterns fit a whole number of times into a lap.
//
// Most effects are a function of where an LED is (Geo) and the time, using
// the float maths in fxmath.h. The app's mock device has a JavaScript copy of
// every effect in tools/mock-device/effects.mjs: change both together.

namespace
{
    using namespace fx;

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

    // Colour schemes for the newer effects, from dark to bright. The last is a rainbow.
    const char *const THEME_NAMES[] = {"Lava", "Ocean", "Forest", "Sunset", "Candy", "Indigo", "Rainbow"};
    constexpr uint8_t NUM_THEMES = sizeof(THEME_NAMES) / sizeof(THEME_NAMES[0]);
    const Col THEMES[NUM_THEMES - 1][4] = {
        {{20, 0, 0}, {170, 15, 0}, {255, 90, 0}, {255, 200, 50}},
        {{0, 5, 30}, {0, 55, 140}, {0, 150, 170}, {150, 230, 255}},
        {{2, 14, 2}, {15, 85, 10}, {100, 165, 20}, {210, 230, 90}},
        {{35, 0, 55}, {190, 25, 80}, {255, 110, 40}, {255, 200, 90}},
        {{50, 0, 80}, {255, 40, 150}, {70, 150, 255}, {200, 255, 240}},
        {{2, 2, 30}, {30, 20, 140}, {90, 110, 230}, {200, 210, 255}},
    };

    // A theme at level 0 (dark) .. 1 (bright).
    Col themed(uint8_t theme, float level)
    {
        if (theme >= NUM_THEMES - 1)
            return spectrum(level * 0.85f) * smooth(0, 0.35f, level);
        return ramp(THEMES[theme], 4, level);
    }

    // A theme going round in a circle, t in 0..1 (the rainbow, or a ramp up and back down).
    Col themedCycle(uint8_t theme, float t)
    {
        if (theme >= NUM_THEMES - 1)
            return spectrum(t);
        return ramp(THEMES[theme], 4, 0.2f + 0.8f * (1 - fabsf(2 * frac(t) - 1)));
    }

    // A full trip around the colour wheel takes 256 * 1024 / speed ms.
    uint8_t hueAt(uint32_t now, uint8_t speed) { return (uint64_t)now * speed / 1024; }

    // An effect's own clock in ms, running `rate` times as fast as real time.
    // Speed sliders change the rate, so moving one changes the pace without
    // making the picture jump. Kept in double: see phase().
    struct Clock
    {
        double ms = 0;
        uint32_t last = 0;

        double tick(const RenderCtx &c, float rate)
        {
            if (!c.first)
                ms += (uint32_t)(c.now - last) * (double)rate;
            last = c.now;
            return ms;
        }
    };

    // --- where each LED sits -------------------------------------------------

    struct Geo
    {
        Side side;
        float x, y; // 0..1, origin top-left
        float u;    // along the strip, 0..1. Moving in u goes round the frame.
        float ang;  // round the middle of the painting, 0..1 clockwise from straight up
        float rise; // up both sides from the middle of the bottom: 0 there, 1 at the middle of the top
    };
    Geo geo[NUM_LEDS];
    float aspect = 1; // painting width / height

    // Distance between two places on the loop (u or ang), 0..0.5.
    float loopDist(float a, float b)
    {
        float d = frac(a - b);
        return d > 0.5f ? 1 - d : d;
    }
    // Signed: positive when a is ahead of b in strip direction, -0.5..0.5.
    float loopDelta(float a, float b) { return frac(a - b + 0.5f) - 0.5f; }

    // Where on the loop the LED nearest height y on a side is.
    float uAt(Side side, float y)
    {
        float best = 2, u = 0;
        for (uint16_t i = 0; i < NUM_LEDS; i++)
            if (geo[i].side == side && fabsf(geo[i].y - y) < best)
            {
                best = fabsf(geo[i].y - y);
                u = geo[i].u;
            }
        return u;
    }

    uint16_t wrapLed(int32_t i, uint16_t n)
    {
        i %= n;
        return i < 0 ? i + n : i;
    }

    // Adds col at strip position pos (in LEDs, wraps round), split between the
    // two nearest LEDs so a moving dot glides instead of jumping.
    void dot(CRGB *leds, uint16_t n, float pos, CRGB col)
    {
        float f = floorf(pos);
        uint8_t w = (pos - f) * 255;
        CRGB a = col, b = col;
        a.nscale8(255 - w);
        b.nscale8(w);
        leds[wrapLed(f, n)] += a;
        leds[wrapLed(f + 1, n)] += b;
    }

    // A dot that went from `from` to `to` (strip positions) since the last
    // frame, the short way round. A fast one lights every LED it passed.
    void streak(CRGB *leds, uint16_t n, float from, float to, CRGB col)
    {
        float d = to - from;
        d -= n * floorf(d / n + 0.5f);
        const float end = from + d;
        for (float p = ceilf(fminf(from, end)); p < fmaxf(from, end); p++)
            if (fabsf(p - end) >= 1) // the last two are the dot's
                leds[wrapLed(p, n)] += col;
        dot(leds, n, to, col);
    }

    // --- basics --------------------------------------------------------------

    void solid(RenderCtx &c) { fill_solid(c.leds, c.n, c.color); }

    void breathe(RenderCtx &c)
    {
        CRGB col = c.color;
        col.nscale8_video(beatsin8(c.p[0], 30, 255));
        fill_solid(c.leds, c.n, col);
    }

    void colorsweep(RenderCtx &c) { fill_solid(c.leds, c.n, CHSV(hueAt(c.now, c.p[0]), 255, 255)); }

    // A whole number of rainbows round the frame, so they join up.
    void rainbow(RenderCtx &c)
    {
        const uint8_t hue = hueAt(c.now, c.p[0]);
        for (uint16_t i = 0; i < c.n; i++)
            c.leds[i] = CHSV(hue + i * 256 * c.p[1] / c.n, 255, 255);
    }

    // --- mellow --------------------------------------------------------------

    // Curtains of green and violet light drifting over the sky, as far up north.
    const Col AURORA[] = {{20, 255, 110}, {0, 190, 170}, {130, 50, 220}};
    void aurora(RenderCtx &c)
    {
        static Clock clock;
        const double t = clock.tick(c, c.p[0] / 30.0f);
        const float drift = travel(t, 0.13f), against = travel(t, 0.29f), tint = travel(t, 0.05f), shimmer = travel(t, 1.5f);
        for (uint16_t i = 0; i < c.n; i++)
        {
            const Geo &g = geo[i];
            const float s = g.ang < 0.5f ? g.ang : g.ang - 1; // -0.5..0.5: the jump is at the bottom, where there's no sky
            const float sky = g.side == Side::Top ? 1 : g.side == Side::Bottom ? 0.12f : 1 - 0.88f * smooth(0.2f, 0.8f, g.y);
            float curtain = smooth(0.3f, 0.85f, 0.65f * noise(s * 9 + drift, 11) + 0.35f * noise(s * 21 - against, 12));
            curtain *= 0.75f + 0.25f * noise(shimmer + i * 0.6f, 14);
            const Col tone = ramp(AURORA, 3, 0.6f * noise(s * 3 - tint, 13) + 0.6f * (1 - g.y) - 0.1f); // violet higher up
            c.leds[i] = rgb(Col{2, 4, 18} + tone * (curtain * sky));
        }
    }

    // Slow swells rolling round the frame both ways, bright where they meet.
    const Col SEA[] = {{0, 6, 30}, {0, 50, 140}, {0, 140, 165}, {170, 230, 255}};
    void waves(RenderCtx &c)
    {
        static Clock clock;
        const double t = clock.tick(c, c.p[0] / 30.0f);
        const float a = phase(t, 0.07f), b = phase(t, -0.045f), d = phase(t, 0.025f);
        for (uint16_t i = 0; i < c.n; i++)
        {
            const float u = geo[i].u;
            const float h = 0.45f * wave(u * 3 - a) + 0.35f * wave(u * 5 - b) + 0.2f * wave(u * 2 - d);
            c.leds[i] = rgb(ramp(SEA, 4, h * h * 1.15f));
        }
    }

    // Warm flickering light, as from candles all round the painting. Uses the chosen colour.
    void candle(RenderCtx &c)
    {
        const float amount = c.p[0] / 255.0f;
        const float slow = travel(c.now, 4), fast = travel(c.now, 13);
        const float gust = smooth(0.5f, 0.9f, noise(travel(c.now, 0.5f), 21)); // now and then a draught
        const Col base = toCol(c.color);
        for (uint16_t i = 0; i < c.n; i++)
        {
            const uint16_t flame = i / 3; // neighbours share a flame
            const float b = 1 - amount * (0.45f * noise(slow, 22 + flame) + 0.45f * gust * noise(fast, 60 + flame));
            c.leds[i] = rgb(Col{base.r * b, base.g * b * b, base.b * b * b * b}); // dimmer is redder, like a flame
        }
    }

    // A deep blue night. Stars come and go; now and then one shoots across the sky.
    void stars(RenderCtx &c)
    {
        static Clock clock;
        const double t = clock.tick(c, c.p[1] / 30.0f);
        const float density = c.p[0] / 100.0f, twinkle = travel(t, 0.35f);

        constexpr double SLOT = 8000; // ms; about half of them have a shooting star
        const uint32_t slot = t / SLOT;
        const float age = (t - slot * SLOT) / 1000 - hashf(31, slot) * 5;
        const bool shooting = hashf(32, slot) < 0.5f && age > 0 && age < 1.2f;
        const float dir = hashf(33, slot) < 0.5f ? -1 : 1;
        const float head = hashf(34, slot) * 0.4f - 0.2f + dir * age * 0.2f; // across the top half

        for (uint16_t i = 0; i < c.n; i++)
        {
            const Geo &g = geo[i];
            Col col = mix(Col{1, 2, 14}, Col{3, 6, 32}, 1 - g.y);
            if (hashf(35, i) < density)
            {
                const float tw = noise(twinkle + hashf(36, i) * 100, 37 + i);
                col = col + mix(Col{255, 200, 150}, Col{150, 180, 255}, hashf(38, i)) * (0.04f + 0.7f * tw * tw * tw);
            }
            if (shooting)
            {
                const float ahead = ((g.ang < 0.5f ? g.ang : g.ang - 1) - head) * dir;
                const float trail = ahead > 0 ? bump(ahead, 0, 0.01f) : expf(ahead / 0.035f);
                col = col + Col{220, 230, 255} * (trail * (1 - age / 1.2f));
            }
            c.leds[i] = rgb(col);
        }
    }

    // Soft blobs of colour drifting round the frame, merging and parting.
    void lava(RenderCtx &c)
    {
        constexpr uint8_t BLOBS = 5;
        static Clock clock;
        const double t = clock.tick(c, c.p[0] / 30.0f);
        float at[BLOBS], size[BLOBS];
        for (uint8_t j = 0; j < BLOBS; j++)
        {
            const float dir = j % 2 ? -1 : 1;
            at[j] = hashf(41, j) + phase(t, dir * (0.006f + 0.004f * j)) + 0.06f * sinf(TAU * phase(t, 0.011f + 0.003f * j));
            size[j] = 0.04f + 0.03f * wave(phase(t, 0.017f + 0.005f * j) + hashf(42, j));
        }
        for (uint16_t i = 0; i < c.n; i++)
        {
            float v = 0;
            for (uint8_t j = 0; j < BLOBS; j++)
                v += bump(loopDist(geo[i].u, at[j]), 0, size[j]);
            c.leds[i] = rgb(themed(c.p[1], 0.06f + 0.8f * clamp01(v * 0.8f)));
        }
    }

    // A soft beam turning slowly round the painting, lighting one part after
    // another. Uses the chosen colour.
    void beam(RenderCtx &c)
    {
        static Clock clock;
        const float turn = phase(clock.tick(c, c.p[0] / 60.0f), 1);
        const uint8_t beams = c.p[1];
        const float width = 0.015f + c.p[2] / 100.0f * 0.1f;
        const Col base = toCol(c.color);
        for (uint16_t i = 0; i < c.n; i++)
        {
            const float d = loopDist(geo[i].ang * beams, turn * beams) / beams; // to the nearest beam
            c.leds[i] = rgb(base * (0.05f + 0.95f * bump(d, 0, width)));
        }
    }

    // Drops falling on still water: a ring spreads from where each lands, and fades.
    void ripples(RenderCtx &c)
    {
        constexpr double SLOT = 350;               // ms; a drop may land in each
        constexpr float LIFE = 2.8f, SPEED = 0.09f; // seconds a ring lasts; how fast it spreads, laps a second
        const float chance = c.p[0] / 100.0f;
        const double t = c.now;
        const uint32_t cur = t / SLOT;
        float level[NUM_LEDS] = {};
        for (uint32_t slot = cur - (uint32_t)(LIFE * 1000 / SLOT) - 1; slot != cur + 1; slot++)
        {
            if (hashf(51, slot) >= chance)
                continue;
            const float age = (t - slot * SLOT) / 1000 - hashf(52, slot) * (SLOT / 1000);
            if (age < 0 || age > LIFE)
                continue;
            const float at = hashf(53, slot), r = age * SPEED, width = 0.012f + 0.008f * age;
            float fade = 1 - age / LIFE;
            fade *= fade * (0.5f + 0.5f * hashf(54, slot));
            const float splash = 1 - smooth(0, 0.3f, age);
            for (uint16_t i = 0; i < c.n; i++)
            {
                const float d = loopDist(geo[i].u, at);
                if (fabsf(d - r) < 4 * width)
                    level[i] += fade * bump(d, r, width);
                if (d < 0.05f)
                    level[i] += fade * splash * bump(d, 0, 0.012f);
            }
        }
        for (uint16_t i = 0; i < c.n; i++)
            c.leds[i] = rgb(themed(c.p[1], 0.07f + 0.85f * clamp01(level[i])));
    }

    // --- lively --------------------------------------------------------------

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

    // A dot racing round the frame, slowing and surging once a lap, with a fading trail.
    void sinelon(RenderCtx &c)
    {
        static Clock clock;
        static float last;
        const float lap = phase(clock.tick(c, c.p[0] / 60.0f), 1);
        const float pos = frac(lap + 0.14f * sinf(lap * TAU)) * c.n;
        if (c.first)
            last = pos;
        fadeToBlackBy(c.leds, c.n, 20);
        streak(c.leds, c.n, last, pos, CHSV(hueAt(c.now, c.p[1]), 255, 192));
        last = pos;
    }

    // A dot running around the frame, p[0] laps per minute.
    void circle(RenderCtx &c)
    {
        static Clock clock;
        static float last;
        const float pos = phase(clock.tick(c, c.p[0] / 60.0f), 1) * c.n;
        if (c.first)
            last = pos;
        fadeToBlackBy(c.leds, c.n, 20);
        streak(c.leds, c.n, last, pos, CHSV(hueAt(c.now, c.p[1]), 255, 192));
        last = pos;
    }

    // Dots weaving round the frame both ways, overtaking and crossing like juggled balls.
    void juggle(RenderCtx &c)
    {
        constexpr uint8_t MAX_DOTS = 12;
        static Clock clock;
        static float last[MAX_DOTS];
        static uint8_t lastDots;
        const double t = clock.tick(c, c.p[1] / 50.0f);
        const uint8_t dots = min<uint8_t>(c.p[0], MAX_DOTS);
        fadeToBlackBy(c.leds, c.n, 20);
        for (uint8_t i = 0; i < dots; i++)
        {
            const float surges = 2 + i % 3; // speed-ups per lap; never so strong that it turns back
            const float lap = phase(t, 0.18f + 0.05f * i);
            const float u = lap + 0.75f / (TAU * surges) * sinf(lap * surges * TAU);
            const float pos = frac((i % 2 ? -u : u) + i * 0.37f) * c.n;
            if (c.first || i >= lastDots)
                last[i] = pos;
            streak(c.leds, c.n, last[i], pos, CHSV(i * 32, 200, 255));
            last[i] = pos;
        }
        lastDots = dots;
    }

    void pulse(RenderCtx &c)
    {
        uint8_t beat = beatsin8(c.p[0], 64, 255);
        uint8_t hue = hueAt(c.now, 20);
        for (uint16_t i = 0; i < c.n; i++)
        {
            uint8_t at = i * 256 / c.n; // once round the frame, so the colours join up
            c.leds[i] = ColorFromPalette(palette(c.p[1]), hue + at, beat - hue + at * 4);
        }
    }

    // Marquee lights running round the frame in rainbow colours.
    void chase(RenderCtx &c)
    {
        static Clock clock;
        const uint16_t lights = max(1, c.n / c.p[1]); // a whole number of them round the frame
        const float run = phase(clock.tick(c, c.p[0] / 2.0f), lights / (float)c.n);
        const float hue = phase(c.now, 0.05f);
        for (uint16_t i = 0; i < c.n; i++)
        {
            const float u = geo[i].u;
            c.leds[i] = rgb(spectrum(u + hue) * smooth(0.55f, 1, wave(u * lights - run)));
        }
    }

    // Balls bouncing up and down the sides; the floor lights up where they land.
    void bounce(RenderCtx &c)
    {
        constexpr float KEEP = 0.75f; // speed kept at each bounce
        constexpr float TOP = 2.6f;   // seconds a bounce up to the top corners and back takes
        constexpr float REST = 0.8f;  // seconds on the floor before it's thrown up again
        static Clock clock;
        const double t = clock.tick(c, c.p[1] / 50.0f);
        Col out[NUM_LEDS] = {};
        for (uint8_t j = 0; j < c.p[0]; j++)
        {
            const bool left = j % 2;
            const float first = TOP * (0.75f + 0.25f * hashf(61, j)); // the first, highest bounce
            const float bouncing = first / (1 - KEEP);                // all of them: first + first * KEEP + ...
            const float cycle = bouncing + REST;
            const float s = frac(phase(t, 1 / cycle) + hashf(62, j)) * cycle;

            float height = 0, landed = 99, hit = 0;
            if (s < bouncing)
            {
                const int k = (int)floorf(logf(1 - s / bouncing) / logf(KEEP)); // which bounce
                if (k < 25)
                {
                    const float start = bouncing * (1 - powf(KEEP, k)), len = first * powf(KEEP, k);
                    const float x = (s - start) / len;
                    height = (len / TOP) * (len / TOP) * 4 * x * (1 - x);
                    landed = s - start;
                    hit = powf(KEEP, k);
                }
            }

            const Col colour = spectrum(j * 0.17f + 0.02f);
            const Side side = left ? Side::Left : Side::Right;
            for (uint16_t i = 0; i < c.n; i++)
            {
                const Geo &g = geo[i];
                if (g.side == side)
                    out[i] = out[i] + colour * bump(1 - g.y, height, 0.03f);
                else if (g.side == Side::Bottom)
                    out[i] = out[i] + colour * (0.8f * hit * expf(-landed / 0.15f) * bump(g.x, left ? 0 : 1, 0.2f));
            }
        }
        for (uint16_t i = 0; i < c.n; i++)
            c.leds[i] = rgb(out[i]);
    }

    // Flowing colour, worked out from where each LED is on the painting.
    void plasma(RenderCtx &c)
    {
        static Clock clock;
        const double t = clock.tick(c, c.p[0] / 40.0f);
        const float a = phase(t, 0.11f), b = phase(t, -0.07f), d = phase(t, 0.05f), shift = phase(t, 0.02f);
        const float cx = aspect * (0.5f + 0.4f * sinf(TAU * phase(t, 0.031f))), cy = 0.5f + 0.4f * sinf(TAU * phase(t, 0.023f));
        for (uint16_t i = 0; i < c.n; i++)
        {
            const float x = geo[i].x * aspect, y = geo[i].y, dx = x - cx, dy = y - cy;
            const float v = sinf(TAU * (x * 1.3f + a)) + sinf(TAU * (y * 1.1f + b)) + sinf(TAU * ((x + y) * 0.8f + d)) +
                            sinf(TAU * (sqrtf(dx * dx + dy * dy) * 1.5f - a));
            c.leds[i] = rgb(themedCycle(c.p[1], v / 8 + 0.5f + shift));
        }
    }

    // --- energetic -----------------------------------------------------------

    // Comets racing round the frame both ways, trailing sparks.
    void comets(RenderCtx &c)
    {
        static Clock clock;
        const double t = clock.tick(c, c.p[1] / 50.0f);
        const uint32_t sparkle = c.now / 40; // the sparks change 25 times a second
        Col out[NUM_LEDS] = {};
        for (uint8_t j = 0; j < c.p[0]; j++)
        {
            const float dir = j % 2 ? -1 : 1;
            const float head = hashf(71, j) + phase(t, dir * (0.4f + 0.3f * hashf(72, j)));
            const float len = 0.035f + 0.04f * hashf(73, j);
            const Col colour = spectrum(hashf(74, j) + phase(c.now, 0.04f));
            for (uint16_t i = 0; i < c.n; i++)
            {
                const float ahead = loopDelta(geo[i].u, head) * dir; // > 0: in front of the head
                if (ahead > 0.03f || ahead < -8 * len)
                    continue;
                const float spark = ahead > -0.01f ? 1 : 0.3f + 0.7f * hashf(75 + j, i + 131 * sparkle);
                const float b = ahead > 0 ? bump(ahead, 0, 0.007f) : expf(ahead / len) * spark;
                out[i] = out[i] + mix(colour, Col{255, 255, 255}, bump(ahead, 0, 0.01f)) * b;
            }
        }
        for (uint16_t i = 0; i < c.n; i++)
            c.leds[i] = rgb(out[i]);
    }

    // Rockets climb the sides and burst into showers of sparks.
    void fireworks(RenderCtx &c)
    {
        constexpr double SLOT = 600;                // ms; a rocket may go up in each
        constexpr float CLIMB = 1.1f, BURST = 1.8f; // seconds
        const float chance = c.p[0] / 100.0f;
        const double t = c.now;
        const uint32_t cur = t / SLOT, sparkle = c.now / 45;
        Col out[NUM_LEDS] = {};
        float flash = 0;
        for (uint32_t slot = cur - (uint32_t)((CLIMB + BURST) * 1000 / SLOT) - 1; slot != cur + 1; slot++)
        {
            if (hashf(81, slot) >= chance)
                continue;
            const float age = (t - slot * SLOT) / 1000 - hashf(82, slot) * (SLOT / 1000);
            if (age < 0 || age > CLIMB + BURST)
                continue;
            const Side side = hashf(83, slot) < 0.5f ? Side::Left : Side::Right;
            const float top = 0.05f + 0.3f * hashf(84, slot); // where it bursts, y from the top

            if (age < CLIMB)
            {
                const float p = 1 - (1 - age / CLIMB) * (1 - age / CLIMB); // slowing as it climbs
                const float y = 1 - p * (1 - top);
                for (uint16_t i = 0; i < c.n; i++)
                {
                    if (geo[i].side != side)
                        continue;
                    const float below = geo[i].y - y;
                    const float b = below < 0 ? bump(below, 0, 0.015f) : expf(-below / 0.07f) * (0.25f + 0.75f * hashf(86, i + 97 * sparkle));
                    out[i] = out[i] + Col{255, 170, 90} * b;
                }
                continue;
            }

            const float a = age - CLIMB, at = uAt(side, top);
            const float r = 0.12f * (1 - expf(-a * 3.5f)); // spreads fast, then slows
            float fade = 1 - a / BURST;
            fade *= fade;
            flash += expf(-a / 0.07f);
            const Col colour = mix(spectrum(hashf(85, slot)), Col{255, 190, 80}, smooth(0.3f, 1, a / BURST)); // cools to gold
            for (uint16_t i = 0; i < c.n; i++)
            {
                const float inside = smooth(r + 0.015f, r - 0.01f, loopDist(geo[i].u, at));
                const float spark = hashf(87 + slot, i + 89 * sparkle) < 0.45f ? 1 : 0.2f;
                out[i] = out[i] + colour * (inside * fade * spark);
            }
        }
        for (uint16_t i = 0; i < c.n; i++)
            c.leds[i] = rgb(out[i] + Col{50, 40, 60} * clamp01(flash));
    }

    // The frame cut into blocks of colour that change on every beat, with a
    // white flash on the first beat of each bar.
    void disco(RenderCtx &c)
    {
        static Clock clock;
        const double beats = clock.tick(c, c.p[0] / 60.0f) / 1000;
        const uint32_t beat = beats;
        const float in = beats - beat; // through the beat, 0..1
        const uint8_t blocks = c.p[1];
        const float punch = 0.25f + 0.75f * expf(-in * 4);
        const float flash = beat % 4 == 0 ? 0.7f * expf(-in * 12) : 0;
        const float turn = hashf(91, beat / 8); // the blocks move every two bars
        for (uint16_t i = 0; i < c.n; i++)
        {
            const uint16_t block = min<uint16_t>(frac(geo[i].u + turn) * blocks, blocks - 1);
            const bool lit = hashf(93 + beat, block) < 0.7f;
            c.leds[i] = rgb(spectrum(hashf(92 + beat, block)) * (lit ? punch : 0.03f) + Col{255, 255, 255} * flash);
        }
    }

    // On every beat a ring of light bursts out of the bottom and races up both
    // sides; every fourth comes down from the top. The colour turns each bar.
    void shockwave(RenderCtx &c)
    {
        static Clock clock;
        const double beats = clock.tick(c, c.p[0] / 60.0f) / 1000;
        const uint32_t beat = beats;
        const float in = beats - beat;
        const float hue = hashf(95, beat / 4);
        const bool down = beat % 4 == 3;
        const Col colour = spectrum(hue);
        const Col glow = spectrum(hue + 0.5f) * 0.06f + colour * (0.35f * expf(-in * 10)); // and a kick on the beat
        for (uint16_t i = 0; i < c.n; i++)
        {
            const float behind = in * 1.15f - (down ? 1 - geo[i].rise : geo[i].rise); // > 0 once the front has passed
            const float b = (behind < 0 ? bump(behind, 0, 0.03f) : expf(-behind / 0.25f)) * (1 - 0.75f * in);
            c.leds[i] = rgb(glow + mix(colour, Col{255, 255, 255}, 0.6f * bump(behind, 0, 0.03f)) * b);
        }
    }

    // Coloured blades turning round the painting, speeding up, slowing down
    // and turning back.
    void spin(RenderCtx &c)
    {
        constexpr float PERIOD = 12; // seconds from full speed one way to the other and back
        static uint32_t last;
        static float turned;
        const uint8_t blades = c.p[0];
        const float fastest = c.p[1] / 100.0f * 1.6f; // turns a second
        const float speed = fastest * sinf(TAU * phase(c.now, 1 / PERIOD)) + 0.05f;
        if (!c.first)
            turned = frac(turned + (c.now - last) / 1000.0f * speed);
        last = c.now;
        const float hue = phase(c.now, 0.03f);
        for (uint16_t i = 0; i < c.n; i++)
        {
            const float x = (geo[i].ang - turned) * blades, fl = floorf(x);
            const float s = sinf((x - fl) * TAU / 2); // 0 between blades, so the colour change doesn't show
            const int blade = ((int)fl % blades + blades) % blades;
            c.leds[i] = rgb(spectrum(hue + (float)blade / blades) * (s * s * s));
        }
    }

    // Short bright flashes: the chosen colour, white, or a new colour each flash.
    const char *const STROBE_COLOURS[] = {"Chosen colour", "White", "Rainbow"};
    void strobe(RenderCtx &c)
    {
        static Clock clock;
        const double flashes = clock.tick(c, c.p[0]) / 1000;
        const uint32_t flash = flashes;
        const bool on = flashes - flash < 0.03f * c.p[0]; // 30 ms each
        const CRGB colour = c.p[1] == 0 ? c.color : c.p[1] == 1 ? CRGB(255, 255, 255) : rgb(spectrum(hashf(99, flash)));
        fill_solid(c.leds, c.n, on ? colour : CRGB::Black);
    }
}

void effectsBegin()
{
    aspect = layout::aspect();
    for (uint16_t i = 0; i < NUM_LEDS; i++)
    {
        const LedPos &p = layout::pos(i);
        Geo &g = geo[i];
        g.side = p.side;
        g.x = p.x / 255.0f;
        g.y = p.y / 255.0f;
        g.u = (float)i / NUM_LEDS;
        g.ang = frac(atan2f((g.x - 0.5f) * aspect, 0.5f - g.y) / TAU);
        g.rise = 1; // the middle of the top, if the strip has an odd LED out
    }
    const uint16_t half = layout::halfLength();
    for (uint16_t j = 0; j < half; j++)
        geo[layout::half(0, j)].rise = geo[layout::half(1, j)].rise = (j + 0.5f) / half;
}

#define PARAM(id, name, min, max, def) {id, name, min, max, def, nullptr, 0}
#define CHOICE(id, name, def, options) {id, name, 0, sizeof(options) / sizeof(options[0]) - 1, def, options, sizeof(options) / sizeof(options[0])}
#define SPEED PARAM("speed", "Speed", 1, 255, 20)
#define PACE(def) PARAM("speed", "Speed", 1, 100, def)
#define BPM(def) PARAM("bpm", "Beats per minute", 1, 120, def)
#define PALETTE(def) {"palette", "Palette", 0, NUM_PALETTES - 1, def, PALETTE_NAMES, NUM_PALETTES}
#define THEME(def) {"theme", "Colours", 0, NUM_THEMES - 1, def, THEME_NAMES, NUM_THEMES}

// Grouped by category, in the order the app lists them.
// Keep in sync with tools/mock-device/effects.mjs in the app.
const EffectDef EFFECTS[] = {
    {"solid", "Solid colour", Category::Basics, true, {}, solid},
    {"breathe", "Breathe", Category::Basics, true, {BPM(12)}, breathe},
    {"colorsweep", "Colour sweep", Category::Basics, false, {SPEED}, colorsweep},
    {"rainbow", "Rainbow", Category::Basics, false, {SPEED, PARAM("spread", "Rainbows round the frame", 1, 6, 1)}, rainbow},

    {"aurora", "Aurora", Category::Mellow, false, {PACE(30)}, aurora},
    {"waves", "Ocean waves", Category::Mellow, false, {PACE(30)}, waves},
    {"candle", "Candlelight", Category::Mellow, true, {PARAM("flicker", "Flicker", 0, 255, 120)}, candle},
    {"stars", "Starry night", Category::Mellow, false, {PARAM("stars", "Stars", 1, 100, 40), PACE(30)}, stars},
    {"lava", "Lava lamp", Category::Mellow, false, {PACE(30), THEME(0)}, lava},
    {"beam", "Lighthouse", Category::Mellow, true, {PARAM("rpm", "Turns per minute", 1, 30, 3), PARAM("beams", "Beams", 1, 4, 1), PARAM("width", "Beam width", 1, 100, 40)}, beam},
    {"ripples", "Raindrops", Category::Mellow, false, {PARAM("drops", "Drops", 1, 100, 35), THEME(1)}, ripples},

    {"fire", "Fire", Category::Lively, false, {PARAM("spark", "Sparking", 0, 255, 120), PARAM("cool", "Cooling", 20, 100, 55), PALETTE(0)}, fire},
    {"confetti", "Confetti", Category::Lively, false, {SPEED}, confetti},
    {"sinelon", "Sinelon", Category::Lively, false, {PARAM("bpm", "Laps per minute", 1, 120, 13), SPEED}, sinelon},
    {"circle", "Circle", Category::Lively, false, {PARAM("bpm", "Laps per minute", 1, 120, 13), SPEED}, circle},
    {"juggle", "Juggle", Category::Lively, false, {PARAM("dots", "Dots", 1, 12, 8), PACE(50)}, juggle},
    {"pulse", "Pulse", Category::Lively, false, {PARAM("bpm", "Beats per minute", 1, 220, 62), PALETTE(10)}, pulse},
    {"chase", "Chase", Category::Lively, false, {PACE(40), PARAM("spacing", "Spacing", 2, 12, 4)}, chase},
    {"bounce", "Bouncing balls", Category::Lively, false, {PARAM("balls", "Balls", 1, 6, 3), PACE(50)}, bounce},
    {"plasma", "Plasma", Category::Lively, false, {PACE(40), THEME(NUM_THEMES - 1)}, plasma},

    {"comets", "Comets", Category::Energetic, false, {PARAM("comets", "Comets", 1, 8, 4), PACE(50)}, comets},
    {"fireworks", "Fireworks", Category::Energetic, false, {PARAM("rockets", "Rockets", 1, 100, 45)}, fireworks},
    {"disco", "Disco", Category::Energetic, false, {PARAM("bpm", "Beats per minute", 60, 180, 120), PARAM("blocks", "Blocks", 4, 22, 10)}, disco},
    {"shockwave", "Shockwave", Category::Energetic, false, {PARAM("bpm", "Beats per minute", 60, 180, 128)}, shockwave},
    {"spin", "Spin", Category::Energetic, false, {PARAM("blades", "Blades", 1, 6, 3), PACE(50)}, spin},
    {"strobe", "Strobe", Category::Energetic, true, {PARAM("rate", "Flashes per second", 1, 12, 4), CHOICE("colour", "Colour", 0, STROBE_COLOURS)}, strobe},

    {"story", "Story", Category::Story, false, {STORY_PARAMS}, story},
};
const uint8_t NUM_EFFECTS = sizeof(EFFECTS) / sizeof(EFFECTS[0]);
static_assert(sizeof(EFFECTS) / sizeof(EFFECTS[0]) <= MAX_EFFECTS, "raise MAX_EFFECTS");

static const char *categoryName(Category c)
{
    switch (c)
    {
    case Category::Basics: return "Basics";
    case Category::Mellow: return "Mellow";
    case Category::Lively: return "Lively";
    case Category::Energetic: return "Energetic";
    default: return "Story";
    }
}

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
        const EffectDef &def = EFFECTS[i];
        JsonObject o = out.add<JsonObject>();
        o["id"] = def.id;
        o["name"] = def.name;
        o["category"] = categoryName(def.category);
        o["usesColor"] = def.usesColor;
        JsonArray params = o["params"].to<JsonArray>();
        for (uint8_t k = 0; k < def.numParams(); k++)
        {
            const ParamDef &p = def.params[k];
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
