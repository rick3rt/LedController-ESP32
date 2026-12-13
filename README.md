# LED controllers (ESP32)

Firmware for two ESP32s driving WS2812B strips, one PlatformIO environment each:

| environment | device |
|---|---|
| `painting` | 110 LEDs round a painting, controlled by [LedController-App](../LedController-App) over WiFi |
| `shelves` | two strips on a shelf, at different heights, following music from a microphone. Controlled from the app (Shelves tab); no OTA |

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

ESP32 + WS2812B strips + a MAX9814 microphone. The strips follow the music;
the app (`LedController-App`, Shelves tab) picks a preset and tunes it. The
device has no web page of its own, only the API the app uses: "LED Shelves"
in `PROTOCOL.md`. Two strips of 60, on pins 18 (lower) and 19 (upper), show
the same picture.

The sound is analysed every 6.4 ms into a spectrum, levels, beats (the kick
drum) and hits (hi-hats, snares, claps), and the strip runs at 100 fps.
Effects range from calm (Spectrum, Flow, Bass glow) to flashing on every beat
and hit (Strobe, Beat cut, Segments, Band hits, Comets, Confetti).

A preset is an effect with a look: colour, speed, fade and so on, showing
only the ones its effect uses. Each preset keeps its own changes; **Restore
preset** puts the current one back to how it came. Power, brightness and
the microphone settings are the same for every preset.

Wiring: MAX9814 VDD to 3.3 V, GND to GND, OUT to GPIO 32. The microphone
must be on an ADC1 pin (32..39): ADC2 doesn't work while WiFi is on.

```sh
cp include/common/secrets.example.h include/common/secrets.h   # WiFi, shared with the painting
pio run -e shelves -t upload
pio device monitor                                             # prints the IP once connected
```

Then in the app, under Settings → Shelves, enter `ledshelves.local` (or the
IP). Settings are saved to flash a few seconds after the last change. Without
the app, curl works too:

```sh
curl -X POST http://ledshelves.local/api/state -H 'Content-Type: application/json' \
     -d '{"on":true,"preset":"Strobe white"}'
```

Tuning, with music playing and the Shelves tab open:

1. **Noise gate**: with the room quiet, read the input level under the
   microphone settings and set the gate a few dB above it, so the strips stay
   dark in silence.
2. **Range**: how far below the loudest of the last few seconds still lights
   up. Lower gives more contrast, higher shows more detail.
3. **Beat threshold**: how far the kick drum's range (or the treble, for
   hits) has to jump within ~50 ms. The dots between the spectrum and the
   level bars blink on every beat (white) and hit (blue): lower it if they
   miss drums, raise it if they blink without one.
4. **Treble boost**: lifts the right side of the spectrum, as music has
   little energy up there.

The line under the microphone settings also shows the measured sample rate
(should be about 20000) and the raw ADC range over the last half second (the
MAX9814 sits at about 1.25 V, ~1550; it shouldn't touch 0 or 4095). `record.py` and
`readsamples.py` need the raw sample dump from commit 8fc5a44, not this firmware.

| file | what |
|---|---|
| `include/shelves/config.h` | pins, LED counts, power limit, microphone pin |
| `src/shelves/main.cpp` | WiFi, render loop, the strips |
| `src/shelves/audio.cpp` | samples the microphone (I2S ADC, DMA) on a task on core 0 |
| `src/shelves/analyzer.cpp` | FFT, spectrum bands, levels with automatic gain, beats and hits. Plain C++: builds on a PC too |
| `src/shelves/effects.cpp` | the effects, and which settings each uses |
| `src/shelves/presets.cpp` | the presets: an effect and its look each |
| `src/shelves/settings.cpp` | the settings and their ranges; each preset's look; saved to flash |
| `src/shelves/protocol.cpp` | the JSON the app and the device exchange: info, state, changes. Builds on a PC too |
| `src/shelves/api.cpp` | WebSocket and HTTP for the app, CORS open |

Adding a preset: a line in `src/shelves/presets.cpp`, and raise `COUNT` in
`presets.h`. Presets are saved by name, so renaming one starts it afresh.
Adding an effect: write a render function in `src/shelves/effects.cpp`, add
it to `EFFECTS[]` with the settings it uses, and its name to `Id` in
`effects.h`; then give it a preset. The app builds its controls from these
lists, which the device sends when the app connects.
