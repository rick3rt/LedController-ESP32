#pragma once

#include <FastLED.h>

// HTTP + WebSocket API for the app. See PROTOCOL.md.
namespace api
{
    void begin();
    void broadcastState();

    // Called from the main loop with the latest rendered (pre-brightness) frame.
    void loop(const CRGB *leds, uint16_t n, uint32_t now);

    // Frames pushed by the app over the WebSocket (stream mode).
    bool streamActive(uint32_t now);
    void copyStream(CRGB *leds, uint16_t n);
}
