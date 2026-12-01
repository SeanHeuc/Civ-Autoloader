# Compatibility

## Switch 2, firmware 23.0.1

Working path:

```text
CivSwitch userland -> CivSwitchFS -> kaiHEN -> hbmenu
```

The autoloader works with kaiHEN **20261127.1 or newer**. The tested and
recommended combination is our [kaiHEN latest](https://github.com/SeanHeuc/kaihen/releases/tag/latest),
currently **20261201.2**.

kaiHEN is **not bundled** with Civ-Autoloader. Download it separately and copy
its `sdcard/` contents to the SD card. The autoloader needs
`/kaihen/bootstrap.bin`, `/kaihen/bin/hen/main`, `/kaihen/bin/ro/main` and
`/kaihen/bin/game/main`; the kaiHEN release provides them.

## Other firmware

Only Switch 2 firmware 23.0.1 is supported as the target console by this
build. Switch 1 is supported only as the NRO host entry.
