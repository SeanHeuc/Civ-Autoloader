# Architecture

## Layers

```text
ESP32 LDN transport
  -> CivSwitch userland loader (packages/userland/civswitch/core.js)
  -> CivSwitchFS elevation (third_party/CivSwitchFS + overlay)
  -> kaiHEN installer/boot (autoloader-kaihen.mjs)
  -> hbmenu
```

The ESP32 is only a transport. It joins the game's local-wireless lobby,
delivers the userland payload, and streams the CFS blob. It does not contain
FS or kaiHEN logic.

## Modules

### userland

`packages/userland/civswitch/core.js` provides the game-side exploit and the loader
API:

```text
sdk_base, main_base, read/write helpers, call_rop, malloc/free, log
```

It does not know about FS or kaiHEN.

### fs

`third_party/CivSwitchFS` elevates `fsp-srv` and exposes the elevated session.
The autoloader overlay lives in its `src/core/`:

```text
autoloader.mjs        orchestrator
autoloader-fs.mjs     FS stage
autoloader-kaihen.mjs kaiHEN stage
```

The FS stage exposes `fspSrv`, `pm`, `ro`, and the promotion context. It does
not import kaiHEN.

### kaihen

`autoloader-kaihen.mjs` consumes the FS facade:

```text
prepare()  SD layout, cached HEN files, RO donor
boot()     launch RO, start HEN
```

`kaihenAuto` is true by default. `devMode` keeps the bridge alive and makes
boot a manual step.

### orchestrator

`autoloader.mjs` runs the stages in order:

```text
runFs(input)
createKaihen(fs)
kaihen.prepare()
if kaihenAuto && !dev: kaihen.boot()
fs.keepAlive(kaihen.commands())
```

### firmware

`packages/firmware/esp32` is the ESP-IDF project. It embeds:

```text
chat_payload.h   userland + UDP installer
blob_tpl.bin     original save template
blob_apply.bin   save installer
blob_cfs.bin     CivSwitchFS + overlay
blob_loaderjs.bin loader JS (optional)
```

### sdcard

`packages/sdcard/vendor` holds the pinned prebuilt binaries.
`packages/sdcard/stage.py` builds `contents/`, which is copied to the SD card.

## Stage manifest

Switch 2 (current):

```text
persist (save installer) -> CFS -> prepare kaiHEN -> boot kaiHEN
```

The persistent save contains the CFS stage, so the ESP32 does not stream a
separate CFS blob.

## Stage two's payload channel

`Load Game` runs the persist standalone. In the release build the CFS payload is
embedded in the save and runs immediately. In the development build
(`node tools/persist-build.mjs --manual-payload`) it is not embedded: the
standalone mounts the panel and listens on TCP `:9026`, and the workstation
sends `dist/persist/tcp-payload.js`.

```text
console                                     workstation
  panel: "Waiting for the payload..."
  accept :9026            <───────────────  tcp-payload.py connects
  recv u32 LE length + N bytes
       body[0] = format, body[1..] = payload
       format 0 = JS text, 1 = raw deflate
  eval(payload)
  log sink ─────────────── log lines ──────>  follow(), --out file
```

Three details matter:

- The payload is **length-prefixed**. Upstream's loader treats the peer's FIN as
  end-of-message, which requires a half-close to leave the other direction
  writable; a length prefix removes that dependency.
- The body carries a **format byte**. `tcp-payload.py` deflates by default
  (484 KiB of JS becomes 106 KiB), and the standalone inflates it with the same
  decoder the save stage uses. Compression is not about transfer time: the
  receive buffer is allocated before the exploit, and its size is part of the
  heap the race is calibrated against, so growing the payload must not grow the
  buffer. `--raw` sends format 0 for when the decoder itself is suspect.
- The payload is **identifier-minified at packaging time**. The sources keep
  their names; `--keep-names` builds without shortening them. It is 26% of the
  payload, and it happens after the exploit runs, so it cannot affect the race.
- The log sink is registered on the shared pipeline and pointed at the client
  socket **before** the payload is evaluated, so a crash still leaves every line
  it managed to send. The sink is mandatory: if the build forgets to publish
  `addSink`, the payload throws instead of installing with no log.

Rebuilding only `src/` (the payload) does not require reinstalling the save.
Changing `persist/core.js` (the standalone) does.

## Stage two's kaiHEN handoff

The FS stage does not end the payload. `runPromotionStep` takes an
`onElevated` callback, and `src/core.js` passes `runAutoloaderStage` from
`src/core/autoloader.mjs`. Once fsp-srv has been promoted, that overlay runs
inside the same elevated window:

```text
runPromotionStep
  └─ onElevated: runAutoloaderStage
       ├─ runFs(input)            FS facade: SD handle, PM, RO, promotion
       ├─ kaihen.prepare()        SD layout, cached bootstrap/hen/game, RO donor
       └─ kaihen.boot()           loader domain, bootstrap NRO, HEN worker
```

`autoloader-fs.mjs` owns the FS facade and exports it; `autoloader-kaihen.mjs`
consumes only that facade, so the elevation path stays frozen. The handoff is
the one place where upstream's `core.js` and this tree differ structurally — see
`docs/divergence.md`.

If the handoff fails, the FS handles stay open (they are the HEN process's
handle source), so the game cannot be closed normally afterwards; the run says
so and the console needs a restart. A successful boot ends with
`kaiHEN booted.` and "You can close Civ7 now."
