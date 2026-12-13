#pragma once

#include "layout.h"

#define FW_VERSION "2.2.0"
#define PROTOCOL_VERSION 1
#define DEVICE_NAME "LED Painting"
#define HOSTNAME "ledpainting" // reachable as ledpainting.local

// LED strip
#define LED_PIN 19
#define LED_CHIPSET WS2812B
#define LED_COLOR_ORDER GRB
#define LED_MAX_MILLIAMPS 1200 // 1.5 A supply minus ~300 mA for the ESP32 and WiFi; 0 = no limit

// Wiring: the first LED sits at LAYOUT_START and the strip walks LAYOUT_DIR.
// Sides are listed in wiring order.
constexpr Corner LAYOUT_START = Corner::BottomRight;
constexpr Dir LAYOUT_DIR = Dir::CW;
constexpr SideSpec LAYOUT_SIDES[] = {
    {Side::Bottom, 24},
    {Side::Left, 31},
    {Side::Top, 24},
    {Side::Right, 31},
};
constexpr uint16_t NUM_LEDS = 110;

// Timing
#define RENDER_FPS 60
#define PREVIEW_FPS 25          // live LED mirror sent to apps that ask for it
#define STREAM_TIMEOUT_MS 3000  // fall back to the last effect when streamed frames stop
#define STATE_SAVE_DELAY_MS 3000 // debounce flash writes while sliders move
#define FADE_MS 300             // brightness / power transitions
