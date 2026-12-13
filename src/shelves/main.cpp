#include <Arduino.h>
#include <ESPmDNS.h>
#include <FastLED.h>
#include <WiFi.h>

#include "api.h"
#include "audio.h"
#include "config.h"
#include "effects.h"
#include "settings.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "Copy include/common/secrets.example.h to include/common/secrets.h and fill in your WiFi details"
#endif

// The shelves: LED strips that follow the music from a microphone. The
// effects are in effects.cpp, the sound analysis in analyzer.cpp; the app
// changes the settings through api.cpp.

CRGB leds[NUM_LEDS];

// The two strips, as views into leds.
CRGBSet lower(leds, LOWER_LEDS);
CRGBSet upper(leds + LOWER_LEDS, UPPER_LEDS);

namespace
{
    // Once connected: mDNS, so the app finds it at ledshelves.local.
    void networkLoop()
    {
        static bool ready = false;
        if (ready || !WiFi.isConnected())
            return;
        ready = true;
        if (MDNS.begin(HOSTNAME))
            MDNS.addService("http", "tcp", 80);
        Serial.printf("WiFi connected: http://%s  (http://%s.local)\n", WiFi.localIP().toString().c_str(), HOSTNAME);
    }

    void render(uint32_t now)
    {
        // The effects draw the lower strip; the upper one gets a copy,
        // stretched if it has a different length.
        effects::render(leds, LOWER_LEDS, audio::read(), now);
        for (uint16_t i = 0; i < UPPER_LEDS; i++)
            upper[i] = lower[(uint32_t)i * LOWER_LEDS / (UPPER_LEDS ? UPPER_LEDS : 1)];

        // Off keeps the effects running in the dark, so on picks up the beat.
        FastLED.setBrightness(settings::get(settings::ON) ? settings::get(settings::BRIGHTNESS) : 0);
        FastLED.show();
    }
}

void setup()
{
    Serial.begin(115200);
    Serial.println("\n" DEVICE_NAME " " FW_VERSION);

    settings::begin();

#if LOWER_PIN == UPPER_PIN
    FastLED.addLeds<LED_CHIPSET, LOWER_PIN, LED_COLOR_ORDER>(leds, NUM_LEDS).setCorrection(TypicalLEDStrip);
#else
    FastLED.addLeds<LED_CHIPSET, LOWER_PIN, LED_COLOR_ORDER>(leds, 0, LOWER_LEDS).setCorrection(TypicalLEDStrip);
    if (UPPER_LEDS > 0)
        FastLED.addLeds<LED_CHIPSET, UPPER_PIN, LED_COLOR_ORDER>(leds, LOWER_LEDS, UPPER_LEDS).setCorrection(TypicalLEDStrip);
#endif
    if (LED_MAX_MILLIAMPS > 0)
        FastLED.setMaxPowerInVoltsAndMilliamps(5, LED_MAX_MILLIAMPS);
    FastLED.clear(true);

    audio::begin();

    // The LEDs keep running without WiFi; it reconnects in the background.
    WiFi.mode(WIFI_STA);
    WiFi.setHostname(HOSTNAME);
    WiFi.setAutoReconnect(true);
    WiFi.setSleep(false); // quicker answers to the app
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    api::begin();
}

void loop()
{
    static uint32_t lastFrame = 0;
    uint32_t now = millis();

    networkLoop();
    settings::loop(now);
    api::loop(now);

    if (now - lastFrame < 1000 / RENDER_FPS)
        return;
    lastFrame = now;
    render(now);
}
