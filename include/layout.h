#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>

enum class Side : uint8_t { Bottom, Right, Top, Left };
enum class Corner : uint8_t { BottomLeft, BottomRight, TopRight, TopLeft }; // counter-clockwise order
enum class Dir : uint8_t { CW, CCW };                                       // seen from the front

struct SideSpec
{
    Side side;
    uint16_t count;
};

// Where an LED sits on the painting's border: 0..255, origin top-left, y down.
struct LedPos
{
    Side side;
    uint8_t x, y;
};

namespace layout
{
    void begin();
    const LedPos &pos(uint16_t i);

    // The strip split into two halves that both start at the middle of the
    // bottom edge and climb opposite sides; half 0 runs in wiring direction.
    uint16_t halfLength();
    uint16_t half(uint8_t which, uint16_t i);

    // Painting width / height, from the LED counts (they are evenly spaced).
    float aspect();

    void toJson(JsonObject out);
}
