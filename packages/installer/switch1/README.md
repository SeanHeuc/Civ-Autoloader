# Civ-Autoloader-S1

Installs the Civ-Autoloader (kaiHEN) save from a **second console** running
homebrew, over the game's local-wireless (LDN) lobby. No PC, no `prod.keys`,
no Wi-Fi/LAN.

```text
Civ-Autoloader-S1 <version>
press R: install autoloader (kaiHEN)
```

**Hardware status**: **tested** — installs the save on a Switch 2 (23.0.1)
over LDN, and `Load Game` reaches kaiHEN.

Based on [xiaolizi23/civswitch-ldn-nx](https://github.com/xiaolizi23/civswitch-ldn-nx)
(GPL-3.0-only).

## What it installs

The NRO writes the persistent autoloader save file, `XSTRIG.Civ7Save`. On the
next `Load Game`, the save runs CivSwitchFS, prepares and boots **kaiHEN**, and
starts hbmenu.

**Warning:** this replaces every Civilization VII single-player save. Back
them up first.

## Requirements

- Switch 1 able to run `.nro` homebrew
- Switch 2 with Civilization VII **1.0.0**, Switch 1 edition cartridge
- `ldn_mitm` (or any `ldn:u` MITM) **removed**, console rebooted
- both consoles close to each other (local wireless, no internet needed)
- for the Switch 2: the microSD card with the kaiHEN boot files inserted
  **before** `Load Game`

## SD card layout

The autoloader save checks the kaiHEN boot files; without them the follow-up
stage reports the missing files and stops before booting kaiHEN.

```text
/kaihen/bin/bootstrap.bin   (or /kaihen/bootstrap.bin)
/kaihen/bin/hen/main
/kaihen/bin/ro/main
/kaihen/bin/game/main
```

`hbmenu.nro`, `kaihen/lib/...`, `kaihen/system.json`, `kaihen/bin/attach/subsdk`,
`hen-options.txt` and OunceShell are optional for HEN startup. For local
development, `python3 packages/sdcard/stage.py` stages the pinned files into
`packages/sdcard/contents/`.

## Build

```sh
export DEVKITPRO=/opt/devkitpro
cd packages/installer/switch1

# regenerate the embedded assets from the current payloads, then build
python3 tools/generate_assets.py
make clean all

# or compile with the assets already checked in:
# python3 tools/generate_assets.py --no-build && make
```

Output: `Civ-Autoloader-S1.nro`. Copy it to the console:

```text
/switch/Civ-Autoloader-S1.nro
```

`tools/generate_assets.py` produces:

```text
source/version.h                version from packages/userland/version.json
source/chat_payload.h           core.js + the UDP :9027 receiver
source/installer_payload.h      CivSwitchFS persist bootstrap (R)
data/save_template.bin          pristine save template
```

## Usage on the Switch 1

1. Put the SD card with the NRO into the Switch 1.
2. On the **Switch 2**: start Civilization VII and open
   `MULTIPLAYER → WIRELESS → CREATE GAME → HOST LOBBY`. Leave it open.
3. On the **Switch 1**: launch `Civ-Autoloader-S1.nro` from the Album
   (applet mode). A hold-R title override is allowed only when it overrides
   Civilization VII itself.
4. Press **R**:
   - With a lobby already joined, it installs immediately.
   - With no lobby joined it scans immediately. If exactly one LDN room is
     found, it joins and installs without further input; check that it is the
     Civ VII room. If several rooms are visible, the action stays armed:
     choose the room with Up/Down and press **A**; the install then starts
     automatically.
   - For a manual scan, press **X**, choose a room with Up/Down, press **A** to
     join, then press **R** to install.
5. Wait for the final screen:

   ```text
   Save installer: Persistent trigger save installed
   DONE: restart Civ7 on S2, then Load Game.
   ```

6. On the **Switch 2**: close Civilization VII completely, start it again,
   and choose **Load Game**. The save runs CivSwitchFS, prepares kaiHEN and
   boots it. The console prints
   `AUTOLOADER: kaiHEN installation complete. You can close Civ7 now.`

## Button map

| Button | Action |
|---|---|
| **R** | install autoloader (kaiHEN) save (auto-scan + auto-join when one LDN room) |
| **X** | rescan |
| **Up / Down** | select a scanned lobby |
| **A** | join the selected lobby (and run an armed install) |
| **Y** | send a test chat line only (after joining) |
| **B** | leave the lobby |
| **+** | exit |

`R` behaves the same whether or not a lobby is joined: with a joined lobby it
installs immediately; without one it scans first and joins by itself when the
choice is unambiguous.

## Notes

- Each install needs a **fresh game session**. The chat payload replaces the
  game UI, so the same lobby cannot be reused; restart Civ VII for every
  install.
- The NRO blocks with instructions if `ldn_mitm` is resident, because the LDN
  protocol needs the real `ldn:u` service.
- The transfer stays on the local-wireless link: the NRO binds its LDN address
  on `:9027`, streams base64 chunks, repairs the chunks the radio dropped, and
  waits for the console's `I:OK`.
- A dropped chunk/repair window shows as
  `Timed out repairing installer chunks`; the save was **not** written and the
  run can be repeated after restarting the game.
