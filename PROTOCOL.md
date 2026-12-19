# LED Painting protocol (v1)

How apps talk to the controller. The app's TypeScript types live in
`LedController-App/src/device/protocol.ts`; change both together and bump
`PROTOCOL_VERSION` (in `include/painting/config.h` and `protocol.ts`) on breaking changes.

The shelves speak a protocol of their own in the same style: see
[LED Shelves](#led-shelves-protocol-v1) at the end.

The device is the source of truth: it renders all effects and remembers its
state across reboots. Every connected app sees every change.

## Addressing

- mDNS: `ledpainting.local` (works on desktops; Android often can't resolve `.local`, so use the IP)
- HTTP on port 80; CORS is open (`*`), since the app runs from elsewhere.

## WebSocket: `ws://<host>/ws`

The app's main channel. Text frames are JSON objects with a `t` (type) field;
binary frames carry LED colours.

### Device → app

On connect the device sends `info`, then `state`.

```jsonc
{ "t": "info",
  "name": "LED Painting", "fw": "2.0.0", "proto": 1, "leds": 110,
  "layout": {
    "start": "bottom-right", "dir": "cw",              // first LED's corner, walking direction seen from the front
    "sides": [{ "side": "bottom", "count": 24 }, { "side": "left", "count": 31 },
              { "side": "top", "count": 24 },    { "side": "right", "count": 31 }]
  },
  "effects": [
    { "id": "solid", "name": "Solid colour", "category": "Basics", "usesColor": true, "params": [] },
    { "id": "fire", "name": "Fire", "category": "Lively", "usesColor": false, "params": [
        { "id": "spark", "name": "Sparking", "min": 0, "max": 255, "def": 120 },
        { "id": "palette", "name": "Palette", "min": 0, "max": 10, "def": 0, "options": ["Heat", "Fire", "..."] } ] }
  ] }
```

`category` groups the effects by how lively they are: `Basics`, `Mellow`,
`Lively`, `Energetic`, `Story`. Effects come grouped, in the order to show
them. Firmware before 2.2 leaves it out.

```jsonc
{ "t": "state",
  "on": true, "brightness": 180,          // 0..255
  "color": [255, 170, 80],                // primary colour, used by effects with usesColor
  "effect": "fire",                       // an effect id, or "stream" while frames are being streamed
  "params": { "spark": 120, "cool": 55, "palette": 0 } }   // current effect only
```

`state` is broadcast to all clients whenever anything changes, including
changes made by the client itself, and changes an effect makes to its own
params: the story moves its `scene` param along as it plays.

`{ "t": "pong" }` answers a ping. `{ "t": "error", "msg": "..." }` reports a bad message.

### App → device

| message | effect |
|---|---|
| `{ "t": "set", ...partial state }` | Change any of `on`, `brightness`, `color`, `effect`, `params`. `params` apply to the effect that is current *after* this message, so `{"effect":"fire","params":{"spark":200}}` works. Values are clamped to the param's range. Each effect remembers its own params. |
| `{ "t": "preview", "on": true }` | Start/stop receiving the live LED buffer (binary `0x01` frames, 25 fps). |
| `{ "t": "ping" }` | Device answers `pong`. Apps should ping every few seconds and reconnect if nothing arrives, since WiFi drops leave dead sockets behind. |

### Binary frames

First byte is the kind, followed by `leds × 3` bytes of RGB in strip order.

| kind | direction | meaning |
|---|---|---|
| `0x01` | device → app | Live LED buffer, before global brightness is applied. Only sent to clients that asked for `preview`. |
| `0x02` | app → device | Show this frame. The device switches to `"effect": "stream"` and returns to the previous effect when no frame arrives for 3 s. |

## The story

The `story` effect plays the painting's story, one light scene per chapter
(the text is in the app, `src/story/chapters.ts`). Its params:

| param | meaning |
|---|---|
| `scene` | The scene showing, an index into its `options`. Follows the story as it plays; set it to jump there. |
| `hold` | `0` plays the whole story on a loop, `1` stays on `scene`. |
| `minutes` | How long the whole story takes. |

```sh
curl -X POST http://ledpainting.local/api/state -H 'Content-Type: application/json' \
     -d '{"on":true,"effect":"story","params":{"scene":7,"hold":1}}'   # stay on the sunset
```

## REST

Handy for curl and home automation. Bodies are the same JSON as above, without `t`.

- `GET /api/info`
- `GET /api/state`
- `POST /api/state` with a partial state (`Content-Type: application/json`), returns the new state

```sh
curl -X POST http://ledpainting.local/api/state -H 'Content-Type: application/json' \
     -d '{"on":true,"effect":"solid","color":[255,120,30]}'
```

# LED Shelves protocol (v1)

The shelves (`pio run -e shelves`) in the same style: WebSocket at
`ws://<host>/ws`, JSON text frames with a `t`, `ping`/`pong`, REST for curl,
CORS open. The app's types are in `LedController-App/src/shelves/protocol.ts`;
the version is `PROTOCOL_VERSION` in `include/shelves/config.h`. The JSON is
built in `src/shelves/protocol.cpp`.

- mDNS: `ledshelves.local`

A **preset** is an effect with a look (colour, speed, fade, ...). Each preset
keeps its own look: changing one leaves the others alone, and `restore` puts
the current one back to how it came. Brightness, on/off and the microphone
settings are the same for every preset.

### Device → app

On connect the device sends `info`, then `state`.

```jsonc
{ "t": "info", "name": "LED Shelves", "fw": "0.4.0", "proto": 1, "leds": 120,
  "effects": [                       // each lists the look settings it uses, under its own names
    { "id": "strobe", "name": "Strobe", "category": "Flashy", "params": [
        { "id": "hue", "name": "Colour", "min": 0, "max": 255 },
        { "id": "fade", "name": "Fade", "min": 0, "max": 255 },
        { "id": "amount", "name": "Hit flashes", "min": 0, "max": 255 },
        { "id": "spread", "name": "Colour change (0 = white)", "min": 0, "max": 255 } ] } ],
  "presets": [                       // in order, grouped by effect; look: how it came
    { "name": "Strobe white", "effect": "strobe", "look": { "hue": 0, "fade": 15, "amount": 140, "spread": 0 } },
    { "name": "Confetti", "effect": "confetti", "look": { ... }, "extra": true } ],
  "mic": [
    { "id": "gate", "name": "Noise gate (dB)", "min": -90, "max": 0, "def": -50 } ] }
```

`category` is `Mellow`, `Lively`, `Flashy` or `Bands` (bass, mids and
treble each doing their own thing). A preset with `extra` belongs in a list
of its own, apart from its effect's category; it's left out when false. A
param with `min` 0 and `max` 1 is a switch (`mirror`: from the centre).

```jsonc
{ "t": "state", "on": true, "brightness": 80,      // 0..255
  "preset": 13,                                     // index into info.presets
  "look": { "hue": 0, "fade": 15, "amount": 140, "spread": 0 },   // the current preset's
  "mic": { "gate": -50, "beat": 6, "tilt": 3, "dim": 60 } }
```

`state` goes to every app whenever anything changes.

```jsonc
{ "t": "audio", "level": 0.61, "bass": 0.8, "mid": 0.4, "treble": 0.3,   // 0..1
  "bands": [0.9, 0.7, ...],          // 16, from 40 Hz to 10 kHz, 0..1
  "beats": 812, "hits": 3141,        // counters: a change is a kick drum / a hi-hat, snare or clap
  "db": -23.4,                       // input level from 100 Hz to 2 kHz, dB (0: a sine filling the ADC); the gate compares this
  "quiet": 0.2,                      // 0 as loud as the music has been lately .. 1 much quieter, or silence: dims by mic.dim percent of this
  "rate": 20012, "min": 1203, "max": 2894, "swapped": false,   // sample rate; raw ADC range over 0.5 s
  "fps": 100, "slowest": 2 }         // LED frames in the last second, and the slowest of them in ms
```

What the microphone hears, 25 times a second, only to apps that asked.

### App → device

| message | effect |
|---|---|
| `{ "t": "set", ...partial state }` | Any of `on`, `brightness`, `preset` (an index, or a name for curl), `restore: true`, `look`, `mic`, applied in that order: `look` is for the preset current after this message. Values are clamped; look settings the preset's effect doesn't use are ignored. Answers `error` if nothing in it was known. |
| `{ "t": "audio", "on": true }` | Start/stop receiving `audio`. |
| `{ "t": "raw", "on": true }` | Start/stop receiving the microphone's samples, for tuning on a PC: binary frames of `0x02 0x00`, the first sample's index (u32, counted since the stream started: a jump means samples were lost), then 256 to 1024 samples (u16, 12 bit, centred around ~1550), little endian. About 40 kB/s. |
| `{ "t": "ping" }` | Device answers `pong`. |

### REST

- `GET /api/info`, `GET /api/state`, `GET /api/audio` (one `audio`, without `t`)
- `POST /api/state` with a partial state, returns the new state

```sh
curl -X POST http://ledshelves.local/api/state -H 'Content-Type: application/json' \
     -d '{"on":true,"preset":"Strobe white","restore":true}'
```
