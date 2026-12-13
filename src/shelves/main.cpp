#include <Arduino.h>
#include <FastLED.h>

#include "config.h"
#include "fxmath.h"

// The shelves: two LED strips at different heights, no WiFi yet.
// Change render() to change what they show.

CRGB leds[NUM_LEDS];

// The two strips, as views into leds: lower[0] .. lower[LOWER_LEDS - 1], and
// the same for upper. They also take FastLED's fills, such as
// lower.fill_solid(CRGB::Red) or upper.fill_rainbow(0, 4).
CRGBSet lower(leds, LOWER_LEDS);
CRGBSet upper(leds + LOWER_LEDS, UPPER_LEDS);

namespace
{
    using namespace fx;

    // Called RENDER_FPS times a second, with now = millis(). Brightness is
    // applied afterwards, so colours here can use the full 0..255.
    void render(uint32_t now)
    {
        // Warm white on both shelves...
        lower.fill_solid(CRGB(255, 160, 70));
        upper.fill_solid(CRGB(255, 160, 70));

        // ...and an amber glow drifting to and fro along the upper one, once
        // every 20 seconds: an example of something that moves.
        float centre = wave(phase(now, 0.05f)); // 0..1 along the strip
        for (uint16_t i = 0; i < UPPER_LEDS; i++)
        {
            float x = (i + 0.5f) / UPPER_LEDS;
            upper[i] = rgb(mix(toCol(upper[i]), {255, 90, 20}, bump(x, centre, 0.15f)));
        }
    }
}

void setup()
{
    Serial.begin(115200);
    Serial.println("\n" DEVICE_NAME " " FW_VERSION);

#if LOWER_PIN == UPPER_PIN
    FastLED.addLeds<LED_CHIPSET, LOWER_PIN, LED_COLOR_ORDER>(leds, NUM_LEDS).setCorrection(TypicalLEDStrip);
#else
    FastLED.addLeds<LED_CHIPSET, LOWER_PIN, LED_COLOR_ORDER>(leds, 0, LOWER_LEDS).setCorrection(TypicalLEDStrip);
    FastLED.addLeds<LED_CHIPSET, UPPER_PIN, LED_COLOR_ORDER>(leds, LOWER_LEDS, UPPER_LEDS).setCorrection(TypicalLEDStrip);
#endif
    if (LED_MAX_MILLIAMPS > 0)
        FastLED.setMaxPowerInVoltsAndMilliamps(5, LED_MAX_MILLIAMPS);
    FastLED.setBrightness(BRIGHTNESS);
    FastLED.clear(true);
}

void loop()
{
    static uint32_t lastFrame = 0;
    uint32_t now = millis();
    if (now - lastFrame < 1000 / RENDER_FPS)
        return;
    lastFrame = now;

    render(now);
    FastLED.show();
}
