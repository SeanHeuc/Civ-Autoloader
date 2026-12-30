# Compatibility

## Switch 2, firmware 23.0.1

Working path:

```text
CivSwitch userland -> CivSwitchFS -> kaiHEN -> hbmenu
```

The autoloader works with kaiHEN **20261127.1 or newer**. The tested and
recommended combination is official [kaiHEN latest](https://github.com/ouncebrew/kaihen/releases/latest).

kaiHEN is **not bundled** with Civ-Autoloader. Download it separately and copy
its `sdcard/` contents to the SD card. The autoloader needs
`/kaihen/bin/bootstrap.bin` (canonical path, tried first; the legacy
`/kaihen/bootstrap.bin` fallback is temporary and will be removed in a future
release), `/kaihen/bin/hen/main`, `/kaihen/bin/ro/main` and `/kaihen/bin/game/main`.
Official kaiHEN 1.0.0 places `bootstrap.bin` only at the zip root, so also copy
it to `kaihen/bin/bootstrap.bin` on the card (see upstream PR #102 for making
`/kaihen/bin/bootstrap.bin` the standard path).

## Other firmware

Only Switch 2 firmware 23.0.1 is supported as the target console by this
build. Switch 1 is supported only as the NRO host entry.
