# LED controllers (ESP32)

Firmware for two ESP32s driving WS2812B strips, one PlatformIO environment each:

| environment | device |
|---|---|
| `painting` | 110 LEDs round a painting, controlled by [LedController-App](../LedController-App) over WiFi |
| `shelves` | two strips on a shelf, at different heights. LEDs only for now: no WiFi, app or OTA |

Each builds `src/common` and `include/common` plus its own folder under
`src/` and `include/`. Always pass `-e`: a bare `pio run -t upload` flashes
every environment onto the same board in turn.

## Painting

ESP32 + 110 WS2812B LEDs mounted around a painting (bottom 24, left 31,
top 24, right 31; wired clockwise from the bottom-right corner, seen from the front).

### Setup

```sh
cp include/common/secrets.example.h include/common/secrets.h   # then fill in WiFi details
pio run -e painting -t upload                                  # first flash over USB
pio device monitor                                             # prints the IP once connected
```

After the first flash, update over WiFi:

```sh
pio run -e painting-ota -t upload
```

### Layout

| file | what |
|---|---|
| `include/painting/config.h` | pin, LED layout, hostname, timings |
| `src/painting/main.cpp` | WiFi, OTA, render loop |
| `src/painting/effects.cpp` | effects, their categories and parameters (the app builds its UI from these) |
| `include/common/fxmath.h` | float colour, noise and time maths shared by the effects and the story |
| `src/painting/story.cpp` | the painting's story: a light scene per chapter |
| `src/painting/device_state.cpp` | current state, thread-safe, saved to flash |
| `src/painting/api.cpp` | HTTP + WebSocket API, live preview, frame streaming |
| `src/painting/layout.cpp` | where each LED sits on the frame |
| `PROTOCOL.md` | the API the app uses |

Adding an effect: write a render function in `src/painting/effects.cpp`, add it to
`EFFECTS[]` under its category, and copy it into the app's mock device
(`tools/mock-device/effects.mjs`). The app picks it up automatically.

The strip is a loop round the painting, so nothing should treat its ends (the
bottom-right corner) as special: things that move go round the corners, and
patterns fit a whole number of times into a lap. Most effects are written as
a function of where an LED is (`Geo`: along the strip, round the centre, up
the sides) and the time, with the float maths in `include/common/fxmath.h`
(JavaScript copy: `tools/mock-device/fxmath.mjs`). Work out time with
`phase()`/`travel()` and an effect `Clock`, not `millis()` in float, which
stutters after a few days of uptime.

The LEDs sit behind the mat and shine inward, so each one lights the part of
the painting next to it. The story's scenes are written against those zones
(top edge: sky and palms; sides at mid-height: the volcanoes; lower right:
the huts and the river). The mock device has a JavaScript copy of the story
(`tools/mock-device/story.mjs`); change both together.

## Shelves

Set the pins, LED counts and power limit in `include/shelves/config.h`, and
what the strips show in `render()` in `src/shelves/main.cpp`. It can use the
same maths as the painting (`include/common/fxmath.h`). Flash over USB:

```sh
pio run -e shelves -t upload
```
