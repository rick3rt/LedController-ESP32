# LED Painting controller (ESP32)

ESP32 + 110 WS2812B LEDs mounted around a painting (bottom 24, right 31,
top 24, left 31; wired counter-clockwise from the bottom-left corner).
Controlled by [LedController-App](../LedController-App) over WiFi.

## Setup

```sh
cp include/secrets.example.h include/secrets.h   # then fill in WiFi details
pio run -e esp32 -t upload                       # first flash over USB
pio device monitor                               # prints the IP once connected
```

After the first flash, update over WiFi:

```sh
pio run -e esp32-ota -t upload
```

## Layout

| file | what |
|---|---|
| `include/config.h` | pin, LED layout, hostname, timings |
| `src/main.cpp` | WiFi, OTA, render loop |
| `src/effects.cpp` | effects and their parameters (the app builds its UI from these) |
| `src/device_state.cpp` | current state, thread-safe, saved to flash |
| `src/api.cpp` | HTTP + WebSocket API, live preview, frame streaming |
| `src/layout.cpp` | where each LED sits on the frame |
| `PROTOCOL.md` | the API the app uses |

Adding an effect: write a render function in `src/effects.cpp`, add it to
`EFFECTS[]`, and mirror the definition in the app's mock device
(`tools/mock-device/effects.mjs`). The app picks it up automatically.
