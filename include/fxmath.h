#pragma once

#include <FastLED.h>
#include <math.h>

// Float colour maths for effects written as a function of an LED's place and
// the time: the story and most of the effects. The app's mock device has a
// JavaScript copy in tools/mock-device/fxmath.mjs: change both together.

namespace fx
{
    constexpr float TAU = 6.2831853f;

    struct Col
    {
        float r, g, b; // 0..255, may overshoot: clamped on output
    };
    inline Col operator+(Col a, Col b) { return {a.r + b.r, a.g + b.g, a.b + b.b}; }
    inline Col operator*(Col a, float k) { return {a.r * k, a.g * k, a.b * k}; }
    inline Col mix(Col a, Col b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }

    inline float clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
    inline float smooth(float e0, float e1, float x)
    {
        float t = clamp01((x - e0) / (e1 - e0));
        return t * t * (3 - 2 * t);
    }
    inline float bump(float x, float centre, float width)
    {
        float d = (x - centre) / width;
        return expf(-d * d);
    }
    inline float frac(float x) { return x - floorf(x); }
    inline float wave(float x) { return 0.5f + 0.5f * sinf(x * TAU); } // 0..1, period 1

    // Evenly spaced colour stops, t in 0..1.
    inline Col ramp(const Col *stops, int n, float t)
    {
        float x = clamp01(t) * (n - 1);
        int i = min((int)x, n - 2);
        return mix(stops[i], stops[i + 1], x - i);
    }

    // Fully saturated colour, h in 0..1 round the wheel from red.
    inline Col spectrum(float h)
    {
        h = frac(h) * 6;
        auto ch = [h](float n)
        {
            float k = fmodf(n + h, 6);
            return 255 * (1 - fmaxf(0, fminf(fminf(k, 4 - k), 1)));
        };
        return {ch(5), ch(3), ch(1)};
    }

    inline uint32_t hash(uint32_t x)
    {
        x ^= x >> 16;
        x *= 0x7feb352du;
        x ^= x >> 15;
        x *= 0x846ca68bu;
        x ^= x >> 16;
        return x;
    }
    // Random 0..1 for (seed, i), the same every time.
    inline float hashf(uint32_t seed, int32_t i) { return (hash((uint32_t)i * 0x9e3779b1u ^ seed) >> 8) / 16777216.0f; }
    // Smooth random wandering 0..1, a new value every unit of x. Repeats every
    // 1024 units, so a time-driven x can wrap round without a jump (travel()).
    inline float noise(float x, uint32_t seed)
    {
        float fl = floorf(x);
        int32_t i = (int32_t)fl;
        float f = x - fl;
        f = f * f * (3 - 2 * f);
        float a = hashf(seed, i & 1023);
        return a + (hashf(seed, (i + 1) & 1023) - a) * f;
    }

    // Time, without losing precision: in float, millis() runs out of digits
    // after a few days and animations start to stutter. So times are ms in
    // double (millis(), or an effect's own clock), turned into small floats
    // once a frame for the per-LED maths.

    // Where something repeating `hz` times a second is at time `ms`, 0..1.
    inline float phase(double ms, float hz)
    {
        double x = ms * hz / 1000.0;
        return (float)(x - floor(x));
    }
    // How far something moving `perSec` a second has got by `ms`, wrapped to noise()'s period.
    inline float travel(double ms, float perSec)
    {
        double x = ms * perSec / 1000.0;
        return (float)(x - 1024.0 * floor(x / 1024.0));
    }

    inline uint8_t channel(float v) { return v <= 0 ? 0 : v >= 255 ? 255 : (uint8_t)(v + 0.5f); }
    inline CRGB rgb(Col c) { return CRGB(channel(c.r), channel(c.g), channel(c.b)); }
    inline Col toCol(CRGB c) { return {(float)c.r, (float)c.g, (float)c.b}; }
}
