# ESP32 LDN installer

An ESP32-family board (ESP32-S3, ESP32-C3, ESP32-C6, ESP32-C2, ESP32-S2, or
classic ESP32) that joins the console's **Civ VII wireless lobby** and injects the
CivSwitch payload over **local wireless** — no PC, no USB HID typing, no Wi-Fi
or LAN access, and **no system-language or controller-layout changes**.

With the payload it also carries the persistent autoloader installer (the save
template plus the CivSwitchFS persist bootstrap), so one LDN pass installs the
save. On the next `Load Game`, the save runs CivSwitchFS -> prepare kaiHEN ->
boot hbmenu. The detailed guide is [`readme_dev.md`](../../../readme_dev.md);
the root [`README.md`](../../../README.md) is the quick install flow.

When an install finishes the board switches its radio back to an access point
called **N-Hole**, which serves a Nintendo-aware DNS sinkhole and a mini HTTP
responder (the nanodns policy, on the board). The hotspot is the board's idle
state: it comes up at power-on, and a **BOOT** press runs one LDN install and returns to it.

## Why another board firmware?

`esp32-usb-pad` (the "net-pad") types the payload over a **USB HID keyboard**
and exposes a Wi-Fi web UI. It works for any game that needs autotyping, and it
is the right choice for future titles.

This firmware is **Civ VII specific** and is the recommended path today:

| | `esp32-usb-pad` (net-pad) | `esp32-ldn-civ7` (this) |
|---|---|---|
| Transport | USB HID typing | Civ VII wireless lobby (LDN) |
| Console setup | English/USB keyboard language, layout changes | none |
| PC required | for the web UI / installer upload | **no** |
| Network required | Wi-Fi (console + board) | **none** (LDN only) |
| Secrets | — | your own `prod.keys` (written to the `keys` partition) |
| Speed | ~7 minutes of typing | ~10-15 seconds |
| Works for other games | yes (autotyping) | no (Civ VII only) |

The LDN path matters when the console cannot reach the internet: a heavily
blocked DNS setup (e.g. 90DNS) makes the console refuse to stay online, so
anything that needs the console's LAN is unreliable. This firmware never leaves
the local-wireless link.

## Requirements

| Item | Value |
|---|---|
| Board | ESP32-S3, ESP32-C3, ESP32-C6, ESP32-C2, ESP32-S2 or ESP32 with **4 MB or more flash** (compact layout; PSRAM optional and unused) |
| Console / flash port | USB-Serial/JTAG on S3/C3/C6; UART0 USB-UART bridge on ESP32/S2/C2 (the S2 USB-OTG port is not a flasher port) |
| Toolchain | ESP-IDF **v6.1** (with `idf.py` and esptool 5.x) |
| Host tools | Node.js (for `terser`), Python 3.10+ for source builds; prebuilt helper needs Python 3.9+ and esptool 4.8+ |
| Console | Switch 2, Civ VII **1.0.0 physical cartridge** (Switch 1 edition) |
| Keys | your own `prod.keys`, dumped from your Switch 1|
| Game state | `MULTIPLAYER → WIRELESS → CREATE GAME → HOST LOBBY` |

`prod.keys` is **never committed**. The app image contains no keys: the keys
are written to a separate `keys` partition by the flash helper. This is what
lets a prebuilt package be shared without console keys.

## Prebuilt package (recommended)

Release builds ship one package per chip-built target:

| Chip | Package name | Console / port |
|---|---|---|
| ESP32-S3 (default) | `Civ-Autoloader-esp32-<version>.zip` | USB-Serial/JTAG |
| ESP32-C3 | `Civ-Autoloader-esp32c3-<version>.zip` | USB-Serial/JTAG |
| ESP32-C6 | `Civ-Autoloader-esp32c6-<version>.zip` | USB-Serial/JTAG |
| ESP32-C2 | `Civ-Autoloader-esp32c2-<version>.zip` | UART0 bridge |
| ESP32-S2 | `Civ-Autoloader-esp32s2-<version>.zip` | UART0 bridge |
| ESP32 (classic) | `Civ-Autoloader-esp32-classic-<version>.zip` | UART0 bridge |

The user needs **Python 3.9+**, **esptool 4.8+** and their own `prod.keys`.
esptool 5.x needs Python 3.10+; on Python 3.9 pip installs esptool 4.8.x. Unzip
the package for their board and run the helper from that folder:

```sh
python3 -m pip install --upgrade "esptool>=4.8"
python3 flash_prebuilt.py --keys /path/to/prod.keys
```

The serial port is auto-detected; add `--port PORT` only if detection fails or
several ports are present (`--list-ports` prints detected ports). On
USB-Serial/JTAG boards the port is usually `ls /dev/cu.usbmodem*` on macOS or
`ls /dev/ttyACM*` on Linux; on UART0 boards look for `/dev/cu.usbserial*` /
`/dev/cu.SLAB_USBtoUART` / `/dev/cu.wchusbserial*` (macOS), `/dev/ttyUSB*` or
`/dev/ttyACM*` (Linux), or Device Manager -> Ports (COM & LPT) on Windows
(e.g. `COM5`). On macOS, `/usr/bin/python3` is 3.9 and works with esptool 4.8;
install Python 3.10+ from python.org or Homebrew if you want esptool 5.x.
The script uses the images next to it; it does not download anything. It
validates the package and keys, erases the chip, writes all images plus a
CRC-checked `keys.bin` at `0x390000`, and resets the board. Use `--check` to
validate without flashing and `--no-erase` only for an already-erased board.
`--merged PATH` writes a single merged image (with your keys) for Espressif
Flash Download Tool, web flashers, or other tools that flash one binary at
address `0x0`; do not share that image because it contains your keys. The
per-chip bootloader offset, flash settings and image offsets are also written
to `flash_config.json` in the package.

Manual offsets (same for all supported chips except the bootloader offset):

| Image | Address | File |
|---|---|---|
| Bootloader | `0x0` (S3/C3/C6/C2) or `0x1000` (ESP32/S2) | `bootloader.bin` |
| Partition table | `0x8000` | `partition-table.bin` |
| Firmware app | `0x10000` | `Civ-Autoloader-<tag>.bin` |
| Save template | `0x110000` | `blob_tpl.bin` |
| Installer blob | `0x290000` | `blob_apply.bin` |
| LDN keys | `0x390000` | `keys.bin` (generated from `prod.keys`) |

To create the zip from a local build:

```sh
python3 tools/make_package.py                 # S3: dist/Civ-Autoloader-esp32-<version>.zip
python3 tools/make_package.py --chip esp32s2  # dist/Civ-Autoloader-esp32s2-<version>.zip
```

## One-click build + flash

```sh
cd packages/installer/esp32
source /path/to/esp-idf/export.sh      # idf.py on PATH
python3 tools/build_and_flash.py \
    --keys prod.keys \
    --port /dev/cu.usbmodem1234 \
    --flash
# add --chip esp32c3 / esp32c6 / esp32c2 / esp32s2 / esp32 to target another chip
# (--port can be omitted to let esptool auto-detect the board)
```

`--cfs` defaults to `third_party/CivSwitchFS` and `--core` defaults to
`packages/userland/civswitch/core.js`.

What it does:

1. `blobs/keys.bin` from your `prod.keys` (`tools/make_keys_bin.py`); this is
   flashed into the `keys` partition, not compiled into the app;
2. `main/chat_payload.h` from `packages/userland/civswitch/core.js` + the UDP
   installer channel (`tools/make_payload.py`);
3. `blobs/blob_tpl.bin` (save template, base64) and `blobs/blob_apply.bin`
   (persistent save installer + compressed CFS stage, base64) via
   `tools/make_persist_blobs.py`;
4. `idf.py build`;
5. `esptool write-flash`: bootloader + partition table + app + blobs + keys.

By default `--flash` does a **full chip erase** first, then writes the
bootloader, partition table, app, blobs and keys. A partial flash can leave
stale blobs or a stale partition table behind, and the UDP installer then
stalls in a repair loop. Use `--no-erase` only for development iterations.

The `keys` partition is part of the partition table, so the first flash of this
layout must be a full one. A plain `tools/flash.py` app-only update on an old
partition table leaves the board without keys; `flash.py --all` or the prebuilt
script fixes it.

Options: `--no-erase` (skip the full chip erase), `--no-build` (regenerate
assets only), `--core path` (use a different `core.js`), `--port $ESPPORT`.

`--chip` defaults to `esp32s3`; non-S3 chips build into `build-<chip>/` with
their own `sdkconfig` and `sdkconfig.defaults.<chip>` (target, UART vs
USB-Serial/JTAG console, and smaller Wi-Fi buffers on RAM-constrained chips) so
an S3 build is never mixed with another target.

After flashing with the source-build helpers, **press RESET** on the board if it
does not reboot (a plain `hard-reset` can leave some USB-Serial/JTAG chips in
ROM download mode; the esptool 5 path on USB-Serial/JTAG chips uses
`watchdog-reset`). The prebuilt helper chooses version- and chip-appropriate
reset flags and reboots automatically where supported.

## Run it

The board's idle state is the hotspot. One BOOT press runs one install:

```text
power on -> N-Hole hotspot
         -> press BOOT -> LDN flow (scan, join, install) -> N-Hole
         -> ...
```

1. Power the board (USB power is enough; it does not need to be plugged into
   the console). It comes up as the `N-Hole` hotspot right away.
2. Start Civ VII and open `MULTIPLAYER → WIRELESS → CREATE GAME → HOST LOBBY`.
3. Press **BOOT once** (~50 ms is enough; it is not a long hold). The board
   leaves the hotspot and starts scanning.
4. The board scans, joins, authenticates and sends the payload automatically.
   It installs the **persistent autoloader save**: the save template plus the
   CivSwitchFS persist bootstrap. `Load Game` runs that bootstrap.

5. The console shows:

```text
Civ-Autoloader <version> by sean (build ...)
Running userland exploit...
...
Installer downloaded.
Installing Autoloader save...
...
Install finished
Restart Civ7 then Load Game
```

6. The board prints `N-Hole up: ssid=N-Hole ip=192.168.4.1` and is back in the
   hotspot.
7. Restart the game, choose **Load Game**, and load `XSTRIG.Civ7Save`.
   The save runs CivSwitchFS, prepares kaiHEN, and boots it.

Each install needs a fresh lobby, which means a fresh BOOT press. After the
save is installed, later runs only need Load Game.

### What BOOT does, and when

| State | BOOT press (~50 ms) |
|---|---|
| In the hotspot | leave the hotspot and run one LDN install |
| Scanning, **no lobby visible** | cancel the scan and go back to the hotspot |
| **In the lobby** (associated + authenticated) | **ignored** — the pass always runs to completion |
| Installing / streaming | **ignored** — the pass always runs to completion |

Once the board has joined a lobby the button does nothing at all: aborting in
the middle of the association or the payload stream is what wedges the console
side. If the join fails, or the lobby is closed while scanning for the next
round, BOOT is honoured again, so the board is never stuck scanning forever.

`N-Hole down: q=... served=... blocked=... nx=... http=.../...` is printed when
the hotspot stops, so every install starts with a summary of the previous
hotspot session on the serial log.

While `wait-log.py` is running, typing `ldn` in its terminal does the same as
the button, which is handy on a board whose BOOT button is hard to reach.

## N-Hole

After the LDN flow the radio becomes an open access point:

| Item | Value |
|---|---|
| SSID | `N-Hole` (open, no password) |
| Board address | `192.168.4.1` |
| Services | DNS on UDP `:53`, HTTP on TCP `:80` |
| Clients | up to 4 |

Join it from the console or a phone and use the board as the DNS server. The
policy is the one nanodns uses on the console:

| Query | Answer |
|---|---|
| `ctest.cdn.nintendo.net`, `ctest.srv.nintendo.net`, `conntest.nintendowifi.net` (and subdomains) | `192.168.4.1`; `:80` answers `200 OK` |
| any other `*.nintendo.*` / `*.nintendowifi.net` name | `0.0.0.0` (A), `::` (AAAA), or no data |
| everything else | `NXDOMAIN` |

The served hosts get the headers the console's connectivity check wants:

```text
HTTP/1.1 200 OK
X-Organization: Nintendo
Cache-Control: no-store
Content-Type: text/plain

ok
```

Two differences from the console plugin, both because the board is a standalone
hotspot:

- **No uplink.** nanodns forwards every non-Nintendo name to an upstream
  resolver, because the console keeps its normal internet connection. The
  board is AP-only, so forwarding would stall on an unreachable resolver and
  then time out; non-Nintendo names get `NXDOMAIN` immediately instead. This
  means N-Hole is not a general-purpose internet hotspot.
- **The served address is the AP's own address**, printed at start-up. The
  console plugin answers `127.0.0.1` because it runs on the console itself.

## SD card preparation

The ready-to-copy files live in `packages/sdcard/`. Run
`python3 packages/sdcard/stage.py`, then copy the **contents** of
`packages/sdcard/contents/` to the root of an **exFAT or FAT32** microSD card,
then insert the card into the console before starting:

```text
/hbmenu.nro
/kaihen/bin/bootstrap.bin   (or /kaihen/bootstrap.bin)
/kaihen/bin/ro/main
/kaihen/bin/hen/main
/kaihen/bin/game/main
/licenses/...
```

`hbmenu.nro`, `kaihen/lib`, `kaihen/system.json`, `kaihen/bin/attach/subsdk`,
`hen-options.txt` and OunceShell are optional; HEN startup does not fail
without them. The autoloader checks `bootstrap.bin` (either path), `ro/main`,
`hen/main` and `game/main`. If one is missing, the console reports it and
stops before booting kaiHEN; in dev mode the bridge stays available for
diagnosis. Before booting kaiHEN it caches the RO donor package at
`/kaihen/cache/ro-donor.nsp` (using `/kaihen/bin/ro/main` and the live RO
`main.npdm`); it does not write `/main` or `/main.npdm` at the SD root.

## How it works

```text
scan LDN advertisements (channels 1/6/11)
  → derive advertise_key from prod.keys (AES-ECB + SHA-256)
  → decrypt the advertisement (AES-CTR, SHA-256 verified) → server_random
  → data key (CCMP) = KDF(server_random + Civ VII passphrase)
  → associate to the hidden SSID (no 4-way handshake, keys installed manually)
  → LDN authentication (challenge HMAC-SHA256)
  → IP from the host's advertisement (169.254.x.y)
  → ARP warmup, FireCONN → NetWelcome
  → 19 chat messages (core.js + UDP receiver), 0.2 s apart
  → console evals the payload and binds UDP :9027
  → board streams the installer (template + apply JS) over LDN in one pass
  → console NAKs only the missing chunks; the board resends just those
  → console starts the installer as soon as the last chunk arrives
  → console writes XSTRIG.Civ7Save and commits
  → board swaps the radio to N-Hole (SoftAP + DNS sinkhole + HTTP)
  → restart, Load Game → CivSwitchFS → kaiHEN → hbmenu
```

## Layout

```text
packages/installer/esp32/
  CMakeLists.txt
  partitions.csv           app 1 MB + 2.5 MB storage + 256-byte keys (fits 4 MB)
  sdkconfig.defaults       shared defaults (S3 target/console)
  sdkconfig.defaults.<chip> per-chip target, console and memory overrides
  main/
    main.c                 scan/associate/auth/IP, drives civ7 + installer; BOOT/run loop
    civ7.c/.h              Civ VII LDN protocol (transport, FireCONN, NetChat)
    installer.c/.h         streams the installer over UDP :9027
    nhole.c/.h             N-Hole: SoftAP, DNS sinkhole, mini HTTP responder
    ldn_keys.c/.h          reads the LDN keys from the `keys` partition
    private_wifi.h         ESP-IDF v6.1 wpa_funcs ABI (no 4-way handshake)
  tools/
    build_and_flash.py     one-click (--chip selects the target, default esp32s3)
    esp_chips.py           supported chip metadata (offsets, console, package names)
    flash_prebuilt.py      user-facing: prebuilt zip + prod.keys -> board
    make_package.py        build dist/Civ-Autoloader-<chip>-<version>.zip + flash_config.json
    make_keys_bin.py       prod.keys -> blobs/keys.bin (gitignored)
    make_payload.py        packages/userland/civswitch/core.js -> main/chat_payload.h (gitignored)
    make_persist_blobs.py  persistent save -> blobs/ (default)
    make_cfs_blob.py       legacy optional current-session CFS blob
                           (not used by the default build)
    udp_loader.js          the UDP channel spliced into core.js
  blobs/                   generated
```

## Serial debug log

The LDN board mirrors the console-side loader log back over the same LDN UDP
channel. The board prints those lines on its serial console (USB-Serial/JTAG on
S3/C3/C6, UART0 on ESP32/S2/C2) as:

```text
console: Installing Autoloader save...
console: Install finished
console: Restart Civ7 then Load Game
console: AUTOLOADER: BUILD: ...
console: KAIHEN PREP: required SD files are present
console: AUTOLOADER: HEN: boot sequence complete
```

Read it from the PC while the console is running:

```sh
python3 tools/serial-log.py --port /dev/cu.usbmodem2101
```

To arm the log before entering the lobby and stop automatically at the end of a
run:

```sh
python3 tools/wait-log.py --port /dev/cu.usbmodem2101
```

`wait-log.py` exits on `Restart Civ7 then Load Game` or
`AUTOLOADER: kaiHEN installation complete` (success), or on the failure lines.
`--board-ready` additionally exits on `N-Hole up:`, i.e. as soon as the board is
back in the hotspot (it is off by default: that line also appears at power-on).
It writes the full run to `logs/autoloader-live.log` (repo root, gitignored); pass `--log` for a per-run file.
It reopens the port automatically when the board resets and USB-Serial/JTAG
re-enumerates, so start it before pressing RESET.

Use **one** serial reader at a time. Two `serial-log.py` processes on the same
`/dev/cu.usbmodem*` split/lose bytes; `wait-log.py` warns before opening if
`lsof` shows another reader.

This is the debug path when there is no network access; the board's own scanner
and the console payload logs share the same serial stream.

## Troubleshooting

| Symptom | Cause |
|---|---|
| `assoc attempt N did not associate` | lobby closed / wrong channel; re-create the lobby |
| `LDN authentication failed` | wrong `prod.keys` or the lobby changed |
| `no FireRPLY/NetWelcome` | the console left the lobby; restart the game |
| `UDP incomplete missT=...` | the board is re-sending; check `rx=` growth |
| `UDP repairing 96 chunk(s)` repeats | 96 is the per-round NAK cap; the console is missing at least 96 chunks every round. Full-flash the board (default) and reinstall the save. |
| `binding failed` / `udp bind failed` | port 9027 already in use in the game |
| `N-Hole failed to start` | radio did not leave LDN cleanly; press BOOT once to retry |
| Console shows nothing | the chat XSS did not render; check the lobby chat |
| Board not detected by esptool | hold BOOT, tap RESET, release BOOT; if several ports exist, pass `--port PORT` |
| `esptool 4.8 or newer is required` | upgrade with `python3 -m pip install --upgrade "esptool>=4.8"` (esptool 5.x needs Python 3.10+) |
| `flash_prebuilt.py` says package is for another chip | use the package matching the board (`esp32` = S3, `esp32c3`, `esp32c6`, `esp32c2`, `esp32s2`, `esp32-classic`) |
| Board ignores BOOT after boot | BOOT is held at reset -> ROM download mode; tap RESET to boot the firmware |
| Board did not react to BOOT | press for at least 50 ms; a shorter tap is ignored by design |

## Persistent autoloader save (Load Game)

`--cfs DIR` defaults to `third_party/CivSwitchFS`. The build packages:

```text
blobs/blob_tpl.bin    save template
blobs/blob_apply.bin  save installer + compressed CFS stage
```

The LDN UDP channel sends the template as `T<i>` chunks and the installer as
`J<i>` chunks. The console writes the autoloader save. Close the game, reopen
it, choose **Load Game**, and load `XSTRIG.Civ7Save`; the save runs:

```text
CivSwitchFS -> prepare kaiHEN -> boot kaiHEN
```

When it finishes, the console shows:

```text
AUTOLOADER: kaiHEN installation complete. You can close Civ7 now.
```

The save is offline: it does not wait for a network after the autoloader. The
same-session CFS stage is intentionally not used because it can freeze the
console.

The SD card must be inserted before Load Game. It must contain the kaiHEN boot
files listed under [SD card preparation](#sd-card-preparation), including
`bootstrap.bin`, `ro/main`, `hen/main` and `game/main`. Without the card or a
required file, the FS stage still completes and the console reports the missing
kaiHEN files; no SD log is written before kaiHEN starts.

`kaihenAuto` is true by default. For manual testing, set `devMode` to `true`
in `third_party/CivSwitchFS/src/core/autoloader.mjs`, rebuild, and reflash.

## Notes

- `prod.keys` and everything derived from it (`blobs/keys.bin`) stay offline.
  The app image itself contains no keys.
- The installer blob contains the pristine save template from the CivSwitchFS
  persist build; it is regenerated from the repo, not copied around.
- The board never joins your Wi-Fi in this firmware; the station side is only
  used for the LDN association. After the run it is an AP called `N-Hole`.
- N-Hole is not an internet hotspot: it has no uplink, so only the Nintendo
  names above are answered (see [N-Hole](#n-hole)).

## Credits & license

This firmware ports the local-wireless path from these projects. Their licenses
apply to the ported parts; check them before redistributing a binary:

| Project | What was used | License |
|---|---|---|
| [CivSwitch](https://github.com/Gezine/CivSwitch) | payload, save template, installer design | MIT |
| [CivSwitchLDN](https://github.com/ItsNerisma/CivSwitchLDN) | LDN/Civ VII protocol flow, constants | GPL-3.0-only |
| [Kinnay LDN](https://github.com/kinnay/LDN) | key derivation, advertisement/auth format | GPL-3.0 |
| [pokeldn](https://github.com/Decryptu/pokeldn) | ESP32 `wpa_funcs` patch for handshake-less association | AGPL-3.0 |

Because the LDN transport is ported from GPL-3.0/AGPL-3.0 projects, this
firmware package is distributed under **GPL-3.0** (and the pokeldn-derived part
under **AGPL-3.0**), not the repository's MIT license. The JavaScript payloads
remain MIT.

`prod.keys` is never part of this repository. Before sharing a tree that was
built on your own console, delete `blobs/` (it contains `keys.bin`) and
`build/`.
