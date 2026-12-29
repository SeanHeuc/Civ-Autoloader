# Flashing and first run

## Prebuilt package (recommended)

Requirements: **Python 3.10+** and **esptool 5.0+**. Check them with
`python3 --version` and `python3 -m esptool version`. On macOS,
`/usr/bin/python3` may be 3.9; use a newer Python from python.org or Homebrew
and install esptool into that interpreter.

Download `Civ-Autoloader-esp32-<version>.zip` from the release, unzip it, and
run the flash helper from that folder:

```sh
python3 -m pip install --upgrade "esptool>=5"
python3 flash_prebuilt.py --keys /path/to/prod.keys
```

The serial port is auto-detected. Add `--port PORT` only if detection fails or
several serial ports are present. Find the port with `ls /dev/cu.usbmodem*`
(macOS), `ls /dev/ttyACM*` (Linux), or Device Manager -> Ports (COM & LPT)
(Windows, e.g. `COM5`). On Windows use `py -3 flash_prebuilt.py ...` (and
`py -3 -m pip install --upgrade "esptool>=5"`).

The script uses the images next to it; it does not download anything. The
package contains no keys. The script does a full chip erase by default, writes
the firmware and your keys, and resets the board. The keys go into a separate
`keys` partition, so the prebuilt app image never contains console keys. Only
the four LDN keys (64 bytes) plus a small header and CRC are stored; the
256-byte partition is just the flash slot, not a copy of `prod.keys`.

`--no-erase` skips the erase for an already-erased board. `--check` validates
the package and keys without touching the board.

Then continue with [Prepare the SD card](#prepare-the-sd-card) and
[Install the autoloader save](#install-the-autoloader-save).

## Build and flash from source

```sh
source /path/to/esp-idf/export.sh
cd packages/installer/esp32
python3 tools/build_and_flash.py --keys prod.keys \
  --port /dev/cu.usbmodemXXXX --flash
```

A full chip erase is the default. Use `--no-erase` only for development
iterations; a partial flash can leave stale blobs behind and the UDP installer
then stalls in a repair loop. The board resets after flashing.

The keys are written to the `keys` partition, not compiled into the app.
`tools/build_and_flash.py` generates `blobs/keys.bin` from `--keys` and flashes
it at `0x390000`. `tools/flash.py --all` does the same; add `--no-erase` only
for an incremental write of an already-erased board.

The `keys` partition is part of the partition table. A plain `flash.py` run
(without `--all`) only updates the app and leaves the partition table alone, so
the first flash of this layout must be a full one. If the app reports
`LDN keys are not installed`, run `flash.py --all` or the prebuilt script.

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
the console. If the persistent save causes FS canary failures, the standard
save is a fallback (`make_install_blobs.py` and the `save` stage).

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
