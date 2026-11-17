# userland

Everything that runs **on the console**. Nothing here is firmware.

```text
userland/
  civswitch/core.js        the loader the chat payload evaluates (vendored)
  lib/log-levels.mjs       the log-level protocol every stage shares
  lib/ui.mjs               the log surface (fullscreen, coloured, two stages)
  lib/ui-preview.html      open in a browser to see both stages
  lib/README.md            copy for every line, and the rules behind it
  tools/compress.cjs       minify + deflate + base-33 chunking for chat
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
lib/ui.mjs          ├─ concatenated ─> compress.cjs ─> chat_payload.h
civswitch/core.js   │   (28 chat lines, MAX=1000 chars each)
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

### Why the pieces are concatenated

Chat evaluation has no module loader, so the payload has to be one flat
script. `make_chat_payload.py` strips `import`/`export` from the two `lib`
modules and puts them before `core.js`, which means `ui.mjs` can call
`parseLogLine()` and `core.js` can call `installAutoloaderUI()` — all in one
scope. **The lib modules must therefore stay free of runtime imports.**

At Load Game time the FS payload is bundled by esbuild instead, so there the
same files are imported normally.

## Local changes to the vendored core.js

Two, both about what the user sees:

1. every `await log("...")` carries a level marker (see `lib/log-levels.mjs`),
   so the UI can colour it and drop developer detail;
2. the banner reads `Civ-Autoloader v1.0 by sean` above `CivSwitch by Gezine`.

`make_chat_payload.py` applies change 2 and verifies the entry point is still
where it expects. If a future upstream `core.js` moves things, that script
fails loudly rather than producing a payload that does nothing.

## The two stages

| Stage | When | What the user sees |
|---|---|---|
| 1. install | power on, lobby open, one BOOT press | the save arriving over local wireless |
| 2. autoload | restart the game, Load Game | the FS payload, then kaiHEN |

Both draw with `lib/ui.mjs`, so the surface never changes shape mid-flight.
