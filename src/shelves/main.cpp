#if 1 
#include <Arduino.h>

const int MIC_PIN = 34;

void setup() {
    // Serial.begin(115200);
    Serial.begin(460800);
    
    analogReadResolution(12);
    analogSetPinAttenuation(MIC_PIN, ADC_11db);
}

void loop() {
    int sample = analogRead(MIC_PIN);
    Serial.println(sample);
    delayMicroseconds(500);
}



#else 


#include <Arduino.h>
#include <FastLED.h>

#include "config.h"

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
    // Called RENDER_FPS times a second, with now = millis(). Brightness is
    // applied afterwards, so colours here can use the full 0..255.
    void render(uint32_t now)
    {
        // A rainbow along each strip, flowing away from its first LED. Hue
        // runs 0..255 round the colour wheel and wraps, so it goes round once
        // every 256 * 40 ms = 10 seconds: change the 40 to change the speed.
        uint8_t hue = now / 40;
        for (uint16_t i = 0; i < LOWER_LEDS; i++)
            lower[i] = CHSV(hue - i * 256 / LOWER_LEDS, 255, 255);
        for (uint16_t i = 0; i < UPPER_LEDS; i++)
            upper[i] = CHSV(hue - i * 256 / UPPER_LEDS, 255, 255);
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

#endif