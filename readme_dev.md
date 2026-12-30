# Civ-Autoloader — developer guide

[English](readme_dev.md) | [简体中文](readme_dev.zh-CN.md) | [User guide](README.md)

![Civ-Autoloader stage two finished](docs/images/stage-two-finished.jpg)

This is the detailed build and internals guide. For the quick install flow with
the release package, see [`README.md`](README.md).

Autoloader for **Civilization VII** on Switch 2.

A host joins the game's local-wireless (LDN) lobby and installs one save file.
On the next **Load Game**, that save boots kaiHEN automatically.

There are two stages, and they run in different game sessions:

```text
Stage 1 — install (one time)
  host (ESP32 / Switch 1 / Linux)
    -> LDN lobby -> chat payload -> userland exploit
    -> UDP :9027 -> save template + save installer
    -> overwrites the save

Stage 2 — autoload (every Load Game)
  Civ VII -> Load Game -> userland -> FS exploit
    -> prepare kaiHEN -> boot kaiHEN
    -> hold R on any Switch 1 or Switch 2 game to start hbmenu
```

The two stages are separate processes. Civ VII restarts between them, so the
stage-two panel is built from scratch and the two stages have their own
progress bar.

## Why Civ-Autoloader

- **No PC at the save install or at runtime.** An ESP32-family board (ESP32-S3
  tested; C3/C6/C2/S2/classic ESP32 supported) or a Switch 1 NRO installs the
  save over local wireless. After that, `Load Game` runs the
  whole chain on the console: no PC, no TCP listener, no 90DNS setup.
- **Switch 1 and Switch 2 games.** The bundled HEN includes the Switch 1 title
  support: hold R while opening either a Switch 1 or a Switch 2 game and hbmenu
  opens. Stock HEN only armed Switch 2 titles.
- **N-Hole fake network.** The ESP32 becomes an open hotspot with a Nintendo-
  aware DNS sinkhole and HTTP responder. Civ VII stays responsive offline, the
  console is kept off the internet, and a PC can join the same fake LAN for FTP.
- **One panel for both stages.** The same info+ log surface, milestones, local
  time, and 100% bar in stage one and stage two; `--debug-ui` adds debug lines
  and overlay detail.
- **Automatic timing learning.** The working wave schedule is recorded and
  reused on the next boot; no manual delay tuning.
- **Semi-untethered.** The save and HEN survive until the console restarts; no
  dongle or PC stays attached.
- **Four installers.** ESP32 family (fully offline), Switch 1 homebrew NRO
  (LDN), Switch 2 NRO (S2, direct save update through kaiHEN's FS access), and
  a Linux LDN entry.
- **One-click build and flash.** `build_and_flash.py` assembles the payloads and
  blobs, builds the firmware, and flashes with a full chip erase by default.

## Status

| Entry | Host | Status |
|---|---|---|
| **ESP32-S3** | fully offline board | **tested** — full auto, offline, Switch 2 23.0.1 |
| **ESP32-C3/C6/C2/S2/ESP32** | same firmware, `--chip <chip>` | build-supported (flash offsets/console per chip) |
| **Switch 1 NRO** | second console | **tested** — Switch 2 23.0.1 |
| **Linux PC** | Linux + Wi-Fi radio | **tested** — Linux LDN fixes |

The ESP32 path has completed the whole chain — install, `Load Game`,
CivSwitchFS, kaiHEN, hbmenu — and the panel now shows the console's local
time. The Switch 1 NRO uses the same save and the same protocol over LDN.

## What you need

| Item | Notes |
|---|---|
| Console | Switch 2, firmware **23.0.1** |
| Game | Civilization VII **1.0.0 physical cartridge** |
| Host | an ESP32-S3/C3/C6/C2/S2/ESP32 board (4 MB or more flash), **or** a Switch 1 with homebrew, **or** Linux with a Wi-Fi radio |
| Keys | your own `prod.keys` (ESP32 and Linux only; the NRO does not need them) |
| SD card | **microSD Express** recommended; microSD also works. Use exFAT if the firmware supports it, otherwise FAT32. |

The SD card is required for kaiHEN (`hbmenu.nro`, `kaihen/`). Without it the
FS stage still completes, but kaiHEN preparation stops with an on-screen
message that names the missing files.

The ESP32 firmware uses a compact partition layout that fits **4 MB flash**, so
the same layout runs on any supported module with 4 MB or more quad SPI flash:
ESP32-S3 (for example ESP32-S3-WROOM-1/1U N4, N8, N16, and R2/R8 PSRAM
variants), ESP32-C3, ESP32-C6, ESP32-C2, ESP32-S2, and classic ESP32. PSRAM is
disabled and unused, so R2/R8 modules behave like PSRAM-less modules. The board
needs the BOOT button on GPIO0. S3/C3/C6 use the native USB-Serial/JTAG console
and flashing port; ESP32/S2/C2 have no USB-Serial/JTAG and use UART0 with a
USB-UART bridge (the ESP32-S2 native USB-OTG port is not a flasher port), with
reduced Wi-Fi buffers in `sdkconfig.defaults.<chip>` for DRAM headroom.
Octal-flash S3 modules such as ESP32-S3-WROOM-2 are not covered by this build.

## Quick start — ESP32

### 1. Prepare the SD card

```sh
python3 packages/sdcard/stage.py
```

Copy the **contents** of `packages/sdcard/contents/` to the root of the SD
card, then insert it into the Switch 2. The files are:

```text
/hbmenu.nro
/kaihen/bootstrap.bin
/kaihen/bin/hen/main
/kaihen/bin/ro/main
/kaihen/bin/game/main
/kaihen/hen-options.txt
/licenses/...
```

`kaihen/hen-options.txt` and `licenses/`. Insert the card into the Switch 2
**before** `Load Game`.

### 2. Flash the board

**Prebuilt package (recommended).** Download the package for your board
(`Civ-Autoloader-esp32-<version>.zip` for S3; `esp32c3`, `esp32c6`, `esp32c2`,
`esp32s2`, or `esp32-classic` for the other targets) from the release, unzip
it, and run the flash helper from that folder. You need **Python 3.9+** and
**esptool 4.8+** (`python3 -m pip install --upgrade "esptool>=4.8"`; esptool
5.x needs Python 3.10+):

```sh
python3 flash_prebuilt.py --keys /path/to/prod.keys
```

The script uses the images next to it; it does not download anything. The
package contains no keys. The script erases the chip, writes the prebuilt
firmware, and writes your keys into a separate `keys` partition. You do not
need ESP-IDF or Node.js for this path. The serial port is auto-detected; add
`--port PORT` only if detection fails or several serial ports are present
(`--list-ports` lists ports). On USB-Serial/JTAG boards (S3/C3/C6) use
`ls /dev/cu.usbmodem*` (macOS) or `ls /dev/ttyACM*` (Linux); on UART0 boards
(ESP32/S2/C2) use `/dev/cu.usbserial*` / `/dev/cu.SLAB_USBtoUART` /
`/dev/cu.wchusbserial*` (macOS), `/dev/ttyUSB*`, or Device Manager on Windows
(e.g. `COM5`). Use `--check` to validate without flashing. `--merged full.bin`
creates a single image (including keys) for Espressif Flash Download Tool or
web flashers.

**From source.** Put your own `prod.keys` at
`packages/installer/esp32/prod.keys` (gitignored), then:

```sh
source /path/to/esp-idf/export.sh
cd packages/installer/esp32
python3 tools/build_and_flash.py --keys prod.keys \
  --port /dev/cu.usbmodemXXXX --flash
# add --chip esp32c3 / esp32c6 / esp32c2 / esp32s2 / esp32 for other chips
```

`build_and_flash.py` does everything in one run: generates `blobs/keys.bin`,
assembles the chat payload, rebuilds the persist save blobs, builds the
firmware, and flashes the app + installer + keys. Use `--no-build` to skip
`idf.py`, or `--flash` alone to write an existing build.

For a normal release build leave `CIV7_HOLD_LOBBY` off. A debug build can be
made with `--debug` (`-DCIV7_HOLD_LOBBY=ON`): the board then stays in the lobby
after the pass so console log lines keep arriving over LDN, and **BOOT** leaves
the lobby.

### 3. (optional) Join N-Hole

Join the `N-Hole` hotspot from the Switch 2. Civ VII runs faster on the fake
network and stays offline. The board leaves the hotspot while it runs an
install, so rejoin it after the board returns.

### 4. Install the save

1. On the Switch 2: start Civ VII, then
   `MULTIPLAYER -> WIRELESS -> CREATE GAME -> HOST LOBBY`. Leave the lobby open.
2. Power the board (USB power is enough). It comes up as the **N-Hole**
   hotspot.
3. Press **BOOT once** (a ~50 ms tap is enough; it is not a long hold). The
   board leaves the hotspot, scans, joins the lobby, sends the payload, and
   streams the save over UDP 9027.
4. Wait for the console to show:

   ```text
   Install finished
   Restart Civ7 then Load Game
   ```

   The board prints `N-Hole up: ...` when it is back in the hotspot. In a debug
   build it stays in the lobby until BOOT is pressed again.

5. **Close Civ VII completely**, start it again, choose **Load Game**.

### 5. Watch stage two

The screen switches to the autoloader panel and runs:

```text
Civ-Autoloader <version> by sean (build ...)
Preparing file-system access...
...
Preparing kaiHEN...
Loading kaiHEN...
kaiHEN booted.
Autoloader finished. You can close Civ7 now.
```

The bar ends green at 100% and the header says `finished`. The game closes
cleanly by itself; hold R while opening a game, and hbmenu comes up.

## N-Hole: the ESP32's fake network

N-Hole is the board's second job, independent of the save installer. After an
LDN pass the radio becomes an open Wi-Fi access point:

| Item | Value |
|---|---|
| SSID | `N-Hole` (open, no password) |
| Board address | `192.168.4.1` |
| Services | DNS on UDP `:53`, HTTP on TCP `:80` |
| Clients | up to 4 |

It is the board's idle state: power-on comes up there, and every install
returns to it.

**A fake internet for Civ VII.** The board answers Nintendo's connectivity
hosts (`ctest.cdn.nintendo.net`, `ctest.srv.nintendo.net`,
`conntest.nintendowifi.net`) with `200 OK`, other `*.nintendo.*` names with
`0.0.0.0`, and every other name with NXDOMAIN. Civ VII sees a working
connectivity check instead of waiting on an unreachable internet, so its
menus, lobby and save loading stay responsive. Cloud saves are unavailable by
design.

**The Switch 2 is kept off the internet.** N-Hole has no uplink: DNS is a
sinkhole and no traffic is forwarded. That is deliberate — the console stays
offline while the autoloader runs.

**The same fake LAN is usable from a PC.** Join `N-Hole` from the computer and
reach the console's services on that LAN. The board itself is `192.168.4.1`.
The AP has no internet uplink, so keep the computer's normal connection on
another interface if you need the internet at the same time.

To go back to the board's LDN mode, press **BOOT** once; it leaves N-Hole and
starts one install, then returns. In a debug build (`CIV7_HOLD_LOBBY`) the
board stays in the lobby after the pass until BOOT is pressed, so N-Hole does
not come back automatically.

## Switch 1 homebrew

A hacked switch 1 console runs the installer as homebrew, so no PC and no `prod.keys`
are needed. Both consoles must be close together (local wireless only).

Build:

```sh
cd packages/installer/switch1
export DEVKITPRO=/path/to/devkitpro

# Rebuild the embedded payloads, then the NRO.
python3 tools/generate_assets.py
make

# Or compile with the assets already checked in:
# python3 tools/generate_assets.py --no-build && make
```

Output: `Civ-Autoloader-S1.nro`. Copy it to the **Switch 1** SD card:

```text
/switch/Civ-Autoloader-S1.nro
```

Launch it from the Album (applet mode). The app shows:

```text
Civ-Autoloader-S1 <version>
press R: install autoloader (kaiHEN)
```

| Button | Save | What `Load Game` does next |
|---|---|---|
| **R** | autoloader save | CivSwitchFS -> prepare kaiHEN -> boot hbmenu (the autoloader panel) |

With a lobby already joined, pressing **R** installs immediately. With no
lobby joined, **R** scans immediately: when exactly one LDN room is visible it
joins and installs without further input (check that it is the Civ VII room).
When several rooms are visible, the action stays armed: pick one with Up/Down
and press **A**. For a manual scan, press **X**, choose with Up/Down, press
**A** to join, then **R** to install.

The NRO blocks with instructions if `ldn_mitm` is resident, and refuses
application mode (hold-R title override) unless the overridden title is Civ VII
itself.

## Switch 2 NRO (S2)

The S2 entry is the graphical save updater for a console that already runs
kaiHEN. It does not join an LDN lobby: it is launched as a title override of
any game, opens the game's save FS through kaiHEN's FS patches, and writes the
embedded save.

```sh
cd packages/installer/switch2
export DEVKITPRO=/path/to/devkitpro
export PATH=$DEVKITPRO/devkitA64/bin:$DEVKITPRO/tools/bin:$PATH
make
```

Output: `Civ-Autoloader-S2.nro`. Copy it to the **Switch 2** SD card:

```text
/switch/Civ-Autoloader-S2.nro
```

In hbmenu, hold **R** on a game tile and choose the NRO. On launch it
enumerates the console accounts (`accountListAllUsers`, with `acc:su` and
last-opened-user fallbacks) and asks which user to open; each user has a
separate Civ VII save. After selection it reads that user's
`XSTRIG.Civ7Save`, shows its size and the save FS free/total space, and looks
for the `XSSP:` autoloader marker.

The ready screen offers:

- **A** — write the normal autoloader save
- **X** — write the manual-payload save (development/debugging only)
- **Y** — backups: create, browse, restore, delete
- **+** — exit

For a regular save, A/X first opens a backup prompt: **A** copies the save to
`/Civ-Autoloader-S2/<timestamp>/XSTRIG.Civ7Save` on the SD card and continues;
**X** explicitly writes without a backup; **B** cancels. An autoloader save
skips the prompt, but the Backups screen still offers `Create backup now`.

The normal save is written to `XSTRIG.Civ7Save.tmp`; the old save is moved to
a transient `XSTRIG.Civ7Save.bak`, the temp is renamed, and the commit
follows. A failed rename or commit restores the old save. The transient `.bak`
is removed on success; backups live only on the SD card.

The Backups screen scans `/Civ-Autoloader-S2` for timestamped directories,
shows each backup's time and size, and supports restore and recursive delete.
Restoring validates the `CIV7` header and rewrites the save through the same
temp/rename/commit path.

The manual save (`data/manual-save.bin`) is built from
`stage/manual-stage.js`, the `--manual-payload` listener. It waits on TCP
`:9026` after `Load Game`; send `stage/tcp-payload.js` with
`packages/userland/tools/tcp-payload.py`. It is deliberately behind **X** and
labelled development/debugging in the UI.

The NRO builds against **libounce** (`libounce/switch2_rules`,
`-lounce_core`), so it is native Switch 2 homebrew. The UI uses the same stack
as `ns2-lang-tool`: `pl:u` shared fonts, `stb_truetype`, and a linear RGBA
framebuffer with a 1280x720 logical canvas.
`source/logo_rgba.h` is generated from `logo.png` (256x256, premultiplied
BGRA); `icon.jpg` is the logo with `Civ-Autoloader` underneath.

## Linux PC

Requirements: real Linux (not WSL), one Wi-Fi radio with nl80211,
NetworkManager, Python 3.12+, `libcap2-bin`.

```sh
cd packages/installer/linux
npm install                 # creates ldn/.venv, asks sudo for setcap
cp /path/to/prod.keys prod.keys
node index.js --verbose
```

Keep the Civ VII wireless lobby open. The script releases the Wi-Fi radio,
joins the lobby over LDN, sends the chat payload, streams the save over UDP
9027, and restores networking. Then close Civ VII, reopen it, and `Load Game`.

The Linux entry builds and shares the protocol code. A contributor completed
an install on hardware with the LDN fixes merged on 2026-11-29.

## Build from source

### Prerequisites

- ESP-IDF **v6.1** (with `idf.py` and `esptool` 5.x) for the ESP32 firmware
- Node.js 20+ and npm
- Python 3.10+ for source builds (prebuilt flash helper: Python 3.9+ / esptool 4.8+)
- devkitPro + libnx for the Switch 1 NRO
- A microSD card prepared with `packages/sdcard/stage.py`

### Submodules and Node dependencies

```sh
git submodule update --init --recursive

(cd third_party/CivSwitchFS && npm ci)
(cd packages/userland && npm ci)
```

`third_party/CivSwitchFS` is the FS elevation payload and the autoloader
overlay. `third_party/kaihen` is the HEN/RO/bootstrap runtime; it is already
staged into `packages/sdcard/contents/` by `stage.py`, so you only rebuild it if
you change the native side.

The game-side CivSwitch loader is vendored in this repository at
`packages/userland/civswitch/core.js`; there is no `third_party/CivSwitch`
submodule any more.

### ESP32

```sh
source /path/to/esp-idf/export.sh
cd packages/installer/esp32
cp /path/to/prod.keys prod.keys        # gitignored, never commit it
python3 tools/build_and_flash.py --keys prod.keys
# other targets: add --chip esp32c3 / esp32c6 / esp32c2 / esp32s2 / esp32
```

Supported chips are `esp32s3` (default), `esp32c3`, `esp32c6`, `esp32c2`,
`esp32s2`, and classic `esp32`. Non-S3 targets build into `build-<chip>/` with
`build-<chip>/sdkconfig` and `-DSDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.defaults.<chip>`,
so they never clobber the S3 build.

Outputs:

```text
blobs/blob_tpl.bin        save template (u32 length + base64)
blobs/blob_apply.bin      save installer + compressed CFS stage
blobs/keys.bin            LDN keys for the `keys` partition
build/esp32-ldn-civ7.bin  firmware image (or build-<chip>/esp32-ldn-civ7.bin)
```

To flash an existing build without rebuilding:

```sh
python3 tools/flash.py                  # app + installer (default esp32s3)
python3 tools/flash.py --chip esp32s2   # flash from build-esp32s2/
python3 tools/flash.py --all            # also bootloader, partition table, template, keys
```

`flash.py` refuses to run while another process (a serial reader) holds the
port, because a reader and the flasher cannot share `/dev/cu.usbmodem*`.

### Switch 1 NRO

```sh
cd packages/installer/switch1
export DEVKITPRO=/path/to/devkitpro
python3 tools/generate_assets.py      # version.h + chat/persist assets
make clean all
```

`generate_assets.py` produces:

```text
source/version.h                    version from packages/userland/version.json
source/chat_payload.h               core.js + UDP :9027 receiver
source/installer_payload.h          CivSwitchFS persist bootstrap (R)
data/save_template.bin              pristine save template
```

The NRO's `.nacp` version also comes from `packages/userland/version.json`.
After changing the version, rerun `generate_assets.py` and `make`; `main.c`
includes `source/version.h`.

### Debug build

Normal builds keep the panel at info+ and filter the overlay to its milestones.
For a diagnostic run, add `--debug-ui`:

```sh
python3 tools/build_and_flash.py --keys prod.keys --debug-ui \
  --port /dev/cu.usbmodemXXXX --flash
# or, for an existing persist build:
cd third_party/CivSwitchFS && CIV_DEBUG_UI=1 node tools/persist-build.mjs
```

The flag writes `__CIV_DEBUG_UI__` into both payloads; `core.js` maps it to
`__AUTOLOADER_DEBUG__`, so the panel shows debug lines (dim) and the overlay's
address-level detail. It is a build choice, not an input gesture.

### Version and build stamps

`packages/userland/version.json` is the single source of truth:

```json
{"version": "1.7.9 beta"}
```

It feeds the chat payload banner, the persist payload banner, the NRO banner,
and the NRO `.nacp`. The build stamp comes from `CIV_BUILD_UTC`;
`build_and_flash.py` sets one stamp for both payloads so the two stages report
the same time. `generate_assets.py` does the same for the NRO.

## What gets installed

The installer writes one file, `XSTRIG.Civ7Save`, and **replaces every
Civilization VII single-player save**. Back them up first. The save is the
hand-off point; the same-session CFS stage is intentionally not used because
running CFS immediately after the save install can freeze the console.

A clean install is sometimes required. If `Load Game` never reaches the
autoloader, wipe the game data first:

1. `System Settings -> Data Management -> Quick Delete` (under **Software
   Data**) and delete the **Civ VII** software data.
2. In the same menu, open **Save Data** and delete the Civ VII save data too.
3. Start the game and create a fresh wireless lobby.
4. Run the install for your entry.
5. Restart the game completely, then `Load Game`.

Deleting only the save is often not enough; the software data is the step
people skip.

## Logs and diagnostics

All run logs go to the repository's `logs/` directory, which is gitignored.
The tools create it on demand:

```text
logs/autoloader-live.log      wait-log.py, console.py, wait_ready.py (shared)
logs/serial-run.log           serial-record.py
logs/serial-live.log          read-serial.py (appends)
```

`packages/installer/esp32/build/log/` is ESP-IDF's own build log. It stays under
`build/`, which is gitignored; it is not a run log.

### Serial console

```sh
cd packages/installer/esp32
python3 tools/read-serial.py                 # live, also appends logs/serial-live.log
python3 tools/wait-log.py --port /dev/cu.usbmodem2101
python3 tools/console.py tail 30             # last lines of the live log
```

`wait-log.py` exits on the stage-one success line (`Restart Civ7 then Load
Game`), the stage-two success line, or the failure lines. It reopens the port when the board resets and
USB-Serial/JTAG re-enumerates. Use **one** serial reader at a time.

`console.py` sends bridge commands and shows the new log lines:

```sh
python3 tools/console.py send "dev on"
python3 tools/console.py run "dev on" "launchloop:180" "henboot:240"
```

### Stage-two TCP log (manual payload mode)

The embedded save does not open a TCP port; it runs the payload immediately and
the only output is the screen. For development, build the manual payload and
send it from the PC:

```sh
# 1. Build the listener + payload (from the repository root)
(cd third_party/CivSwitchFS && node tools/persist-build.mjs --manual-payload)

# 2. Put the listener into the save blobs
(cd packages/installer/esp32 && python3 tools/make_persist_blobs.py --no-build)
python3 tools/flash.py

# 3. After Load Game, the save prints "Awaiting payload at <ip>:9026"
python3 packages/userland/tools/tcp-payload.py <console-ip> \
  --out logs/stage2.log
```

The console sends `<level>:<text>` lines back over the same socket. The client
must **not** half-close its write side: the loader reads a 4-byte little-endian
length, then exactly that many bytes, so the end of the message is explicit.
The body starts with a format byte (`0` = plain JS, `1` = raw deflate). `--raw`
sends plain JS; `--watch` keeps retrying until the listener appears; `--resend`
is not recommended (one run per connection).

### Log levels

Every line carries one of:

```text
debug   development channel only (serial / TCP); never on the panel
info    on screen, plain
stage   on screen, amber; a step in progress
ok      on screen, green; a result
err     on screen, red
```

The producer declares the level at the call site. The panel hides `debug`; the
serial relay and the stage-two socket carry everything. An unmarked line is
developer detail and is treated as `debug`, which is how the per-wave timing
tables stay out of the panel.

A red line is not necessarily the end of the run: a rejected chunk, a failed
attempt, or a listener setup failure is retried. The panel ends red only on the
explicit stop lines (`Stopped after ...`, `kaiHEN prepare failed`, `HEN: auto
failed`, `PAYLOAD ERROR`, `EXCEPTION`, and the stage-one install failures).

## Automatic timing learning

The save carries a 60-byte timing record in a ` XCFG:1:<120 hex>` segment
(role delays, guard delays, a win counter, and a CRC32). It is installed
zeroed.

- On a successful canary flip, the schedule the winning attempt ran with is
  written into the record:
  `TIMING: winning schedule recorded for the next boot`.
- On the next boot, the record is read before the race:
  `TIMING: recorded schedule loaded (win N); starting from it.`
  and `Using the recorded race timing schedule (win N).`
- A missing, corrupt, out-of-range, or non-monotonic record is ignored and the
  built-in table is used. Recording is best-effort and never blocks a
  successful run.
- Reinstalling the save resets the record to zero.

## Manual payload mode vs embedded mode

| | Embedded (default) | Manual (`--manual-payload`) |
|---|---|---|
| Stage in the save | payload embedded | listener only |
| Save bootstrap | installs the save | installs the save |
| Payload on the wire | none (already in the save) | sent by `tcp-payload.py` (deflated by default) |
| TCP `:9026` | not opened | listener waits for a payload |
| Logs | screen only | screen + TCP socket |
| Use | release / full auto | development, debugging a payload |

The embedded build inserts the standalone at the top of `remote_js_loader()`
and `return`s before the listener loop. The manual build leaves the listener
running; `tcp-payload.py` supplies the payload and receives the log.

The manual build **replaces** `dist/persist/`. Before building a release save,
run `node tools/persist-build.mjs` again (no flag) so the embedded standalone is
back in `dist/persist/`, then rebuild the blobs.

The startup buffer is `MAXSIZE = 500 KiB` in both builds and is part of the
heap layout the exploit is calibrated against. `MAX_PAYLOAD_BYTES = 500000` in
the bundler matches it. Do not grow either without a full hardware run; the
build warns above 480 KB and fails above 500 KB.

## Troubleshooting

| Symptom | What to check |
|---|---|
| `Stopped after N attempts ... Reason: ...` | the FS race did not qualify. Restart Civ VII before another run; the elevated handle changes the heap the race is calibrated against. |
| `kaiHEN prepare failed: SD card is missing ...` | copy `packages/sdcard/contents/` to the card root and reinsert it. |
| `HEN: auto failed: ...` | check `/kaihen/bin/hen/main`, `/kaihen/bin/ro/main`, `/kaihen/bin/game/main`, and `/kaihen/bootstrap.bin`. |
| `This game session already ran the autoloader` | one exploit per game session; restart Civ VII. |
| `Awaiting payload at ...` (manual mode) | run `tcp-payload.py` against that IP; use `--watch` if you started it too early. |
| Panel never appears, screen stays on the leader portrait | the payload did not reach the panel mount; check the build/version on the serial log. |
| `UDP repairing 96 chunk(s)` repeats | 96 is the per-round NAK cap, not the total. The console is missing at least 96 chunks every round. Full-flash the board (default) and reinstall the save; if it persists, check the board's serial for `chunk ... corrupt in flash` and whether `rx=` grows. A few repair rounds are normal. |
| `Timed out repairing installer chunks` (NRO) | a chunk did not arrive; restart the game and repeat. Check that the consoles are close together. |
| `flash.py` says the port is in use | stop `read-serial.py` / `wait-log.py` / any serial monitor; one reader only. |
| Board is stuck in N-Hole | it is the idle state. Press **BOOT** once for a run; a debug build stays in the lobby until BOOT. |

The board's serial log is the complete record, including lines the console's UI
never shows. Start `read-serial.py` or `wait-log.py` **before** entering the
lobby.

## Known limitations

- **All single-player saves are replaced** by the installer.
- **The embedded build has no TCP log.** Use the screen or a manual build.
- **The Linux entry is tested** on hardware with the LDN fixes.
- **The heap layout is calibrated.** The 500 KiB payload buffer, the worker
  roles, and the timing table are part of the exploit; changes need a full run.
- **The NRO needs `ldn_mitm` removed** and applet mode (or a Civ VII title
  override).

## Project layout

```text
packages/
  installer/
    esp32/               ESP-IDF firmware (tested entry)
    switch1/       Switch 1 homebrew entry (LDN)
    switch2/                 Switch 2 NRO (GUI, direct save update)
    linux/               Linux PC entry
    build-payload.js     shared chat payload assembler
    list-engines.js      reads every engine.json
  userland/
    lib/                 log protocol, pipeline, and panel
    civswitch/core.js    vendored game-side userland loader
    civswitch/installer-creator/  vendored save installer helpers
    version.json         the one version string
  sdcard/                SD card staging and pinned prebuilt binaries
  fs/ kaihen/ orchestrator/   notes for the stage pipeline
third_party/
  CivSwitchFS/           FS elevation + autoloader overlay
  kaihen/                HEN / RO / bootstrap
docs/                    architecture, build, divergence, compatibility
logs/                    run logs (gitignored, created on demand)
```

Each transport declares itself in an `engine.json`:

```sh
node packages/installer/list-engines.js
```

```text
id         name                                   platforms              port  status   tested
esp32-ldn       ESP32 board over local wireless        esp32s3,esp32c3,esp32c6,esp32c2,esp32s2,esp32  9027  present  yes
linux-ldn  Linux PC over local wireless           linux-x64,linux-arm64  9027  present  no
switch1-ldn    Switch 1 homebrew over local wireless  switch1-homebrew       9027  present  no
```

## License

The original JavaScript payloads and tooling are MIT. The ESP32 firmware's LDN
transport is ported from GPL-3.0-only / AGPL-3.0 projects, so
`packages/installer/esp32` is distributed under GPL-3.0 (and the pokeldn-derived
part under AGPL-3.0). Third-party components keep their own licenses; see
`THIRD_PARTY_NOTICES.md` and `packages/sdcard/licenses/`.
