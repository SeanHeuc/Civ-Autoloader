# Civ-Autoloader-S2

Switch 2 homebrew that writes the Civ VII autoloader save into the game's save
data while kaiHEN is running. Use it to **update** an existing autoloader
install; the first install still needs the chat/ESP32 or NX1 path because the
save FS is only reachable after the exploit has run once.

The window shows the civ-autoloader logo, the wordmark, and a progress card. It
uses the Switch's shared fonts (`pl:u`) and a linear RGBA framebuffer, the same
UI stack as `ns2-lang-tool`.

## Launch

From hbmenu, start it as a **title override of Civilization VII**: hold **R**
on the Civ VII tile so hbmenu runs in the game's place, then pick this NRO.
The process then holds Civ VII's program ID, which is what `fs` checks before
it hands over the save data. Launched normally (hbmenu's own ID), the window
shows the title-override hint and writes nothing.

## What it does

1. Opens Civ VII's user save data (`application_id 0100C3601518C000`, current
   user).
2. Writes the embedded `data/autoloader-save.bin` to
   `/saves/Single/XSTRIG.Civ7Save.tmp` in 64 KiB pieces.
3. Flushes the file, moves the old save to `XSTRIG.Civ7Save.bak`, renames the
   temp file to `XSTRIG.Civ7Save`, and commits.
4. If the rename fails, puts the backup back. If it succeeds, removes the
   backup.
5. Exit, launch Civ VII normally, choose **Load Game**.

The save image is generated from the same persist template and bootstrap the
ESP32 streams, through `persist/save-codec.js`:

```sh
node packages/installer/tools/make_save.mjs \
  --cfs third_party/CivSwitchFS \
  --out packages/installer/switch2/data/autoloader-save.bin
```

## Build

```sh
export DEVKITPRO=/opt/devkitpro
export PATH=$DEVKITPRO/devkitA64/bin:$DEVKITPRO/tools/bin:$PATH
cd packages/installer/switch2
make
```

It builds against **libounce** (`libounce/switch2_rules`, `-lounce_core`), so
the NRO is native Switch 2 homebrew rather than a Switch 1 compatibility
binary. Output: `Civ-Autoloader-S2.nro`. Copy it to:

```text
/switch/Civ-Autoloader-S2.nro
```

`make` first runs `tools/make_save.mjs` (the `payload` target), then builds the
NRO. The NRO embeds `data/autoloader-save.bin` and `source/logo_rgba.h`; both
are generated and gitignored.

## UI assets

- `logo.png` — the source logo. `source/logo_rgba.h` is generated from a
  256x256 premultiplied BGRA copy.
- `icon.jpg` — the hbmenu icon: the logo with `civ-autoloader` underneath.
- `source/font.c`, `source/font.h` — `pl:u` shared-font rasterizer using
  `stb_truetype` (`third_party/stb`, public domain / MIT).
- `source/ui.c`, `source/ui.h` — 1280x720 logical canvas, gradient background,
  status card, progress bar, key hints.

The logo and wordmark are drawn above the status card. The card shows the
current phase (`Writing save`), the byte count, and a percentage; failures
keep the technical error and offer **A** to retry.
