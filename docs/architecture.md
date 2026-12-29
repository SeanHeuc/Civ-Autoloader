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
delivers the userland payload, and streams the save template and installer. It
does not contain FS or kaiHEN logic.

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
autoloader-fs.mjs     FS stage and follow-up input
autoloader-kaihen.mjs kaiHEN stage
autoloader-endpoint.mjs retained endpoint re-arm / retire
autoloader-settle.mjs gate session settle helper
```

The FS stage exposes `fspSrv`, `pm`, `ro`, and the verified `fsKaihen`
snapshot. It does not import kaiHEN.

### kaihen

`autoloader-kaihen.mjs` consumes the FS facade:

```text
prepare()  SD layout, cached HEN files, SD-root RO donor
boot()     launch RO, start HEN (one launch per boot)
```

`kaihenAuto` is true by default. `devMode` keeps the bridge alive and makes
boot a manual step.

### orchestrator

`autoloader.mjs` runs after the attempt loop and regime-drain cleanup, only
when the retained promotion and temporary cleanup were verified.

### firmware

`packages/installer/esp32` is the ESP-IDF project. It embeds:

```text
chat_payload.h   userland + UDP installer
blob_tpl.bin     original save template
blob_apply.bin   save installer
```

The legacy same-session `blob_cfs.bin` / `blob_loaderjs.bin` paths are not
written by the default build.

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
- The body carries a **format byte**. `tcp-payload.py` deflates by default, and
  the standalone inflates it with the same decoder the save stage uses. Compression is not about transfer time: the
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

The FS stage does not end the payload. Promotion publishes a verified
`globalThis.fsKaihen` snapshot once PID 1 is written and the User storage proof
passes. After the attempt loop and cleanup finish, `src/core.js` invokes
`runAutoloaderStage` from `src/core/autoloader.mjs`:

```text
runPromotionStep
  └─ publishes globalThis.fsKaihen (domain session, candidate handle,
     retained endpoint, domain layout, identity objects)

attempt loop / cleanup (verifies clean retained session)
  └─ runAutoloaderStage
       ├─ openFsKaihenInput()     re-arm and validate retained endpoint
       ├─ runFs(input)            FS facade: SD handle, PM, RO
       ├─ kaihen.prepare()        SD layout, cached bootstrap/hen/game, SD-root RO donor
       └─ kaihen.boot()           loader domain, bootstrap NRO, HEN worker
```

`autoloader-fs.mjs` owns the FS facade and exports it; `autoloader-kaihen.mjs`
consumes only that facade, so the elevation path stays frozen. On success the
HEN startup record is validated, the retained endpoint stays live for HEN, and
the game is closed cleanly through `nn::oe::ExitApplication` (disable with
`__AUTOLOADER_NO_CLOSE=true` or `__KH_NO_CLOSE=true`). A failure before HEN
startup retires the endpoint and closes transient handles; an unprovable retire
prints `STATE IS UNSAFE` and requires a hard reboot.

A successful boot ends with `kaiHEN booted.` and "You can close Civ7 now."
