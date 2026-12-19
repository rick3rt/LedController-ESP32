#pragma once

#include <stdint.h>

#define FW_VERSION "0.4.0"
#define PROTOCOL_VERSION 1 // "LED Shelves" in PROTOCOL.md; the app checks it
#define DEVICE_NAME "LED Shelves"
#define HOSTNAME "ledshelves" // the app finds it at ledshelves.local

// Two strips at different heights, each on its own data pin. If they are
// chained on one data line instead, give both the same pin: the lower strip
// must then come first on the wire. Both show the same picture.
// UPPER_LEDS 0 leaves the upper one out.
#define LOWER_PIN 18
#define UPPER_PIN 19
constexpr uint16_t LOWER_LEDS = 60;
constexpr uint16_t UPPER_LEDS = 60;
constexpr uint16_t NUM_LEDS = LOWER_LEDS + UPPER_LEDS;

#define LED_CHIPSET WS2812B
#define LED_COLOR_ORDER GRB
#define LED_MAX_MILLIAMPS 2500 // the supply's current minus ~150 mA for the ESP32; 0 = no limit
#define DEFAULT_BRIGHTNESS 80  // 0..255, until set in the app

#define RENDER_FPS 100 // the sound is analysed every 6.4 ms: flashes land within a frame
                       // the app shows how many frames the LEDs really get

// Microphone: a MAX9814's OUT, on an ADC1 pin (32..39). ADC2 doesn't work
// while WiFi is on.
#define MIC_PIN 32
#define MIC_SAMPLE_RATE 20000 // asked for; the app shows what it really is
