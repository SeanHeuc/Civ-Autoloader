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
`/kaihen/bin/bootstrap.bin` (or the fallback `/kaihen/bootstrap.bin`),
`/kaihen/bin/hen/main`, `/kaihen/bin/ro/main` and `/kaihen/bin/game/main`; the
kaiHEN release provides them. Newer builds of our kaiHEN fork ship
`bootstrap.bin` inside `sdcard/kaihen/bin/`; releases up to 20261208.1 and the
upstream kaiHEN keep it at `kaihen/bootstrap.bin` (copy it there if the
package places it at the zip root).

## Other firmware

Only Switch 2 firmware 23.0.1 is supported as the target console by this
build. Switch 1 is supported only as the NRO host entry.
