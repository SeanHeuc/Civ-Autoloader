# userland

Everything that runs **on the console**. Nothing here is firmware.

```text
userland/
  civswitch/core.js        the loader the chat payload evaluates (vendored)
  lib/log-levels.mjs       the log-level protocol every stage shares
  lib/ui.mjs               the log surface (fullscreen, coloured, two stages)
  lib/ui-preview.html      open in a browser to see both stages
  lib/README.md            copy for every line, and the rules behind it
  tools/payload-codec.cjs  minify + deflate + base-25 chunking (shared)
  tools/compress.cjs       the file-in/file-out wrapper around it
  tools/make_chat_payload.py   assemble -> compress -> chat_payload.h
```

## Why CivSwitch is vendored, not a submodule

It used to be `third_party/CivSwitch` as a submodule. That made every local
change a fork to push and merge, for code we only ever consume one way: as the
chat payload's loader. It is a source copy now:

- the fork stays clean — no local commits to maintain;
- the copy can be trimmed to what the autoloader needs (the upstream tree also
  carries an ESP32 HID pad, a Pico SDK and an installer GUI, none used here);
- the build reads it from one path.

Updating is a manual copy:

```sh
git clone https://github.com/Gezine/CivSwitch /tmp/CivSwitch
cp /tmp/CivSwitch/core.js  packages/userland/civswitch/core.js
```

Then re-apply the two local changes described under "Local changes" below.

## The chat payload

```text
lib/log-levels.mjs  ┐
lib/ui.mjs          ├─ concatenated ─> payload-codec ─> chat_payload.h
civswitch/core.js   │   (29 chat lines, MAX=1000 chars each)
udp_loader.js       ┘
```

`chat_payload.h` is generated and gitignored. Building it:

```sh
cd packages/userland && npm install      # terser, once
python3 tools/make_chat_payload.py
```

or through the firmware entry point, which just delegates here:

```sh
cd packages/firmware/esp32 && python3 tools/make_payload.py
```

### Why the encoding is blockwise

The payload is base-25: punctuation only, no letters, because it rides inside
`..` in a quoted attribute of a chat message and the game censors characters.
The original encoder treated the whole deflated buffer as one big integer, so
decoding cost grew quadratically. At 11.5 KB that measured **166 ms on a
desktop**, and the console is far slower -- it was the largest single piece of
the wait before the first pixel.

The buffer is now split into 96-byte blocks, each encoded independently to a
fixed 170 characters, with the length in a four-byte prefix. Reading is a fixed
stride, the work is linear, and the same buffer decodes in **1.4 ms**. It costs
+3.4% in size, about one extra chat line.

Both builds use this one codec: the ESP32 chat payload and the NRO/Linux
entries through `packages/transport/build-payload.js`. There used to be a
second copy under `packages/transport/`, already drifted; it is gone.

### Why the pieces are concatenated

Chat evaluation has no module loader, so the payload has to be one flat
script. `make_chat_payload.py` strips `import`/`export` from the two `lib`
modules and puts them before `core.js`, which means `ui.mjs` can call
`parseLogLine()` and `core.js` can call `installAutoloaderUI()` — all in one
scope. **The lib modules must therefore stay free of runtime imports.**

At Load Game time the FS payload is bundled by esbuild instead, so there the
same files are imported normally. `third_party/CivSwitchFS/src/core/ui.mjs` is
a re-export shim now: it used to be a copy, and the copy had drifted far enough
that the two stages drew different panels.

## Local changes to the vendored core.js

Two, both about what the user sees:

1. every `await log("...")` carries a level marker (see `lib/log-levels.mjs`),
   so the UI can colour it and drop developer detail;
2. the banner reads `Civ-Autoloader v1.111 beta by sean` above `CivSwitch by Gezine`.

`build-payload.js` prepends the version/build identity and verifies the entry
point is still where it expects. If a future upstream `core.js` moves things,
the build fails loudly rather than producing a payload that does nothing.

## Two rules the UI has to follow on this console

**Font weights 400 and 700 only.** The console ships two faces of one family:
`nintendo_udsg-r_std` (regular) and `nintendo_udsg-db_std` (bold). Asking for
500 or 600 makes WebKit reach for a face that is not there, and the entire line
then renders as empty boxes.

**No flexbox, no grid, no `min()`/`vw`/`vh`.** This WebKit predates them being
dependable. The surface is absolutely positioned with pixel sizes, and centred
by arithmetic from `innerWidth`/`innerHeight` (a fixed 1920x1080 viewport).
A layout that used the modern properties collapsed into a corner box.

## The two stages

| Stage | When | What the user sees |
|---|---|---|
| 1. install | power on, lobby open, one BOOT press | the save arriving over local wireless |
| 2. autoload | restart the game, Load Game | the FS payload, then kaiHEN |

Both draw with `lib/ui.mjs`, so the surface never changes shape mid-flight.
