# civ-autoloader-installer.nro

Writes the Civ VII autoloader save into the game's save data while kaiHEN is
running. It replaces the chat-exploit install for **updating** the save; the
first install still needs the chat/ESP32 path.

## Launch

From hbmenu, start it as a **title override of Civilization VII**: hold **R**
on the Civ VII tile so hbmenu runs in the game's place, then pick this NRO.
The process then holds Civ VII's program ID, which is what `fs` checks before
it hands over the save data. Launched normally (hbmenu's own ID), the NRO
prints the title-override hint and writes nothing.

## What it does

1. Opens Civ VII's user save data (`application_id 0100C3601518C000`, current
   user).
2. Creates `/saves/Single/XSTRIG.Civ7Save`.
3. Copies the embedded `data/autoloader-save.bin` in 64 KiB pieces, flushes
   and commits.
4. Exit, launch Civ VII normally, choose **Load Game**.

The save image is generated from the same persist template and bootstrap the
ESP32 streams, through `persist/save-codec.js`:

```sh
node packages/installer/tools/make_save.mjs \
  --cfs third_party/CivSwitchFS \
  --out packages/installer/nro/data/autoloader-save.bin
```

Then rebuild the NRO (`make`; it runs the generator) and copy
`civ-autoloader-installer.nro` to `/switch/`.
