# LED Painting protocol (v1)

How apps talk to the controller. The app's TypeScript types live in
`LedController-App/src/device/protocol.ts`; change both together and bump
`PROTOCOL_VERSION` (in `include/config.h` and `protocol.ts`) on breaking changes.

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
    "start": "bottom-left", "dir": "ccw",              // first LED's corner, walking direction seen from the front
    "sides": [{ "side": "bottom", "count": 24 }, { "side": "right", "count": 31 },
              { "side": "top", "count": 24 },    { "side": "left", "count": 31 }]
  },
  "effects": [
    { "id": "solid", "name": "Solid colour", "usesColor": true, "params": [] },
    { "id": "fire", "name": "Fire", "usesColor": false, "params": [
        { "id": "spark", "name": "Sparking", "min": 0, "max": 255, "def": 120 },
        { "id": "palette", "name": "Palette", "min": 0, "max": 10, "def": 0, "options": ["Heat", "Fire", "..."] } ] }
  ] }
```

```jsonc
{ "t": "state",
  "on": true, "brightness": 180,          // 0..255
  "color": [255, 170, 80],                // primary colour, used by effects with usesColor
  "effect": "fire",                       // an effect id, or "stream" while frames are being streamed
  "params": { "spark": 120, "cool": 55, "palette": 0 } }   // current effect only
```

`state` is broadcast to all clients whenever anything changes, including
changes made by the client itself.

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

## REST

Handy for curl and home automation. Bodies are the same JSON as above, without `t`.

- `GET /api/info`
- `GET /api/state`
- `POST /api/state` with a partial state (`Content-Type: application/json`), returns the new state

```sh
curl -X POST http://ledpainting.local/api/state -H 'Content-Type: application/json' \
     -d '{"on":true,"effect":"solid","color":[255,120,30]}'
```
