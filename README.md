# Tail

A terminal-style Pebble watchface inspired by `tail -f`, built on the same plugin/event-log core as [Events](https://github.com/bnbvxcxz/events) (originally created by **Chris Lewis (C-D-Lewis)**).

- Original Events repository: <https://github.com/C-D-Lewis/pebble-dev/tree/master/watchfaces/events>

## Features

- **Pinned header bar** with clock (LECO font), cached battery %, Bluetooth status dot, and subtle `$ tail -f` prompt.
- **Newest-at-top log stream** with short prefixes (`qt`, `bt`, `bat`, `stp`, `mus`, `phn`, `cal`) and a static block cursor (zero blink timer).
- **Multi-platform layout** for `aplite`, `basalt`, `chalk`, `diorite`, and `emery` (Pebble Time 2), plus Timeline Quick View support via `unobstructed_area_service`.
- **Zero-malloc ring buffer & FIFO animation queue** (`src/c/event_log.{h,c}`) with chunked persistence written only when history changes.
- **Modular on-watch plugin registry** (`src/c/plugins.{h,c}`) with dynamic service subscriptions: `time` (off by default), `quiet_time`, `bluetooth`, `battery` (off by default in the log), `focus` (off by default), and `health` step milestones via `HealthEventSignificantUpdate`.
- **Pebble 2.0+ Plugin Preview integration** (`src/pkjs/index.js`) for `music/track`, `phone/phone_state`, and optional `calendar/event`, using `Pebble.subscribeToSource()`.
- **Battery-light lifecycle**: pauses timers, tap service, marquee, animations, and event ingestion when obscured/out of focus, with optional toggles for auto-marquee on open and slide animations.

## Building

Requires `pebble-tool` and Pebble SDK 4.x:

```bash
pebble build
pebble install --cloudpebble        # or --emulator emery
pebble screenshot --cloudpebble shot.png
```
