# Events

A rewritten, Pebble Time 2–friendly version of the **Events** watchface originally created by **Chris Lewis (C-D-Lewis)**:

- Original repository: <https://github.com/C-D-Lewis/pebble-dev/tree/master/watchfaces/events>

## What's new in the rewrite

- **Full-width dynamic layout** for `aplite`, `basalt`, `chalk`, `diorite`, and `emery` (Pebble Time 2), plus Timeline Quick View support via `unobstructed_area_service`.
- **Zero-malloc ring buffer & FIFO animation queue** (`src/c/event_log.{h,c}`) with chunked persistence across reloads and deduplication of unchanged state.
- **Modular on-watch plugin registry** (`src/c/plugins.{h,c}`) with built-in sources: `time` (configurable 12h/24h and interval), `quiet_time`, `bluetooth`, `battery`, `focus` (off by default), and `health` step milestones (`PBL_HEALTH`).
- **Pebble 2.0+ Plugin Preview integration** (`src/pkjs/index.js`) for `music/track`, `phone/phone_state`, and optional `calendar/event`, using `Pebble.subscribeToSource()`.
- **Per-type dimming & active-only marquee**: the latest entry of each type stays bright while older superseded entries dim to `GColorDarkGray` on color displays. Wrist flick / firm tap (and once on open) runs a one-shot marquee on the latest active overflowing line.
- **Display settings** via PebbleKit JS config page: Dark / Light / Auto (scheduled) theme, text size (`Small` Gothic 14, `Normal` Lucida 15, `Large` Gothic 18, `XL` Gothic 24), time format & interval, vibration toggle, and individual source toggles.

## Building

Requires `pebble-tool` and Pebble SDK 4.x:

```bash
pebble build
pebble install --cloudpebble        # or --emulator emery
pebble screenshot --cloudpebble shot.png
```
