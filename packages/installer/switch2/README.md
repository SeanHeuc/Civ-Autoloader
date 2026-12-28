# Civ-Autoloader-S2

Switch 2 homebrew that writes the Civ VII autoloader save into the game's save
data while kaiHEN is running. Use it to **update** an existing autoloader
install; the first install still needs the chat/ESP32 or S1 path because the
save FS is only reachable after the exploit has run once.

The window shows the Civ-Autoloader logo, the `Civ-Autoloader` wordmark, and a
status card. It uses the Switch's shared fonts (`pl:u`) and a linear RGBA
framebuffer, the same UI stack as `ns2-lang-tool`.

## Launch

From hbmenu, start it as a **title override of any game**: hold **R** on a game
tile so hbmenu runs in the game's place, then pick this NRO. The save is opened
with Civilization VII's application ID, so the overridden title does not have
to be Civ VII. Launched normally (hbmenu's own ID), the window shows the
title-override hint and writes nothing.

## The opening screen

On launch the NRO first asks **which user** to open. Each Switch user has a
separate Civ VII save, so the account is chosen before anything touches the
save FS. Up/Down (or either analog stick) selects, A confirms.

After that it reads the selected user's `XSTRIG.Civ7Save`:

- shows its size and the save FS free/total space
- checks for the `XSSP:` autoloader marker
- shows whether the save is already an autoloader save

The ready screen offers:

| Button | Action |
|---|---|
| **A** | Write the normal autoloader save |
| **X** | Write the manual-payload save (development/debug only) |
| **Y** | Backups: create, browse, restore, delete |
| **+** | Exit |

Nothing is written until A or X is pressed.

The result screen is not a write screen: **A returns to the save menu**, so
pressing A to acknowledge a manual X write cannot silently replace it with the
normal autoloader image. Choose A or X again from the save menu if another
write is wanted.

## Backup prompt

If the current save is a **regular Civ VII save**, pressing A or X opens a
prompt first:

| Button | Action |
|---|---|
| **A** | Back up the original to SD, then write |
| **X** | Write without a backup (explicit choice) |
| **B** | Cancel |

The backup goes to:

```text
SD:/Civ-Autoloader-S2/YYYYMMDD_HHMM_SS/XSTRIG.Civ7Save
```

The timestamp is the time the backup was made. If the SD backup fails, the
write is refused; nothing overwrites the save.

If the save is already an autoloader save, the prompt is skipped. A manual
backup can still be forced from the Backups screen.

## Backups

Y opens the SD backup list:

```text
Create backup now
2026-12-07 22:59:33   <size shown>
2026-12-07 21:14:08   <size shown>
```

| Button | Action |
|---|---|
| Up / Down / Left / Right | Choose (D-pad or either analog stick) |
| **A** | Create a backup, or restore the selected backup |
| **X** | Delete the selected backup |
| **B** | Back to the save menu |

`Create backup now` snapshots the current save, including an autoloader save.
Restore replaces the current save with the selected SD backup after a
confirmation. Delete removes the whole timestamped directory from the SD card.

## What A does

1. Handles `AppOptions.txt` according to whether the user already has a save:
   - **No `XSTRIG.Civ7Save`**: writes the bundled `assets/AppOptions.txt`
     template. It sets `FirstBoot 0`, `ShowIntroSequences 0` and
     `DisplayLanguage en_US`, so a user who never launched Civ VII skips the
     first-run setup and gets English.
   - **Existing `XSTRIG.Civ7Save`**: only forces `ShowIntroSequences 0` in the
     existing file. Language, volume and video settings are left untouched.
     If `AppOptions.txt` is absent, it is left for the game to create.
2. Writes `data/autoloader-save.bin` to `XSTRIG.Civ7Save.tmp` in 64 KiB pieces.
3. Flushes the file, moves the old save to a transient `XSTRIG.Civ7Save.bak`,
   renames the temp file to `XSTRIG.Civ7Save`, and commits.
4. If the rename or commit fails, restores the old save.
5. Removes the transient `.bak` on success and commits that deletion. The save
   area does not keep a backup file; the backup lives on the SD card.

Restoring an SD backup applies the same `AppOptions.txt` rule: the full
template when there is no save, otherwise only the intro switch.

Exit, launch Civ VII normally, and choose **Load Game**.

## What X does

X writes `data/manual-save.bin` instead. That save is the
`--manual-payload` build from CivSwitchFS:

- the payload is **not** embedded in the save
- after `Load Game`, the panel waits on TCP `:9026`
- send the payload from the PC with
  `packages/userland/tools/tcp-payload.py`

This exists for development and debugging only. The normal A save is the
release path. The UI labels X as **Manual (dev)** and keeps the warning on the
busy and result screens.

The manual save is detectably different on the next launch: the same `XSSP:`
marker is present, and its marker line carries `mode=manual` instead of
`mode=normal`, so the ready screen says `Autoloader save (manual payload)`.
The installer reads that mode flag from the marker line, not from the file
size.

To send the payload:

```sh
python3 packages/userland/tools/tcp-payload.py <console-ip> \
  packages/installer/switch2/stage/tcp-payload.js --out logs/stage2.log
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
binary. `make` first runs `tools/make_save.mjs` twice:

```text
data/autoloader-save.bin   normal save (dist/persist/standalone.js)
data/manual-save.bin       manual-payload save (stage/manual-stage.js)
assets/AppOptions.txt      bundled first-run settings template
```

`standalone.js` is the stage the ESP32 installer writes into the save;
`persist-bootstrap.js` is the installer itself and must not be embedded in a
save. The normal save built here is byte-identical to one installed by the
ESP32 path for the same `dist` build.

Output: `Civ-Autoloader-S2.nro`. Copy it to:

```text
/switch/Civ-Autoloader-S2.nro
```

### First-run AppOptions

`assets/AppOptions.txt` is the captured Civ VII options template. It must keep
these active lines (the Makefile checks them):

```text
FirstBoot 0
ShowIntroSequences 0
DisplayLanguage en_US
```

Do not replace it with a user's current `AppOptions.txt`: that would carry
their language and video settings into every new user.

### Manual stage

`stage/manual-stage.js` is the listener-only **standalone stage**; it is the
file the save executes, not the installer bootstrap. Regenerate it when the
persist payload changes:

```sh
# Save the embedded dist, build the manual listener, keep its standalone
# stage, then restore the embedded dist.
cp -R third_party/CivSwitchFS/dist/persist /tmp/persist-embedded
(cd third_party/CivSwitchFS && node tools/persist-build.mjs --manual-payload)
cp third_party/CivSwitchFS/dist/persist/standalone.js \
   packages/installer/switch2/stage/manual-stage.js
cp third_party/CivSwitchFS/dist/persist/tcp-payload.js \
   packages/installer/switch2/stage/tcp-payload.js
cp -R /tmp/persist-embedded/. third_party/CivSwitchFS/dist/persist/
```

## UI assets

- `logo.png` — the source logo; `source/logo_rgba.h` is generated from a
  256x256 premultiplied BGRA copy.
- `icon.jpg` — hbmenu icon: the logo with `Civ-Autoloader` underneath.
- `source/font.c`, `source/font.h` — `pl:u` shared-font rasterizer using
  `stb_truetype` (`third_party/stb`, public domain / MIT).
- `source/ui.c`, `source/ui.h` — 1280x720 logical canvas, gradient background,
  status card, progress bar, key hints.
