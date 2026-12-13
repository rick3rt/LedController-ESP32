# LED Painting controller (ESP32)

ESP32 + 110 WS2812B LEDs mounted around a painting (bottom 24, left 31,
top 24, right 31; wired clockwise from the bottom-right corner, seen from the front).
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
| `src/effects.cpp` | effects, their categories and parameters (the app builds its UI from these) |
| `include/fxmath.h` | float colour, noise and time maths shared by the effects and the story |
| `src/story.cpp` | the painting's story: a light scene per chapter |
| `src/device_state.cpp` | current state, thread-safe, saved to flash |
| `src/api.cpp` | HTTP + WebSocket API, live preview, frame streaming |
| `src/layout.cpp` | where each LED sits on the frame |
| `PROTOCOL.md` | the API the app uses |

Adding an effect: write a render function in `src/effects.cpp`, add it to
`EFFECTS[]` under its category, and copy it into the app's mock device
(`tools/mock-device/effects.mjs`). The app picks it up automatically.

The strip is a loop round the painting, so nothing should treat its ends (the
bottom-right corner) as special: things that move go round the corners, and
patterns fit a whole number of times into a lap. Most effects are written as
a function of where an LED is (`Geo`: along the strip, round the centre, up
the sides) and the time, with the float maths in `include/fxmath.h`
(JavaScript copy: `tools/mock-device/fxmath.mjs`). Work out time with
`phase()`/`travel()` and an effect `Clock`, not `millis()` in float, which
stutters after a few days of uptime.

The LEDs sit behind the mat and shine inward, so each one lights the part of
the painting next to it. The story's scenes are written against those zones
(top edge: sky and palms; sides at mid-height: the volcanoes; lower right:
the huts and the river). The mock device has a JavaScript copy of the story
(`tools/mock-device/story.mjs`); change both together.
