# Compatibility

## Switch 2, firmware 23.0.1

Working path:

```text
CivSwitch userland -> CivSwitchFS -> kaiHEN -> hbmenu
```

The autoloader works with kaiHEN **20261127.1 or newer**. The tested and
recommended combination is our [kaiHEN latest](https://github.com/SeanHeuc/kaihen/releases/latest).

kaiHEN is **not bundled** with Civ-Autoloader. Download it separately and copy
its `sdcard/` contents to the SD card. The autoloader needs
`/kaihen/bootstrap.bin`, `/kaihen/bin/hen/main`, `/kaihen/bin/ro/main` and
`/kaihen/bin/game/main`; the kaiHEN release provides them. Our kaiHEN fork
ships `bootstrap.bin` inside `sdcard/kaihen/`; the upstream kaiHEN keeps it at
the zip root, so copy it to `kaihen/bootstrap.bin` on the card.

## Other firmware

Only Switch 2 firmware 23.0.1 is supported as the target console by this
build. Switch 1 is supported only as the NRO host entry.
