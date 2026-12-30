# Build

## Prerequisites

- ESP-IDF **v6.1** (with `idf.py` and `esptool` 5.x)
- Node.js 20+ and npm
- Python 3.10+ (the prebuilt flash helper supports Python 3.9+ / esptool 4.8+)
- devkitPro + libnx (S1 NRO) + libounce (S2 NRO; also needed to rebuild
  kaiHEN)

## Submodules

```sh
git submodule update --init --recursive
```

`third_party/CivSwitchFS` and `third_party/kaihen` are submodules. The
game-side CivSwitch loader is vendored at
`packages/userland/civswitch/core.js`; there is no CivSwitch submodule any
more. The CivSwitchFS submodule carries the autoloader overlay in its `ui`
branch.

## Node dependencies

```sh
(cd third_party/CivSwitchFS && npm ci)
(cd packages/userland && npm ci)
```

## Keys

Put your own `prod.keys` at:

```text
packages/installer/esp32/prod.keys
```

It is gitignored. Never commit it.

The app does not compile the keys in. `build_and_flash.py` turns them into
`blobs/keys.bin`, a 76-byte CRC-checked blob (four 16-byte keys plus a header
and CRC) that is flashed into the 256-byte `keys` partition at `0x390000`.
This is what lets a prebuilt app image be shared without keys.

## Firmware

Supported targets: `esp32s3` (default), `esp32c3`, `esp32c6`, `esp32c2`,
`esp32s2`, and classic `esp32`. All use the same 4 MB partition layout
(`partitions.csv`). ESP32-S3/C3/C6 use the built-in USB-Serial/JTAG console;
ESP32/ESP32-S2/ESP32-C2 use UART0 (with reduced Wi-Fi buffers in
`sdkconfig.defaults.<chip>` to leave DRAM headroom).

```sh
source /path/to/esp-idf/export.sh
cd packages/installer/esp32
python3 tools/build_and_flash.py --keys prod.keys                    # ESP32-S3 default
python3 tools/build_and_flash.py --keys prod.keys --chip esp32c3    # ESP32-C3
python3 tools/build_and_flash.py --keys prod.keys --chip esp32s2    # ESP32-S2
python3 tools/build_and_flash.py --keys prod.keys --chip esp32s2 --flash
```

`--chip` defaults to `esp32s3` and builds into `build/` as before. Any other
supported chip builds into a separate `build-<chip>/` directory with its own
`sdkconfig`, `-DIDF_TARGET=<chip>`, and combined defaults
`sdkconfig.defaults;sdkconfig.defaults.<chip>`, so it never clobbers an S3
build or the root `sdkconfig`. `--port` is optional; esptool auto-detects the
board when omitted.

For prebuilt packages, `make_package.py --chip <chip>` packs from
`build-<chip>/` (or `build/` for S3) and writes
`dist/Civ-Autoloader-<tag>-<version>.zip`, where the tag is `esp32` (S3),
`esp32c3`, `esp32c6`, `esp32c2`, `esp32s2`, or `esp32-classic`. The S3 package
stays `Civ-Autoloader-esp32-<version>.zip`. Each package contains
`flash_config.json` with the target, flash settings, bootloader offset and
image offsets; `flash_prebuilt.py` validates the package against `--chip` and
refuses a mismatched chip. `tools/build-all.sh` also accepts `--chip <chip>`.

Build only by default (without `--flash`). Outputs:

```text
blobs/blob_tpl.bin       save template
blobs/blob_apply.bin     save installer + CivSwitchFS persist bootstrap
blobs/keys.bin           LDN keys for the `keys` partition
build/esp32-ldn-civ7.bin (or build-<chip>/esp32-ldn-civ7.bin)
```

## Switch 2 NRO (S2)

```sh
export DEVKITPRO=/path/to/devkitpro
export PATH=$DEVKITPRO/devkitA64/bin:$DEVKITPRO/tools/bin:$PATH
cd packages/installer/switch2
make
```

`make` runs `tools/make_save.mjs` twice, then builds `Civ-Autoloader-S2.nro`:

```text
data/autoloader-save.bin   normal save
data/manual-save.bin       manual-payload save (stage/manual-stage.js)
```

The NRO embeds both save images and the generated `source/logo_rgba.h`; all
three are gitignored/build artifacts. Copy the NRO to
`/switch/Civ-Autoloader-S2.nro` and launch it from hbmenu as a title override
of any game (hold **R** on a game tile). It first asks which user to open, then
shows the save size/type. **A** writes the normal save, **X** writes the
manual-payload save (development/debugging), **Y** opens SD backups and **+**
exits. For a regular save, A/X first offers an SD backup. See
[`../packages/installer/switch2/README.md`](../packages/installer/switch2/README.md)
for the full UI and backup flow.

## Prebuilt package

After a build, create the user-facing zip:

```sh
python3 tools/make_package.py                 # S3: <repo>/dist/Civ-Autoloader-esp32-<version>.zip
python3 tools/make_package.py --chip esp32s2  # <repo>/dist/Civ-Autoloader-esp32s2-<version>.zip
```

The zip contains the five images, `flash_prebuilt.py`, `esp_chips.py`,
`flash_config.json`, the licenses and a `README.txt`. It never contains
`prod.keys` or `keys.bin`. Users need Python 3.9+ and esptool 4.8+
(`python3 -m pip install --upgrade "esptool>=4.8"`; esptool 5.x requires
Python 3.10+) and flash it with:

```sh
python3 flash_prebuilt.py --keys /path/to/prod.keys
```

`--port` is optional; esptool auto-detects the board (`--list-ports` lists
detected serial ports). `--check` validates the package and prints the exact
command. `--merged out.bin` creates a single merged image (including keys) for
Espressif Flash Download Tool, web flashers, or other tools that flash one
binary at `0x0`; the helper also supports esptool 4.8-5.x command/flag
spellings and per-chip bootloader offsets (`0x1000` on ESP32/S2, `0x0` on
S3/C3/C6/C2).

The default install is the persistent autoloader save. The save runs CFS on
the next `Load Game`; the same-session CFS stage is not used because it can
freeze the console.

## Manual mode

Set `devMode` to `true` in
`third_party/CivSwitchFS/src/core/autoloader.mjs` and rebuild. The autoloader
only prepares kaiHEN and keeps the FS bridge alive.

## Stage-two payload (development)

The release build embeds the CFS payload in the save. For development the
payload can be sent over TCP instead, so a change to the payload does not cost a
flash cycle or a save reinstall:

```sh
cd third_party/CivSwitchFS
node tools/persist-build.mjs --manual-payload
# dist/persist/tcp-payload.js is what the workstation sends
```

On the console, `Load Game` mounts the panel and prints
`Waiting for the payload...`. Then:

```sh
python3 packages/userland/tools/tcp-payload.py <console-ip> --watch \
    --out logs/stage2.log
```

Rule of thumb: **`src/` changed → rebuild the payload only. `persist/core.js`
changed → rebuild and reinstall the save** (the standalone lives in the save).

## SD card

The release does **not** ship an SD zip. Download kaiHEN separately and copy
its `sdcard/` contents to the root of the SD card.

For local testing, `packages/sdcard/stage.py` still stages the pinned kaiHEN
files from `packages/sdcard/vendor/`; the release build does not use that
staging. There is no release SD zip.

## kaiHEN (optional)

```sh
export DEVKITPRO=/path/to/devkitpro
export LIBOUNCE=$DEVKITPRO/libounce
make -C third_party/kaihen
```

Copy the new `hen/build/main`, `ro/build/main` and
`bootstrap/build/bootstrap.bin` into `packages/sdcard/vendor/`, then re-run
`stage.py`.
