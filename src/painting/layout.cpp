#include "layout.h"
#include "config.h"

namespace
{
    constexpr uint16_t sumSides()
    {
        uint16_t n = 0;
        for (const auto &s : LAYOUT_SIDES)
            n += s.count;
        return n;
    }
    static_assert(sumSides() == NUM_LEDS, "LAYOUT_SIDES must add up to NUM_LEDS");

    LedPos positions[NUM_LEDS];
    uint16_t bottomMiddle = 0;

    // Corner coordinates, indexed by Corner (counter-clockwise from bottom-left).
    const uint8_t CORNER_X[] = {0, 255, 255, 0};
    const uint8_t CORNER_Y[] = {255, 255, 0, 0};

    const char *sideName(Side s)
    {
        switch (s)
        {
        case Side::Bottom: return "bottom";
        case Side::Right: return "right";
        case Side::Top: return "top";
        default: return "left";
        }
    }

    const char *cornerName(Corner c)
    {
        switch (c)
        {
        case Corner::BottomLeft: return "bottom-left";
        case Corner::BottomRight: return "bottom-right";
        case Corner::TopRight: return "top-right";
        default: return "top-left";
        }
    }
}

namespace layout
{
    // Same algorithm as src/device/layout.ts in the app: LEDs sit in the
    // middle of equal segments along each side, so the corners stay dark.
    void begin()
    {
        uint8_t corner = (uint8_t)LAYOUT_START;
        uint16_t i = 0;
        for (const auto &s : LAYOUT_SIDES)
        {
            uint8_t next = (corner + (LAYOUT_DIR == Dir::CCW ? 1 : 3)) % 4;
            int x0 = CORNER_X[corner], y0 = CORNER_Y[corner];
            int x1 = CORNER_X[next], y1 = CORNER_Y[next];
            if (s.side == Side::Bottom)
                bottomMiddle = i + s.count / 2;
            for (uint16_t k = 0; k < s.count; k++, i++)
            {
                // t = (k + 0.5) / count, in fixed point
                int32_t t = ((2 * k + 1) * 256) / (2 * s.count);
                positions[i] = {s.side, (uint8_t)(x0 + (x1 - x0) * t / 256), (uint8_t)(y0 + (y1 - y0) * t / 256)};
            }
            corner = next;
        }
    }

    const LedPos &pos(uint16_t i) { return positions[i]; }

    uint16_t halfLength() { return NUM_LEDS / 2; }

    uint16_t half(uint8_t which, uint16_t i)
    {
        return which == 0 ? (bottomMiddle + i) % NUM_LEDS
                          : (bottomMiddle + NUM_LEDS - 1 - i) % NUM_LEDS;
    }

    float aspect()
    {
        uint16_t w = 0, h = 0;
        for (const auto &s : LAYOUT_SIDES)
        {
            uint16_t &dim = s.side == Side::Top || s.side == Side::Bottom ? w : h;
            dim = max(dim, s.count);
        }
        return w && h ? (float)w / h : 1;
    }

    void toJson(JsonObject out)
    {
        out["start"] = cornerName(LAYOUT_START);
        out["dir"] = LAYOUT_DIR == Dir::CCW ? "ccw" : "cw";
        JsonArray sides = out["sides"].to<JsonArray>();
        for (const auto &s : LAYOUT_SIDES)
        {
            JsonObject o = sides.add<JsonObject>();
            o["side"] = sideName(s.side);
            o["count"] = s.count;
        }
    }
}
