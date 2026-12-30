# Installers

Four ways to install the Civ-Autoloader save into Civilization VII. They share
the same save image, the same persist payload and the same chat/UDP installer;
only the delivery host differs.

| Directory | Host | Status |
|---|---|---|
| `esp32/` | ESP32-S3/C3/C6/C2/S2/ESP32 board, fully offline LDN | S3 tested (Switch 2, 23.0.1); other targets build-supported |
| `switch1/` | Switch 1 homebrew, native LDN | tested (Switch 2, 23.0.1) |
| `switch2/` | Switch 2 homebrew, kaiHEN title override | graphical save updater |
| `linux/` | Linux PC + Wi-Fi radio | tested on hardware (Linux LDN fixes) |

All entries end with the console showing:

```text
AUTOLOADER: kaiHEN installation complete. You can close Civ7 now.
```

## Layout

```text
packages/installer/
  esp32/            ESP-IDF project; LDN client + UDP installer
  switch1/    Switch 1 NRO; LDN client + UDP installer
  switch2/              Switch 2 NRO (GUI); writes the save through kaiHEN's FS access
  linux/            Linux LDN client (CivSwitchLDN port)
  build-payload.js  core.js + UDP :9027 receiver -> chat lines
  list-engines.js   reads every engine.json
  tools/            shared installer tooling (save image generation)
```

The NRO names are `Civ-Autoloader-S1.nro` (Switch 1 host) and
`Civ-Autoloader-S2.nro` (Switch 2 title override). The S2 entry is the
recommended save updater once kaiHEN is already running; the ESP32 and NX1
entries exist for the first install and for recovery.

Every entry declares itself in an `engine.json` (transport, platforms, ports,
requirements, the stage it provides):

```sh
node packages/installer/list-engines.js
```

Adding a transport means adding a directory with an `engine.json`; nothing is
hard-coded to a specific one.

## Shared pieces

```text
packages/installer/build-payload.js          core.js + UDP receiver -> chat lines
packages/userland/tools/payload-codec.cjs    terser + deflateRaw + base25 chunking
packages/installer/list-engines.js           reads every engine.json
packages/installer/esp32/tools/udp_loader.js  UDP :9027 receiver and stages
```
