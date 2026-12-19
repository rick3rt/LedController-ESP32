#pragma once

#include <stdint.h>

// The app's way in: a WebSocket and a few HTTP routes, no web page. The app
// runs elsewhere (LedController-App). See "LED Shelves" in PROTOCOL.md.
namespace api
{
    void begin();
    // From the network task (core 0): sends what the microphone hears to
    // the apps that asked for it.
    void loop(uint32_t now);
}
