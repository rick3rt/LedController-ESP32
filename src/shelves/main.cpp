#include <Arduino.h>
#include <ESPmDNS.h>
#include <FastLED.h>
#include <WiFi.h>

#include "api.h"
#include "audio.h"
#include "config.h"
#include "effects.h"
#include "settings.h"
#include "stats.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "Copy include/common/secrets.example.h to include/common/secrets.h and fill in your WiFi details"
#endif

// The shelves: LED strips that follow the music from a microphone. The
// effects are in effects.cpp, the sound analysis in analyzer.cpp; the app
// changes the settings through api.cpp.
//
// The two cores split the work. Core 1 is the LEDs' alone (loop() here):
// FastLED's output to the strips hangs for 2 s at a time when another task
// with more priority shares its core. Core 0 has everything else: WiFi, the
// web server's task, networkTask below, and the sound analysis (audio.cpp),
// which has 51 ms of sound buffered when WiFi keeps it waiting.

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
        // stretched if it has a different length, unless the effect gives
        // it a part of its own.
        audio::Features a = audio::read();
        if (!effects::render(leds, LOWER_LEDS, leds + LOWER_LEDS, UPPER_LEDS, a, now))
            for (uint16_t i = 0; i < UPPER_LEDS; i++)
                upper[i] = lower[(uint32_t)i * LOWER_LEDS / (UPPER_LEDS ? UPPER_LEDS : 1)];

        // Quieter parts of the music dim it all, as far as the Dim setting
        // says. Off keeps the effects running in the dark, so on picks up the beat.
        static float dim = 1;
        float want = 1 - settings::get(settings::DIM) / 100.0f * a.quiet;
        dim += (want - dim) * (want < dim ? 0.02f : 0.1f); // eases down over ~0.5 s, back up quicker
        FastLED.setBrightness(settings::get(settings::ON) ? (uint8_t)(settings::get(settings::BRIGHTNESS) * dim + 0.5f) : 0);
        FastLED.show();
    }

    // Core 0: the app's API, saving settings to flash, mDNS.
    void networkTask(void *)
    {
        for (;;)
        {
            uint32_t now = millis();
            networkLoop();
            settings::loop(now);
            api::loop(now);
            vTaskDelay(pdMS_TO_TICKS(5));
        }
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
    xTaskCreatePinnedToCore(networkTask, "network", 6144, nullptr, 3, nullptr, 0);
}

// Core 1: the LEDs, RENDER_FPS times a second.
void loop()
{
    static TickType_t wake = xTaskGetTickCount();
    static uint32_t frames = 0, slowest = 0, countedAt = 0;

    uint32_t started = millis();
    render(started);
    frames++;
    slowest = max(slowest, millis() - started);
    if (started - countedAt >= 1000)
    {
        stats::fps = frames;
        stats::slowestMs = min(slowest, (uint32_t)UINT16_MAX);
        frames = slowest = 0;
        countedAt = started;
    }
    vTaskDelayUntil(&wake, pdMS_TO_TICKS(1000 / RENDER_FPS));
}
