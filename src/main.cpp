#include <Arduino.h>
#include <ArduinoOTA.h>
#include <ESPmDNS.h>
#include <FastLED.h>
#include <WiFi.h>

#include "api.h"
#include "config.h"
#include "device_state.h"
#include "effects.h"
#include "layout.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "Copy include/secrets.example.h to include/secrets.h and fill in your WiFi details"
#endif

CRGB leds[NUM_LEDS];

namespace
{
    bool networkReady = false;

    void wifiBegin()
    {
        WiFi.mode(WIFI_STA);
        WiFi.setHostname(HOSTNAME);
        WiFi.setAutoReconnect(true);
        WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    }

    // Once we have an IP: OTA updates and mDNS (ledpainting.local).
    void networkLoop()
    {
        if (networkReady || !WiFi.isConnected())
            return;
        networkReady = true;
        ArduinoOTA.setHostname(HOSTNAME);
#ifdef OTA_PASSWORD
        ArduinoOTA.setPassword(OTA_PASSWORD);
#endif
        ArduinoOTA.begin(); // also starts mDNS
        MDNS.addService("http", "tcp", 80);
        Serial.printf("WiFi connected: http://%s  (http://%s.local)\n", WiFi.localIP().toString().c_str(), HOSTNAME);
    }

    void render(uint32_t now)
    {
        static int lastEffect = -1;
        static uint32_t lastFrame = 0;
        static uint8_t shownBrightness = 0;

        if (now - lastFrame < 1000 / RENDER_FPS)
            return;
        uint32_t dt = now - lastFrame;
        lastFrame = now;

        DeviceState s = state::snapshot();
        if (s.streaming && api::streamActive(now))
            api::copyStream(leds, NUM_LEDS);
        else
        {
            RenderCtx ctx{leds, NUM_LEDS, now, s.params[s.effect], s.color, s.effect != lastEffect};
            if (ctx.first)
                fill_solid(leds, NUM_LEDS, CRGB::Black);
            EFFECTS[s.effect].render(ctx);
            lastEffect = s.effect;
        }

        // Ease brightness towards the target so power and slider changes fade.
        int target = s.on ? s.brightness : 0;
        int step = max<int>(1, 255 * dt / FADE_MS);
        int b = shownBrightness;
        b = b < target ? min(b + step, target) : max(b - step, target);
        shownBrightness = b;

        FastLED.setBrightness(shownBrightness);
        FastLED.show();
        api::loop(leds, NUM_LEDS, now);
    }
}

void setup()
{
    Serial.begin(115200);
    Serial.println("\n" DEVICE_NAME " " FW_VERSION);

    layout::begin();
    state::begin();

    FastLED.addLeds<LED_CHIPSET, LED_PIN, LED_COLOR_ORDER>(leds, NUM_LEDS).setCorrection(TypicalLEDStrip);
    if (LED_MAX_MILLIAMPS > 0)
        FastLED.setMaxPowerInVoltsAndMilliamps(5, LED_MAX_MILLIAMPS);
    FastLED.setBrightness(0);
    FastLED.clear(true);

    // LEDs keep running without WiFi; the connection is retried in the background.
    wifiBegin();
    api::begin();
}

void loop()
{
    uint32_t now = millis();
    render(now);
    networkLoop();
    if (networkReady)
        ArduinoOTA.handle();
    state::loop(now);
}
