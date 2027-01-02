# Tail

A terminal-style Pebble watchface modeled after `tail -f`, sharing the same event log and plugin code as [Events](https://github.com/bnbvxcxz/events).

## Building

Requires `pebble-tool` and Pebble SDK 4.x:

```bash
pebble build
pebble install --cloudpebble        # or --emulator emery
pebble screenshot --cloudpebble shot.png
```

## Credits

This is a rewrite inspired by Chris Lewis's ([C-D-Lewis](https://github.com/C-D-Lewis/pebble-dev/tree/master/watchfaces/events)) original Events watchface. None of his code is used here.
