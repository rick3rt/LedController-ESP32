#pragma once

#include <stdint.h>

#define FW_VERSION "0.1.0"
#define DEVICE_NAME "LED Shelves"

// Two strips at different heights, each on its own data pin. If they are
// chained on one data line instead, give both the same pin: the lower strip
// must then come first on the wire.
#define LOWER_PIN 25
#define UPPER_PIN 26
constexpr uint16_t LOWER_LEDS = 60;
constexpr uint16_t UPPER_LEDS = 60;
constexpr uint16_t NUM_LEDS = LOWER_LEDS + UPPER_LEDS;

#define LED_CHIPSET WS2812B
#define LED_COLOR_ORDER GRB
#define LED_MAX_MILLIAMPS 2500 // the supply's current minus ~150 mA for the ESP32; 0 = no limit
#define BRIGHTNESS 80          // 0..255

#define RENDER_FPS 60
