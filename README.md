# Tail

A terminal-style Pebble watchface modeled after `tail -f`. It shares the same event log and plugin code as [Events](https://github.com/bnbvxcxz/events).

## How it works

- Pinned header bar with the time (LECO font), cached battery %, Bluetooth dot, and a `$ tail -f` prompt.
- Newest-at-top event stream using short prefixes (`qt`, `bt`, `bat`, `stp`, `mus`, `phn`, `cal`) and a static block cursor (no blink timer).
- Supports `aplite`, `basalt`, `diorite`, and `emery` (Pebble Time 2), and adjusts for Timeline Quick View (`unobstructed_area_service`).
- Uses a fixed-size ring buffer and FIFO animation queue in `src/c/event_log.{h,c}` with no `malloc`, writing history to storage in chunks only when something changes.
- On-watch plugins (`src/c/plugins.{h,c}`) only subscribe to the services they need: `time` (off by default), `quiet_time`, `bluetooth`, `battery` (off by default in the log), `focus` (off by default), and `health` step milestones via `HealthEventSignificantUpdate`.
- Phone-side sources (`src/pkjs/index.js`) use Pebble 2.0+'s `Pebble.subscribeToSource()` preview API for `music/track`, `phone/phone_state`, and optional `calendar/event`.
- Pauses timers, the tap service, marquee, animations, and event ingestion when obscured or out of focus. Auto-marquee on open and slide animations can both be toggled in settings.

## Building

Requires `pebble-tool` and Pebble SDK 4.x:

```bash
pebble build
pebble install --cloudpebble        # or --emulator emery
pebble screenshot --cloudpebble shot.png
```

## Credits

This is a rewrite inspired by Chris Lewis's ([C-D-Lewis](https://github.com/C-D-Lewis/pebble-dev/tree/master/watchfaces/events)) original Events watchface. None of his code is used here.
