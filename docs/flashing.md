# Flashing and first run

## Prebuilt package (recommended)

Requirements: **Python 3.9+** and **esptool 4.8+**. Check them with
`python3 --version` and `python3 -m esptool version`. esptool 5.x needs
Python 3.10+; on Python 3.9 pip installs esptool 4.8.x, which this helper
supports. On macOS, `/usr/bin/python3` is 3.9; it works with esptool 4.8, or
install Python 3.10+ from python.org or Homebrew for esptool 5.x.

Supported chips and package names:

| Chip | Package | Console / flash port | Bootloader offset |
|---|---|---|---|
| ESP32-S3 | `Civ-Autoloader-esp32-<version>.zip` | USB-Serial/JTAG | `0x0` |
| ESP32-C3 | `Civ-Autoloader-esp32c3-<version>.zip` | USB-Serial/JTAG | `0x0` |
| ESP32-C6 | `Civ-Autoloader-esp32c6-<version>.zip` | USB-Serial/JTAG | `0x0` |
| ESP32-C2 | `Civ-Autoloader-esp32c2-<version>.zip` | UART0 bridge | `0x0` |
| ESP32-S2 | `Civ-Autoloader-esp32s2-<version>.zip` | UART0 bridge | `0x1000` |
| ESP32 (classic) | `Civ-Autoloader-esp32-classic-<version>.zip` | UART0 bridge | `0x1000` |

Download the package for your board from the release, unzip it, and run the
flash helper from that folder:

```sh
python3 -m pip install --upgrade "esptool>=4.8"
python3 flash_prebuilt.py --keys /path/to/prod.keys
```

The serial port is auto-detected. Add `--port PORT` only if detection fails or
several serial ports are present; `--list-ports` prints detected serial ports.
On USB-Serial/JTAG boards (S3/C3/C6) the port is usually
`/dev/cu.usbmodem*` (macOS) or `/dev/ttyACM*` (Linux). On UART0 bridge boards
(ESP32/S2/C2) look for `/dev/cu.usbserial*` / `/dev/cu.SLAB_USBtoUART` /
`/dev/cu.wchusbserial*` (macOS), `/dev/ttyUSB*` or `/dev/ttyACM*` (Linux), or
Device Manager -> Ports (COM & LPT) (Windows, e.g. `COM5`). The ESP32-S2's
native USB-OTG port is not a flashing port. On Windows use
`py -3 flash_prebuilt.py ...` (and
`py -3 -m pip install --upgrade "esptool>=4.8"`).

The script uses the images next to it; it does not download anything. The
package contains no keys. The script does a full chip erase by default, writes
the firmware and your keys, and resets the board. The keys go into a separate
`keys` partition, so the prebuilt app image never contains console keys. Only
the four LDN keys (64 bytes) plus a small header and CRC are stored; the
256-byte partition is just the flash slot, not a copy of `prod.keys`.

`--no-erase` skips the erase for an already-erased board. `--check` validates
the package and keys without touching the board. `--merged full.bin` writes a
single merged flashing image (including your keys) for Espressif Flash Download
Tool, esptool-js/web flashers, or other tools that flash one binary at `0x0`
(mode `dio`, size `4MB`, and the chip's flash frequency from
`flash_config.json`). Do not share that merged image: it contains your keys.

Then continue with [Prepare the SD card](#prepare-the-sd-card) and
[Install the autoloader save](#install-the-autoloader-save).

## Build and flash from source

```sh
source /path/to/esp-idf/export.sh
cd packages/installer/esp32
python3 tools/build_and_flash.py --keys prod.keys \
  --port /dev/cu.usbmodemXXXX --flash
# other chips: add --chip esp32c3 / esp32c6 / esp32c2 / esp32s2 / esp32
# --port is optional when only one board is connected
```

`--chip` defaults to `esp32s3`; other targets build into `build-<chip>/` with
their own `sdkconfig` and per-chip defaults so an S3 build is never mixed with
another chip. A full chip erase is the default. Use `--no-erase` only for
development iterations; a partial flash can leave stale blobs behind and the
UDP installer then stalls in a repair loop. The board resets after flashing.

The keys are written to the `keys` partition, not compiled into the app.
`tools/build_and_flash.py` generates `blobs/keys.bin` from `--keys` and flashes
it at `0x390000`. `tools/flash.py --all` does the same; add `--no-erase` only
for an incremental write of an already-erased board.

The `keys` partition is part of the partition table. A plain `flash.py` run
(without `--all`) only updates the app and leaves the partition table alone, so
the first flash of this layout must be a full one. If the app reports
`LDN keys are not installed`, run `flash.py --all` or the prebuilt script.
`tools/flash.py` accepts the same `--chip` values as `build_and_flash.py`;
`make_package.py --chip <chip>` builds the matching prebuilt zip.

## Prepare the SD card

```sh
python3 packages/sdcard/stage.py
cp -R packages/sdcard/contents/* /Volumes/<SD>/
```

The card must contain the kaiHEN boot files:

```text
/kaihen/bin/bootstrap.bin   (or /kaihen/bootstrap.bin)
/kaihen/bin/game/main
/kaihen/bin/hen/main
/kaihen/bin/ro/main
```

`hbmenu.nro`, `kaihen/lib`, `kaihen/system.json`, `kaihen/bin/attach/subsdk`,
`hen-options.txt` and OunceShell are optional; HEN startup does not fail
without them. `ro/main`, `hen/main` and `game/main` are checked for an `NSO0`
header, and bootstrap is checked for readability.

Use **exFAT** on an updated Switch 2 (microSD Express), or **FAT32** for
smaller cards.

## Install the autoloader save

1. Insert the SD card.
2. Start Civ VII.
3. `MULTIPLAYER -> WIRELESS -> CREATE GAME -> HOST LOBBY`.
4. Power the board and press **BOOT once** (~50 ms). It joins the lobby and
   sends the autoloader save.
5. Wait for `Install finished` / `Restart Civ7 then Load Game`.
6. Close Civ VII completely, reopen it, choose **Load Game**, and load
   `XSTRIG.Civ7Save`.

The save runs:

```text
CivSwitchFS -> prepare kaiHEN -> boot kaiHEN -> hbmenu
```

When it finishes, the console shows:

```text
AUTOLOADER: kaiHEN installation complete. You can close Civ7 now.
```

and then closes Civ VII cleanly through the game SDK (set
`__AUTOLOADER_NO_CLOSE=true` or `__KH_NO_CLOSE=true` to keep it open). Hold
**R** while opening a game to reach hbmenu.

The save is offline: it does not wait for a network after the autoloader.
The same-session CFS stage is intentionally not used because it can freeze
the console.

## Manual mode

Set `devMode` to `true` in
`third_party/CivSwitchFS/src/core/autoloader.mjs`, rebuild, and reflash. The
autoloader prepares kaiHEN but does not boot it; the FS bridge stays alive for
manual commands.

## Logs

- ESP32 serial: `python3 tools/wait-log.py --port /dev/cu.usbmodemXXXX`
- HEN SD log: off by default; uncomment `log-sd` in
  `/kaihen/hen-options.txt` to write `/kaihen/hen-log.txt`.
- No SD log is written before kaiHEN starts.
