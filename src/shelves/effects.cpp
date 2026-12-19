#include "effects.h"
#include "presets.h"

#include <fxmath.h>
#include <string.h>

namespace
{
    using audio::NUM_BANDS;
    using audio::BASS;
    using audio::MID;
    using audio::TREBLE;
    using namespace settings;

    constexpr uint16_t MAX_LEDS = 300; // longest strip the effects' own buffers take

    // The audio as shown: jumps up at once, falls back as slowly as Fade says.
    struct Smoothed
    {
        float level, bass, mid, treble;
        float bands[NUM_BANDS];
    };

    struct Ctx
    {
        CRGB *leds;
        uint16_t n;
        const audio::Features &a; // as heard: for flashes and the quick effects
        const Smoothed &s;        // as shown, falling back with Fade: for the calmer ones
        bool beat;                // a beat (kick) since the last frame
        bool hit;                 // a hit (hi-hat, snare, clap) since the last frame
        float dt;                 // seconds since the last frame
        float keep;               // how much light is left a frame later, 0..1: from Fade
        uint8_t hue;              // base colour
        float speed;              // 0..1
        bool mirror;              // grow from the centre out instead of from the start
        float amount;             // 0..1, means something per effect: see EFFECTS[]
        float spread;             // 0..1, how far the colour changes
        bool first;               // just switched to this preset
        CRGB *upper;              // the upper strip, for effects that draw it themselves
        uint16_t nUpper;
    };

    uint8_t v8(float v) { return v <= 0 ? 0 : v >= 1 ? 255 : (uint8_t)(v * 255 + 0.5f); }

    // A rel or att value (1: as loud as usual) as a brightness: the usual
    // shows at about a third, twice the usual in full.
    float lift(float rel) { return fx::clamp01((rel - 0.5f) * 0.66f); }

    // How far LED i is along whatever grows, in LEDs: from the start, or from
    // the centre when mirrored. span() is how far that can go.
    float dist(const Ctx &c, int i) { return c.mirror ? fabsf(i + 0.5f - c.n * 0.5f) : i + 0.5f; }
    float span(const Ctx &c) { return c.mirror ? c.n * 0.5f : c.n; }

    // The colour for the next flash: Colour change 0 keeps the base colour,
    // more jumps further round the wheel every time.
    uint8_t nextHue(const Ctx &c, uint8_t &step)
    {
        if (c.spread < 0.02f)
            return c.hue;
        step += (uint8_t)(c.spread * 128) + random8(1 + (uint8_t)(c.spread * 64));
        return c.hue + step;
    }

    // A flash: full for a moment, then falling as Fade says.
    struct Flash
    {
        float v = 0, held = 0;
        void fire(float strength)
        {
            v = fmaxf(v, strength);
            held = 0;
        }
        void step(const Ctx &c, float hold)
        {
            if ((held += c.dt) > hold)
                v *= c.keep;
        }
    };

    // Not audio: to check the strip. A rainbow flowing along it.
    void rainbow(Ctx &c)
    {
        static float phase = 0;
        phase = fx::frac(phase + c.dt * (0.02f + c.speed * 0.5f));
        for (int i = 0; i < c.n; i++)
            c.leds[i] = CHSV(c.hue + (uint8_t)(fx::frac(phase - (float)i / c.n) * 255), 255, 255);
    }

    // A level meter, green to red, with a peak that falls back slowly.
    void level(Ctx &c)
    {
        static float peak = 0, held = 0;
        float lv = c.s.level * c.s.level; // squared: more movement than the dB scale gives
        if (lv >= peak)
        {
            peak = lv;
            held = 0;
        }
        else if ((held += c.dt) > 0.5f)
            peak = fmaxf(lv, peak - c.dt * 0.5f);

        float len = lv * span(c), top = peak * span(c);
        for (int i = 0; i < c.n; i++)
        {
            float d = dist(c, i);
            CRGB col = CHSV(c.hue + 96 - (uint8_t)(d / span(c) * 96), 255, v8(len - d + 0.5f));
            float p = 1 - fabsf(d - top);
            if (peak > 0.02f && p > 0)
                col |= CRGB(v8(p), v8(p), v8(p));
            c.leds[i] = col;
        }
    }

    // The spectrum: bass at the start (or the centre), treble at the end.
    // Colour span: how far round the colour wheel it goes.
    void spectrum(Ctx &c)
    {
        for (int i = 0; i < c.n; i++)
        {
            float x = dist(c, i) / span(c) * (NUM_BANDS - 1);
            int b = min((int)x, NUM_BANDS - 2);
            float v = c.s.bands[b] + (c.s.bands[b + 1] - c.s.bands[b]) * (x - b);
            c.leds[i] = CHSV(c.hue + (uint8_t)(x / (NUM_BANDS - 1) * c.spread * 255), 255, v8(v * v));
        }
    }

    // The whole strip flashes on each beat and glows faintly with the music
    // in between.
    void beatFlash(Ctx &c)
    {
        static Flash flash;
        static uint8_t step = 0, hue = 0;
        if (c.first)
        {
            flash = Flash{};
            hue = c.hue;
        }
        if (c.beat)
        {
            flash.fire(0.4f + 0.6f * c.a.beatStrength);
            hue = nextHue(c, step);
        }
        flash.step(c, 0.02f);

        float v = fmaxf(flash.v, 0.15f * c.s.level);
        for (int i = 0; i < c.n; i++)
        {
            float x = dist(c, i) / span(c);
            c.leds[i] = CHSV(hue, 255, v8(c.mirror ? v * (1 - 0.6f * x * x) : v));
        }
    }

    // Each beat drops a ripple that runs outward; hits sparkle (Sparkles:
    // how many).
    void ripples(Ctx &c)
    {
        struct Ripple
        {
            float pos, age, strength;
            uint8_t hue;
        };
        static Ripple ripple[8];
        static uint8_t next = 0;
        if (c.first)
            for (Ripple &r : ripple)
                r.strength = 0;

        nscale8(c.leds, c.n, v8(c.keep)); // trails
        if (c.beat)
        {
            Ripple &r = ripple[next++ % 8];
            r.pos = c.mirror ? (c.n - 1) * 0.5f : random16(c.n);
            r.age = 0;
            r.strength = 0.5f + 0.5f * c.a.beatStrength;
            r.hue = c.hue + (uint8_t)((c.a.centroid * 160 + random8(48)) * c.spread);
        }

        float perSec = 10 + c.speed * 70; // LEDs
        float reach = c.n * 0.5f;
        for (Ripple &r : ripple)
        {
            if (r.strength <= 0)
                continue;
            r.age += c.dt;
            float radius = r.age * perSec;
            float b = r.strength * (1 - radius / reach);
            if (b <= 0)
            {
                r.strength = 0;
                continue;
            }
            for (int i = 0; i < c.n; i++)
            {
                float w = b * fx::bump(fabsf(i - r.pos), radius, 1.2f);
                if (w > 0.01f)
                    c.leds[i] |= CRGB(CHSV(r.hue, 230, v8(w)));
            }
        }

        if (c.hit)
            for (int k = (int)(c.amount * 6 + 0.5f); k > 0; k--)
                c.leds[random16(c.n)] |= CRGB(CHSV(c.hue + 128, 80, 200 + random8(56)));
    }

    // The sound scrolls along the strip: bass, mid and treble each in their
    // own colour (red, green and blue at colour 0), mixing where they meet.
    void flow(Ctx &c)
    {
        static CRGB trail[MAX_LEDS];
        static float moved = 0;
        if (c.first)
        {
            fill_solid(trail, MAX_LEDS, CRGB::Black);
            moved = 0;
        }

        // As heard, not smoothed: the trail already shows the past. Cubed, so
        // only what stands out shows and the colours don't wash out to white.
        auto pop = [](float v)
        { return v8(v * v * v); };
        CRGB now = CRGB(CHSV(c.hue, 255, pop(c.a.bass))) +
                   CRGB(CHSV(c.hue + 85, 255, pop(c.a.mid))) +
                   CRGB(CHSV(c.hue + 170, 255, pop(c.a.treble)));
        now.nscale8_video(v8(0.2f + 0.8f * c.a.level));

        int len = (int)ceilf(span(c));
        moved += c.dt * (4 + c.speed * 116); // LEDs a second
        int steps = min((int)moved, len);
        moved -= floorf(moved);
        if (steps > 0)
        {
            memmove(trail + steps, trail, (len - steps) * sizeof(CRGB));
            fill_solid(trail, steps, now);
        }
        trail[0] = now;

        for (int i = 0; i < c.n; i++)
            c.leds[i] = trail[min((int)dist(c, i), len - 1)];
    }

    // The whole strip breathes with the bass; the colour drifts with how
    // bright or dull the sound is.
    void glow(Ctx &c)
    {
        static float drift = 0;
        drift += (c.a.centroid * 96 - drift) * (1 - expf(-c.dt / 1.0f));

        float v = c.s.bass * c.s.bass;
        for (int i = 0; i < c.n; i++)
        {
            float x = dist(c, i) / span(c);
            c.leds[i] = CHSV(c.hue + (uint8_t)drift + (uint8_t)(x * 24), 255, v8(c.mirror ? v * (1 - 0.6f * x * x) : v));
        }
    }

    // Kicks flash the whole strip; hits flash every other LED, alternating
    // (Hit flashes: how bright). Colour change 0 flashes white.
    void strobe(Ctx &c)
    {
        static Flash kick, hit;
        static uint8_t step = 0, kickHue = 0, hitHue = 0, odd = 0;
        if (c.first)
            kick = hit = Flash{};
        if (c.beat)
        {
            kick.fire(0.6f + 0.4f * c.a.beatStrength);
            kickHue = nextHue(c, step);
        }
        if (c.hit && c.amount > 0)
        {
            hit.fire(c.amount * (0.5f + 0.5f * c.a.hitStrength));
            hitHue = nextHue(c, step);
            odd ^= 1;
        }
        kick.step(c, 0.03f);
        hit.step(c, 0.015f);

        uint8_t sat = v8(c.spread * 2); // white at 0, full colour from half way
        for (int i = 0; i < c.n; i++)
        {
            bool h = (i & 1) == odd && hit.v > kick.v;
            c.leds[i] = CHSV(h ? hitHue : kickHue, sat, v8(h ? hit.v : kick.v));
        }
    }

    // One colour on the whole strip, cut hard to another on every kick. The
    // brightness follows the music as it is; hits sparkle white over it
    // (Hit sparkles: how many).
    void beatCut(Ctx &c)
    {
        static Flash punch, spark;
        static uint8_t step = 0, hue = 0;
        if (c.first)
        {
            punch = spark = Flash{};
            hue = c.hue;
        }
        if (c.beat)
        {
            punch.fire(1);
            hue = nextHue(c, step);
        }
        if (c.hit && c.amount > 0)
            spark.fire(0.6f + 0.4f * c.a.hitStrength);
        punch.step(c, 0.02f);
        spark.step(c, 0.01f);

        CRGB col = CHSV(hue, 255, v8(fmaxf(punch.v, c.a.level * (0.15f + 0.45f * c.a.level))));
        CRGB white(v8(spark.v), v8(spark.v), v8(spark.v));
        for (int i = 0; i < c.n; i++)
        {
            c.leds[i] = col;
            if (fx::hashf(c.a.hits, i) < c.amount * 0.35f) // a different set of LEDs every hit
                c.leds[i] |= white;
        }
    }

    // The strip in blocks (Segments: 2 to 16 of them): every kick lights
    // another block in a new colour, every hit a block in white.
    void segments(Ctx &c)
    {
        constexpr int MAX = 16;
        static float e[MAX];
        static uint8_t hue[MAX];
        static bool white[MAX];
        static uint8_t step = 0;
        static int last = 0;
        int count = 2 + (int)(c.amount * (MAX - 2) + 0.5f);
        if (c.first)
            for (float &x : e)
                x = 0;
        for (float &x : e)
            x *= c.keep;

        if (c.beat)
        {
            int k = random8(count - 1); // never the same block twice in a row
            if (k >= last)
                k++;
            last = k;
            e[k] = 0.6f + 0.4f * c.a.beatStrength;
            hue[k] = nextHue(c, step);
            white[k] = false;
        }
        if (c.hit)
        {
            int k = random8(count);
            if (e[k] < 0.3f)
            {
                e[k] = 0.4f + 0.4f * c.a.hitStrength;
                white[k] = true;
            }
        }

        for (int i = 0; i < c.n; i++)
        {
            int k = min((int)(dist(c, i) / span(c) * count), count - 1);
            c.leds[i] = CHSV(hue[k], white[k] ? 0 : 255, v8(e[k]));
        }
    }

    // The spectrum as hits: 8 zones, bass to treble, each flashing when its
    // part of the sound jumps (Sensitivity: how small a jump still flashes).
    void bandHits(Ctx &c)
    {
        constexpr int ZONES = 8;
        static_assert(NUM_BANDS == 2 * ZONES, "two bands a zone");
        static float e[ZONES];
        if (c.first)
            for (float &x : e)
                x = 0;

        float need = 0.7f - 0.65f * c.amount;
        for (int z = 0; z < ZONES; z++)
        {
            float f = fmaxf(c.a.flux[2 * z], c.a.flux[2 * z + 1]);
            e[z] *= c.keep;
            if (f > need)
                e[z] = fmaxf(e[z], 0.5f + 0.5f * f);
        }
        for (int i = 0; i < c.n; i++)
        {
            int z = min((int)(dist(c, i) / span(c) * ZONES), ZONES - 1);
            c.leds[i] = CHSV(c.hue + (uint8_t)(z * c.spread * 255 / (ZONES - 1)), 255, v8(e[z]));
        }
    }

    // Every kick fires a comet along the strip (both ways from the centre
    // when mirrored); every hit throws white sparks (Sparks: how many). Fade
    // sets the tails.
    void comets(Ctx &c)
    {
        struct Comet
        {
            float pos, vel, v, decay; // decay: brightness lost a second
            uint8_t hue, sat;
        };
        constexpr int MAX = 24;
        static Comet comet[MAX];
        static uint8_t next = 0, step = 0;
        if (c.first)
            for (Comet &m : comet)
                m.v = 0;
        nscale8(c.leds, c.n, v8(c.keep)); // tails

        auto fire = [](const Comet &m)
        { comet[next++ % MAX] = m; };
        float perSec = 30 + c.speed * 220; // LEDs
        if (c.beat)
        {
            float v = 0.6f + 0.4f * c.a.beatStrength, sp = perSec * (0.8f + 0.4f * c.a.beatStrength);
            uint8_t hue = nextHue(c, step);
            if (c.mirror)
            {
                fire({c.n * 0.5f, sp, v, 0, hue, 255});
                fire({c.n * 0.5f - 1, -sp, v, 0, hue, 255});
            }
            else
                fire({0, sp, v, 0, hue, 255});
        }
        if (c.hit)
            for (int k = (int)(c.amount * 3 + 0.5f); k > 0; k--)
            {
                float sp = perSec * (1.2f + random8(100) / 100.0f) * (random8(2) ? 1 : -1);
                fire({(float)random16(c.n), sp, 0.4f + 0.4f * c.a.hitStrength, 5, 0, 0});
            }

        for (Comet &m : comet)
        {
            if (m.v <= 0)
                continue;
            float from = m.pos;
            m.pos += m.vel * c.dt;
            m.v -= m.decay * c.dt;
            if (m.pos < -1 || m.pos > c.n)
            {
                m.v = 0;
                continue;
            }
            // Every LED it passed this frame, so fast ones leave no gaps.
            int lo = (int)floorf(fminf(from, m.pos)), hi = (int)floorf(fmaxf(from, m.pos));
            for (int i = max(lo, 0); i <= min(hi, c.n - 1); i++)
                c.leds[i] |= CRGB(CHSV(m.hue, m.sat, v8(m.v)));
        }
    }

    // Bursts of coloured dots: a big one on every kick, a small one on every
    // hit, a few with the music in between (Amount: how many).
    void confetti(Ctx &c)
    {
        static uint8_t step = 0, hue = 0;
        if (c.first)
            hue = c.hue;
        nscale8(c.leds, c.n, v8(c.keep));

        int dots = 0;
        if (c.beat)
        {
            dots += (int)(c.n * (0.08f + 0.3f * c.amount));
            hue = nextHue(c, step);
        }
        if (c.hit)
            dots += (int)(c.n * (0.02f + 0.08f * c.amount));
        if (random8() < v8(c.a.level * c.a.level * c.amount * 0.5f))
            dots++;
        for (int k = 0; k < dots; k++)
            c.leds[random16(c.n)] = CHSV(hue + random8(1 + v8(c.spread * 0.5f)), 255, 255);
    }


    // ---- Bands: bass, mids and treble each do something of their own.

    // The three layers, each drawn over what's there. x runs 0 at the
    // centre to 1 at the ends.
    float fromCentre(int i, int n) { return fabsf(i + 0.5f - n * 0.5f) / (n * 0.5f); }

    // The bass: a glow from the centre, wider and brighter as it gets louder,
    // and pushed out to the ends by a kick.
    void bassGlow(const Ctx &c, CRGB *leds, int n, float kick)
    {
        float b = lift(c.a.att[BASS]);
        float width = 0.12f + 0.6f * b + 0.4f * kick;
        float v = fmaxf(b * b, kick);
        for (int i = 0; i < n; i++)
        {
            float x = fromCentre(i, n);
            float w = fx::smooth(width, width * 0.4f, x);
            if (w > 0)
                leds[i] += CHSV(c.hue, 255, v8(v * w));
        }
    }

    // The mids: slow waves drifting along, as bright as the mids are loud.
    void midWaves(const Ctx &c, CRGB *leds, int n, float drift)
    {
        float m = lift(c.a.att[MID]);
        uint8_t hue = c.hue + (uint8_t)(c.spread * 85);
        for (int i = 0; i < n; i++)
        {
            float w = fx::wave((float)i / n * 2.5f + drift);
            leds[i] += CHSV(hue, 230, v8(m * m * w * w * 0.8f));
        }
    }

    // The treble: sparkles, more as it gets louder than usual (Sparkles: how
    // many), and a burst on every hit. Each fades with Fade.
    void trebleSparks(const Ctx &c, CRGB *leds, float *spark, int n)
    {
        float over = fx::clamp01((c.a.rel[TREBLE] - 1.1f) * 1.5f);
        float perSec = c.amount * n * (0.5f + 6 * over);
        int count = (int)(perSec * c.dt) + (random16() < (uint16_t)(fx::frac(perSec * c.dt) * 65535) ? 1 : 0);
        if (c.hit)
            count += 1 + (int)(c.amount * n * 0.15f * (0.5f + c.a.hitStrength));
        for (int i = 0; i < n; i++)
            spark[i] *= c.keep;
        while (count-- > 0)
            spark[random16(n)] = 0.6f + 0.4f * random8() / 255;
        uint8_t hue = c.hue + (uint8_t)(c.spread * 170);
        for (int i = 0; i < n; i++)
            if (spark[i] > 0.02f)
                leds[i] += CHSV(hue, 110, v8(spark[i]));
    }

    // All three on one strip (Sparkles: how many). Colour change: how far
    // apart the three colours are.
    void layers(Ctx &c)
    {
        static float spark[MAX_LEDS], drift = 0;
        static Flash kick;
        if (c.first)
        {
            memset(spark, 0, sizeof(spark));
            kick = Flash{};
        }
        if (c.beat)
            kick.fire(0.3f + 0.4f * c.a.beatStrength);
        kick.step(c, 0.02f);
        drift += c.dt * (0.03f + 0.5f * c.speed) * (0.5f + lift(c.a.att[MID]));

        fill_solid(c.leds, c.n, CRGB::Black);
        bassGlow(c, c.leds, c.n, kick.v);
        midWaves(c, c.leds, c.n, drift);
        trebleSparks(c, c.leds, spark, c.n);
    }

    // The lower shelf has the bass, the upper one the mids and treble.
    void split(Ctx &c)
    {
        static float spark[MAX_LEDS], drift = 0;
        static Flash kick;
        if (c.first)
        {
            memset(spark, 0, sizeof(spark));
            kick = Flash{};
        }
        if (c.beat)
            kick.fire(0.4f + 0.6f * c.a.beatStrength);
        kick.step(c, 0.03f);
        drift += c.dt * (0.03f + 0.5f * c.speed) * (0.5f + lift(c.a.att[MID]));

        fill_solid(c.leds, c.n, CRGB::Black);
        bassGlow(c, c.leds, c.n, kick.v);
        int n = min(c.nUpper, MAX_LEDS);
        fill_solid(c.upper, n, CRGB::Black);
        midWaves(c, c.upper, n, drift);
        trebleSparks(c, c.upper, spark, n);
    }

    // A drum kit: kicks fill the strip from the centre, snares and claps
    // (the 0.9 to 3.5 kHz bands jumping) light a block somewhere, hi-hats
    // (above 5 kHz) tick single LEDs white. Sensitivity: how small a jump
    // still counts. Colour change: how far the snare's colour is from the kick's.
    void drums(Ctx &c)
    {
        static Flash kick, snare;
        static float tick[MAX_LEDS];
        static int block = 0;
        static bool snareArmed = true, hatArmed = true;
        if (c.first)
        {
            kick = snare = Flash{};
            memset(tick, 0, sizeof(tick));
        }

        float need = 0.75f - 0.6f * c.amount;
        float s = 0, h = 0;
        for (int b = 9; b <= 12; b++)
            s = fmaxf(s, c.a.flux[b]);
        for (int b = 14; b < NUM_BANDS; b++)
            h = fmaxf(h, c.a.flux[b]);

        if (c.beat)
            kick.fire(0.5f + 0.5f * c.a.beatStrength);
        if (snareArmed && s > need)
        {
            snare.fire(0.5f + 0.5f * s);
            block = random8(4);
            snareArmed = false;
        }
        else if (s < need * 0.5f)
            snareArmed = true;
        for (int i = 0; i < c.n; i++)
            tick[i] *= c.keep;
        if (hatArmed && h > need)
        {
            for (int k = 1 + c.n / 30; k > 0; k--)
                tick[random16(c.n)] = 0.5f + 0.5f * h;
            hatArmed = false;
        }
        else if (h < need * 0.5f)
            hatArmed = true;
        kick.step(c, 0.03f);
        snare.step(c, 0.02f);

        // The kick spreads from the centre as it fades; the snare takes a
        // quarter of the strip; the hats are on top.
        uint8_t snareHue = c.hue + (uint8_t)(c.spread * 128);
        int quarter = c.n / 4;
        for (int i = 0; i < c.n; i++)
        {
            float x = fromCentre(i, c.n);
            CRGB col = CHSV(c.hue, 255, v8(kick.v * fx::smooth(1.0f, 0.6f, x - (1 - kick.v))));
            if (i / max(quarter, 1) == block)
                col += CHSV(snareHue, 200, v8(snare.v));
            if (tick[i] > 0.02f)
                col += CRGB(v8(tick[i]), v8(tick[i]), v8(tick[i]));
            c.leds[i] = col;
        }
    }

    // Bass grows from the start of the strip, treble from the end, the mids
    // glow where they meet: the balance moves with the sound.
    void ends(Ctx &c)
    {
        static float bass = 0, treble = 0, mid = 0;
        float follow = 1 - c.keep;
        bass += (lift(c.a.att[BASS]) - bass) * fmaxf(follow, c.beat ? 0.6f : 0);
        treble += (lift(c.a.att[TREBLE]) - treble) * follow;
        mid += (lift(c.a.att[MID]) - mid) * follow;

        float bassTo = 0.5f * bass * c.n, trebleFrom = c.n - 0.5f * treble * c.n;
        uint8_t trebleHue = c.hue + (uint8_t)(c.spread * 160);
        uint8_t midHue = c.hue + (uint8_t)(c.spread * 80);
        float meet = (bassTo + trebleFrom) * 0.5f;
        for (int i = 0; i < c.n; i++)
        {
            float x = i + 0.5f;
            CRGB col = CRGB::Black;
            if (x < bassTo)
                col += CHSV(c.hue, 255, v8(fx::clamp01(bassTo - x) * (0.3f + 0.7f * bass)));
            if (x > trebleFrom)
                col += CHSV(trebleHue, 255, v8(fx::clamp01(x - trebleFrom) * (0.3f + 0.7f * treble)));
            col += CHSV(midHue, 255, v8(mid * mid * fx::bump(x, meet, c.n * 0.12f)));
            c.leds[i] = col;
        }
    }

    constexpr uint8_t bit(Look l) { return 1 << l; }

    struct EffectDef
    {
        const char *id, *name;
        const char *category; // how lively: Mellow, Lively or Flashy; or Bands
        void (*render)(Ctx &);
        uint8_t uses;                  // looks, besides Amount and Colour change:
        const char *amount, *spread; // their labels, or nullptr when not used
        bool both = false;           // draws the upper strip too
    };

    const EffectDef EFFECTS[effects::COUNT] = {
        {"rainbow", "Rainbow (no audio)", "Mellow", rainbow, bit(HUE) | bit(SPEED), nullptr, nullptr},
        {"level", "Level meter", "Mellow", level, bit(HUE) | bit(FADE) | bit(MIRROR) | bit(RANGE), nullptr, nullptr},
        {"spectrum", "Spectrum", "Mellow", spectrum, bit(HUE) | bit(FADE) | bit(MIRROR) | bit(RANGE), nullptr, "Colour span"},
        {"beatflash", "Beat flash", "Lively", beatFlash, bit(HUE) | bit(FADE) | bit(MIRROR), nullptr, "Colour change"},
        {"ripples", "Ripples", "Lively", ripples, bit(HUE) | bit(SPEED) | bit(FADE) | bit(MIRROR), "Sparkles", "Colour change"},
        {"flow", "Flow", "Mellow", flow, bit(HUE) | bit(SPEED) | bit(MIRROR) | bit(RANGE), nullptr, nullptr},
        {"glow", "Bass glow", "Mellow", glow, bit(HUE) | bit(FADE) | bit(MIRROR) | bit(RANGE), nullptr, nullptr},
        {"strobe", "Strobe", "Flashy", strobe, bit(HUE) | bit(FADE), "Hit flashes", "Colour change (0 = white)"},
        {"beatcut", "Beat cut", "Flashy", beatCut, bit(HUE) | bit(FADE) | bit(RANGE), "Hit sparkles", "Colour change"},
        {"segments", "Segments", "Lively", segments, bit(HUE) | bit(FADE) | bit(MIRROR), "Segments", "Colour change"},
        {"bandhits", "Band hits", "Flashy", bandHits, bit(HUE) | bit(FADE) | bit(MIRROR), "Sensitivity", "Colour span"},
        {"comets", "Comets", "Lively", comets, bit(HUE) | bit(SPEED) | bit(FADE) | bit(MIRROR), "Sparks", "Colour change"},
        {"confetti", "Confetti", "Lively", confetti, bit(HUE) | bit(FADE) | bit(RANGE), "Amount", "Colour change"},
        {"layers", "Layers", "Bands", layers, bit(HUE) | bit(SPEED) | bit(FADE), "Sparkles", "Colour change"},
        {"drums", "Drums", "Bands", drums, bit(HUE) | bit(FADE), "Sensitivity", "Colour change"},
        {"split", "Shelf split", "Bands", split, bit(HUE) | bit(SPEED) | bit(FADE), "Sparkles", "Colour change", true},
        {"ends", "Bass vs treble", "Bands", ends, bit(HUE) | bit(FADE), nullptr, "Colour change"},
    };
}

namespace effects
{
    const char *id(uint8_t effect) { return EFFECTS[effect].id; }
    const char *name(uint8_t effect) { return EFFECTS[effect].name; }
    const char *category(uint8_t effect) { return EFFECTS[effect].category; }

    bool uses(uint8_t effect, Look l)
    {
        const EffectDef &e = EFFECTS[effect];
        return l == AMOUNT ? e.amount != nullptr : l == SPREAD ? e.spread != nullptr : (e.uses & bit(l)) != 0;
    }

    const char *label(uint8_t effect, Look l)
    {
        const EffectDef &e = EFFECTS[effect];
        return l == AMOUNT && e.amount ? e.amount : l == SPREAD && e.spread ? e.spread : LOOKS[l].label;
    }

    bool render(CRGB *leds, uint16_t n, CRGB *upper, uint16_t nUpper, const audio::Features &a, uint32_t now)
    {
        static uint32_t last = 0, lastBeats = 0, lastHits = 0;
        static int lastPreset = -1;
        static Smoothed s = {};

        float dt = last ? fminf((now - last) / 1000.0f, 0.1f) : 0.01f;
        last = now;

        float fade = get(FADE) / 255.0f;
        float keep = expf(-dt / (0.03f + 1.5f * fade * fade));
        auto follow = [keep](float &v, float target)
        { v = fmaxf(target, v * keep); };
        follow(s.level, a.level);
        follow(s.bass, a.bass);
        follow(s.mid, a.mid);
        follow(s.treble, a.treble);
        for (int b = 0; b < NUM_BANDS; b++)
            follow(s.bands[b], a.bands[b]);

        int p = preset();
        bool running = lastPreset >= 0;
        Ctx c{leds, min(n, MAX_LEDS), a, s,
              running && a.beats != lastBeats,
              running && a.hits != lastHits,
              dt, keep,
              (uint8_t)get(HUE),
              get(SPEED) / 255.0f,
              get(MIRROR) != 0,
              get(AMOUNT) / 255.0f,
              get(SPREAD) / 255.0f,
              p != lastPreset,
              upper, nUpper};
        lastBeats = a.beats;
        lastHits = a.hits;
        lastPreset = p;

        const EffectDef &e = EFFECTS[presets::LIST[p].effect];
        if (c.first)
        {
            fill_solid(leds, n, CRGB::Black);
            fill_solid(upper, nUpper, CRGB::Black);
        }
        e.render(c);
        return e.both;
    }
}
