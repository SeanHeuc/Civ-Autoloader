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

- **No PC at the save install or at runtime.** The ESP32-S3 board or a Switch 1
  NRO installs the save over local wireless. After that, `Load Game` runs the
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
- **Three transports.** ESP32-S3 (fully offline), Switch 1 homebrew NRO, and a
  Linux LDN entry (builds; hardware test pending).
- **One-click build and flash.** `build_and_flash.py` assembles the payloads and
  blobs, builds the firmware, and flashes with a full chip erase by default.

## Status

| Entry | Host | Status |
|---|---|---|
| **ESP32-S3** | fully offline board | **tested** — full auto, offline, Switch 2 23.0.1 |
| **Switch 1 NRO** | second console | **tested** — 1.0 beta, Switch 2 23.0.1 |
| **Linux PC** | Linux + Wi-Fi radio | builds; not tested on hardware yet |

The ESP32 path has completed the whole chain — install, `Load Game`,
CivSwitchFS, kaiHEN, hbmenu — and the panel now shows the console's local
time. The Switch 1 NRO uses the same save and the same protocol over LDN; the
1.0 beta NRO has also completed the chain on hardware.

## What you need

| Item | Notes |
|---|---|
| Console | Switch 2, firmware **23.0.1** |
| Game | Civilization VII **1.0.0 physical cartridge** |
| Host | an ESP32-S3 (16 MB flash), **or** a Switch 1 with homebrew, **or** Linux with a Wi-Fi radio |
| Keys | your own `prod.keys` (ESP32 and Linux only; the NRO does not need them) |
| SD card | **microSD Express** recommended; microSD also works. Use exFAT if the firmware supports it, otherwise FAT32. |

The SD card is required for kaiHEN (`hbmenu.nro`, `kaihen/`). Without it the
FS stage still completes, but kaiHEN preparation stops with an on-screen
message that names the missing files.

The ESP32 firmware is built for the **ESP32-S3 with 16 MB flash**. PSRAM is
disabled, so the R8/R2 PSRAM on the module is unused; any 16 MB flash S3
module is sufficient. 8 MB and 4 MB modules are not supported by the current
build; they would need a rebuild with a different flash size (and, for 4 MB, a
smaller partition table). **ESP32-S2 is not supported**: the firmware targets
the S3, and the S2 has no USB Serial/JTAG console and only one core.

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

`kaihen/plugins/ftpd.nso` is optional (an FTP server on port 5000). Insert the
card into the Switch 2 **before** `Load Game`.

### 2. Flash the board

**Prebuilt package (recommended).** Download `flash_prebuilt.py` from the
repository (or unzip `civ-autoloader-esp32-<version>.zip` from the release),
then:

```sh
python3 -m pip install esptool
python3 flash_prebuilt.py --keys /path/to/prod.keys \
  --port /dev/cu.usbmodemXXXX
```

By default the script checks GitHub for the latest release and downloads its
ESP32 zip, so you do not have to pick a version by hand. Add `--local .` to use
the images in the current folder instead (offline), or `--tag v1.0-beta` to pin
a release.

The package contains no keys. The script erases the chip, writes the prebuilt
firmware, and writes your keys into a separate `keys` partition. You do not
need ESP-IDF or Node.js for this path. On Windows the port looks like `COM5`;
omit `--port` to let esptool auto-detect it. Use `--check` to validate without
flashing.

**From source.** Put your own `prod.keys` at
`packages/firmware/esp32/prod.keys` (gitignored), then:

```sh
source /path/to/esp-idf/export.sh
cd packages/firmware/esp32
python3 tools/build_and_flash.py --keys prod.keys \
  --port /dev/cu.usbmodemXXXX --flash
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
Civ-Autoloader v1.0 beta by sean (build ...)
Preparing file-system access...
...
Preparing kaiHEN...
Loading kaiHEN...
kaiHEN booted.
Autoloader finished. You can close Civ7 now.
```

The bar ends green at 100% and the header says `finished`. Close Civ7 and press R while open a game, and hbmenu comes up.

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
reach the console's services on that LAN, for example the console's FTP server
(`ftpd`, usually port `5000`) for copying saves, screenshots or homebrew files.
The console's address on `192.168.4.0/24` is shown by its ftpd screen; the
board itself is `192.168.4.1`. The AP has no internet uplink, so keep the
computer's normal connection on another interface if you need the internet at
the same time.

To go back to the board's LDN mode, press **BOOT** once; it leaves N-Hole and
starts one install, then returns. In a debug build (`CIV7_HOLD_LOBBY`) the
board stays in the lobby after the pass until BOOT is pressed, so N-Hole does
not come back automatically.

## Switch 1 homebrew

A hacked switch 1 console runs the installer as homebrew, so no PC and no `prod.keys`
are needed. Both consoles must be close together (local wireless only).

Build:

```sh
cd packages/transport/nro
export DEVKITPRO=/path/to/devkitpro

# Rebuild the embedded payloads, then the NRO.
python3 tools/generate_assets.py
make

# Or compile with the assets already checked in:
# python3 tools/generate_assets.py --no-build && make
```

Output: `civ-autoloader-nx.nro`. Copy it to the **Switch 1** SD card:

```text
/switch/civ-autoloader-nx.nro
```

Launch it from the Album (applet mode). The app shows:

```text
civ-autoloader NX by sean v1.0 beta
press ZR: install CivSwitch
press R: install autoloader (kaiHEN)
```

| Button | Save | What `Load Game` does next |
|---|---|---|
| **ZR** | standard CivSwitch save | the plain CivSwitch loader comes back on TCP `:9026` (native UI) |
| **R** | autoloader save | CivSwitchFS -> prepare kaiHEN -> boot hbmenu (the autoloader panel) |

With no lobby joined, pressing either button scans immediately. When exactly
one LDN room is visible it joins and installs without further input; check that
it is the Civ VII room. When several rooms are visible, pick one with Up/Down
and press **A**.

The NRO blocks with instructions if `ldn_mitm` is resident, and refuses
application mode (hold-R title override) unless the overridden title is Civ VII
itself.

## Linux PC (not tested yet)

Requirements: real Linux (not WSL), one Wi-Fi radio with nl80211,
NetworkManager, Python 3.12+, `libcap2-bin`.

```sh
cd packages/transport/linux
npm install                 # creates ldn/.venv, asks sudo for setcap
cp /path/to/prod.keys prod.keys
node index.js --verbose
```

Keep the Civ VII wireless lobby open. The script releases the Wi-Fi radio,
joins the lobby over LDN, sends the chat payload, streams the save over UDP
9027, and restores networking. Then close Civ VII, reopen it, and `Load Game`.

The Linux entry builds and shares the protocol code, but nobody has completed
an install with it yet.

## Build from source

### Prerequisites

- ESP-IDF **v6.1** (with `idf.py` and `esptool`) for the ESP32 firmware
- Node.js 20+ and npm
- Python 3.10+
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
cd packages/firmware/esp32
cp /path/to/prod.keys prod.keys        # gitignored, never commit it
python3 tools/build_and_flash.py --keys prod.keys
```

Outputs:

```text
blobs/blob_tpl.bin        save template (u32 length + base64)
blobs/blob_apply.bin      save installer + compressed CFS stage
blobs/keys.bin            LDN keys for the `keys` partition
build/esp32-ldn-civ7.bin  firmware image
```

To flash an existing build without rebuilding:

```sh
python3 tools/flash.py            # app + installer
python3 tools/flash.py --all      # also bootloader, partition table, template, keys
```

`flash.py` refuses to run while another process (a serial reader) holds the
port, because a reader and the flasher cannot share `/dev/cu.usbmodem*`.

### Switch 1 NRO

```sh
cd packages/transport/nro
export DEVKITPRO=/path/to/devkitpro
python3 tools/generate_assets.py      # version.h + chat/classic/persist assets
make clean all
```

`generate_assets.py` produces:

```text
source/version.h                    version from packages/userland/version.json
source/chat_payload.h               core.js + UDP :9027 receiver
source/installer_payload.h          CivSwitchFS persist bootstrap (R)
source/installer_classic_payload.h  standard CivSwitch save (ZR)
data/save_template.bin              pristine save template
```

The NRO's `.nacp` version also comes from `packages/userland/version.json`.
After changing the version, rerun `generate_assets.py` and `make`; `main.c`
includes `source/version.h`.

### Debug build

Normal builds keep the panel at info+ and filter the overlay to its milestones.
For a diagnostic run, add `--debug-ui`:

```sh
python3 tools/build_and_flash.py --keys prod.keys --debug-ui --flash
# or, for an existing persist build:
cd third_party/CivSwitchFS && CIV_DEBUG_UI=1 node tools/persist-build.mjs
```

The flag writes `__CIV_DEBUG_UI__` into both payloads; `core.js` maps it to
`__AUTOLOADER_DEBUG__`, so the panel shows debug lines (dim) and the overlay's
address-level detail. It is a build choice, not an input gesture.

### Version and build stamps

`packages/userland/version.json` is the single source of truth:

```json
{"version": "1.0 beta"}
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

`packages/firmware/esp32/build/log/` is ESP-IDF's own build log. It stays under
`build/`, which is gitignored; it is not a run log.

### Serial console

```sh
cd packages/firmware/esp32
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
(cd packages/firmware/esp32 && python3 tools/make_persist_blobs.py --no-build)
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
| Stage in the save | ~166 KB (payload embedded) | ~24 KB (listener only) |
| Save bootstrap | ~189 KB | ~47 KB |
| Payload on the wire | none (already in the save) | ~359 KB source, ~117 KB deflated |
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
- **The Linux entry is untested** on hardware.
- **The Switch 1 NRO 1.0 beta build is tested.** It uses the same save and
  protocol as the ESP32 path.
- **The heap layout is calibrated.** The 500 KiB payload buffer, the worker
  roles, and the timing table are part of the exploit; changes need a full run.
- **The NRO needs `ldn_mitm` removed** and applet mode (or a Civ VII title
  override).

## Project layout

```text
packages/
  firmware/esp32/        ESP-IDF firmware (tested entry)
  transport/
    linux/               Linux PC entry (untested)
    nro/                 Switch 1 homebrew entry
    build-payload.js     shared chat payload assembler
    list-engines.js      reads every engine.json
  userland/
    lib/                 log protocol, pipeline, and panel
    civswitch/core.js    vendored game-side userland loader
    civswitch/installer-creator/  vendored classic save installer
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
node packages/transport/list-engines.js
```

```text
id         name                                   platforms              port  status   tested
esp32-ldn  ESP32-S3 board over local wireless     esp32s3                9027  present  yes
linux-ldn  Linux PC over local wireless           linux-x64,linux-arm64  9027  present  no
nro-ldn    Switch 1 homebrew over local wireless  switch1-homebrew       9027  present  no
```

## Standing on the shoulders of giants

This project would not exist without the work below. Thank you.

### The chain

| Project | What we used | License |
|---|---|---|
| [CivSwitch](https://github.com/Gezine/CivSwitch) | userland exploit, Remote JS Loader, persistent save installer, chat compression | MIT |
| [CivSwitchFS](https://github.com/ItsNerisma/CivSwitchFS) | FS elevation, persistent save codec/installer, `onElevated` hook | MIT |
| [kaiHEN](https://github.com/ouncebrew/kaihen) | HEN, RO, bootstrap, plugin runtime, hbmenu/hbloader packaging | GPL-2.0-only; `libkaihen` ISC |

### LDN transport

| Project | What we used | License |
|---|---|---|
| [CivSwitchLDN](https://github.com/ItsNerisma/CivSwitchLDN) | LDN client, Civ VII lobby protocol, UDP installer design; the Linux entry is a fork of it | GPL-3.0-only |
| [Kinnay LDN](https://github.com/kinnay/LDN) | key derivation, advertisement/auth format, nl80211 interface handling | GPL-3.0 |
| [pokeldn](https://github.com/Decryptu/pokeldn) | ESP32 `wpa_funcs` patch for handshake-less association | AGPL-3.0 |
| [IZCIVSwitch](https://github.com/byizmysh/IZCIVSwitch) | interface-level radio release (`nmcli device set managed no`), netlink teardown, shield around the association cleanup, `engine.json` idea | GPL-2.0-or-later (its own code) |
| [xiaolizi23/civswitch-ldn-nx](https://github.com/xiaolizi23/civswitch-ldn-nx) | the Switch 1 NRO: LDN join, `ldn_mitm` guard, launch-mode guard | GPL-3.0-only |

### Homebrew runtime

| Project | What we used | License |
|---|---|---|
| [ounce-hbloader](https://github.com/ouncebrew/ounce-hbloader) | NS2 `game/main` | ISC |
| [ounce-hbmenu](https://github.com/ouncebrew/ounce-hbmenu) | NS2 `hbmenu.nro` | ISC |
| [nx-hbloader](https://github.com/switchbrew/nx-hbloader) | NS1 loader reference (not shipped) | ISC |
| [nx-hbmenu](https://github.com/switchbrew/nx-hbmenu) | NS1 menu reference (not shipped) | ISC |
| [OunceShell](https://github.com/kurumuz/ounceshell) | `ftpd` plugin source, optional file manager | GPL-3.0 |
| [ftpd](https://github.com/kurumuz/ounceshell) | FTP server (`switch2/third_party/ftpd`) | Unlicense |
| [libnx](https://github.com/switchbrew/libnx) | Switch runtime | ISC |
| [libounce](https://github.com/ouncebrew/ounce-devkit) | Switch 2 runtime, plugin API | ISC |
| [ESP-IDF](https://github.com/espressif/esp-idf) | ESP32-S3 firmware framework | Apache-2.0 |
| [devkitPro](https://devkitpro.org/) | toolchain and portlibs | various; see `packages/sdcard/licenses/` |

### Research references

No source tree from these is shipped here; they informed the implementation.

| Project | What it informed |
|---|---|
| [ns2jb](https://gitlab.com/kurumuz/ns2jb) | FS path-normalizer overflow, reserved-gap allocator race |
| [civ7-fs-kaihen](https://github.com/s8n/civ7-fs-kaihen) | arm flow, raw thread scheduling, FS memory primitives |
| CivSwitch ns2jb port (Slapah) | FS acquisition idea and reference shape checks |
| [civ7-fs](https://github.com/HerXayah/civ7-fs) | Civ7 FS port lineage |
| [civswitch-kit](https://gitee.com/mza1010/civswitch-kit) | reference / control implementation |
| [Atmosphere](https://github.com/Atmosphere-NX/Atmosphere) | FS source comparison, session-limit analysis |
| [SwitchBrew](https://switchbrew.org/) | system documentation, title IDs, service tables |

The full license texts for the shipped components are in
`packages/sdcard/licenses/` and `THIRD_PARTY_NOTICES.md`.

## License

The original JavaScript payloads and tooling are MIT. The ESP32 firmware's LDN
transport is ported from GPL-3.0-only / AGPL-3.0 projects, so
`packages/firmware/esp32` is distributed under GPL-3.0 (and the pokeldn-derived
part under AGPL-3.0). Third-party components keep their own licenses; see
`THIRD_PARTY_NOTICES.md` and `packages/sdcard/licenses/`.
