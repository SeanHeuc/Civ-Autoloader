# Divergence from upstream

This tree is upstream [CivSwitchFS](https://github.com/ItsNerisma/CivSwitchFS)
plus the autoloader. Everything below is a deliberate difference. A merge that
silently reverts one of these changes the behaviour we measured on hardware, and
most of them fail without any error at build time.

## The autoloader overlay

- `src/core/autoloader.mjs`, `autoloader-fs.mjs`, `autoloader-kaihen.mjs`,
  `autoloader-endpoint.mjs`, `autoloader-settle.mjs` and `autoloader-ro-data.mjs`
  are ours.
- `src/core/steps/promotion.mjs` publishes the verified retained session in
  `globalThis.fsKaihen` after the PID writes and the User storage proof; it no
  longer takes an `onElevated` callback. `src/core.js` runs
  `runAutoloaderFollowup` after the attempt loop and `cleanupRegimeDrain()`,
  only when the attempt proved a clean retained session. The follow-up re-arms
  the endpoint from that snapshot. A merge that drops the snapshot or the
  follow-up call leaves the FS stage finishing without ever starting kaiHEN.
- `src/core/logger.mjs` tags at the producer: `log()` is info, `verboseLog()` is
  debug. Upstream emits bare strings, and this pipeline treats an unmarked line
  as developer detail, so without the tagging every stage line would reach the
  socket and none would reach the screen.
- The RO donor is one ExeFS PFS0 package at `/kaihen/cache/ro-donor.nsp` on the
  SD card (containing `main` from `/kaihen/bin/ro/main` and `main.npdm` read live
  from the running firmware's RO CodeFS via `fsp-ldr`; there is no preset
  `roPolicyHex` and no SD-root donor write). When the cached package already
  matches byte-for-byte it is reused with zero writes and zero commits;
  otherwise it is written and committed once. `autoloader-fs.mjs` opens the
  package via `OpenFileSystemWithId` (cmd 10) and converts that filesystem
  session to the donor domain, then issues one bare save commit to flush
  write-through entries before retirement. Core cleanup only wipes legacy
  `/main` and `/main.npdm` leftovers from the save partition; SD-root `/main`
  and `/main.npdm` are left untouched. A failure before HEN startup retires the
  retained endpoint through `autoloader-endpoint.mjs` (invalidate, neutralise,
  save commit) and closes the chain's handles; an unprovable retire prints
  `STATE IS UNSAFE`.
  On success the endpoint stays live for HEN and the game closes cleanly through
  `nn::oe::ExitApplication` unless `__AUTOLOADER_NO_CLOSE` or `__KH_NO_CLOSE`
  is set.

## Functions upstream deletes but the overlay uses

Upstream deletes "dead code" aggressively. The overlay is not upstream, so a
function it calls can vanish with no build error: the destructuring yields
`undefined` and the failure appears on the console, mid-install.

| function | module | used by |
|---|---|---|
| `ipcSimpleCmd` | `src/core/ipc/filesystem.js` | `exportSmHandle` (GetEventHandle) |
| `ipcDeleteFileChecked` | `src/core/ipc/filesystem.js` | cleanup's legacy donor wipe |
| `openMount` | `src/core/ipc/mount.js` | pre-retire save commit and endpoint retire |
| `sendDomainCmdB` | `src/core/ipc/domain.js` | RO loader commands |
| `launchRawWorker` | `src/core/threads.js` | SD probe, RO donor staging, kaiHEN launch |
| `read_bytes` | `src/core/memory.js` | bounded FS-memory reads |

`packages/userland/tools/check-core-api.mjs` reads the built payload's
`__CIVSWITCH_CORE_API__` and verifies every name the overlay destructures is
provided. Run it after every merge.

## Exploit constants measured on this console

| constant | upstream | here | why |
|---|---|---|---|
| `FIELD_MINIMUM_CACHE_HELD` | `0x2810` | `0x2690` | At `0x2690` the alias copy is complete here: `readback=aliased`, snapshot captured, 13 candidates, address verified, user storage verified, kaiHEN booted. At `0x2810` every wave was rejected and the step never ran. |
| `workerRoles` | 11 roles (no fillers) | 13 roles | With 11 the cache holds `0x690` — below even the `0x2600` floor — so every control wave is rejected with `reject=pre-release` and the campaign never reaches the positive waves. The two filler roles are worth exactly `0x2000`. |
| worker priority | `base + index` | `base` | Staggering makes the trigger (role 12) the lowest priority of the set. One wave was observed where it never signalled its gates: the guards waited, `svcWaitSynchronization` timed out after five seconds, and the run ended "worker state unsafe" with cleanup skipped (hard reboot). Equal priorities round-robin, so no role can be starved. |
| `VERBOSE_LOGGING` | `false` | `false`; forced on for manual-payload and relay builds | Release builds keep verbose logging off, matching Ultima Fury's calibration; manual-payload and relay builds turn it on for diagnostics. Controller Y still toggles it at runtime. |

## UI and logging

- `src/core/visuals.mjs` is upstream's `<pre>` console. We never call
  `installLoaderLogPatch()`. The panel is `packages/userland/lib/ui.mjs`,
  injected into the standalone by `tools/persist-build.mjs` and imported by the
  payload through `src/core/ui.mjs`.
- `persist/core.js` carries our log sink and the length-framed loader. Upstream
  wraps `window.log`; we register a sink on the shared pipeline instead, because
  wrapping was how one layer silently replaced another.

## Debug UI build flag

Debug output is a build flag, not an input gesture:

- `--debug-ui` on `build_and_flash.py` / `make_payload.py` /
  `persist-build.mjs`, or `CIV_DEBUG_UI=1` for the persist build;
- the flag writes `__CIV_DEBUG_UI__` into the payload identity; `core.js`
  maps it to `__AUTOLOADER_DEBUG__`;
- normal builds keep the panel at info+ and filter the overlay to the
  milestones; the debug build shows debug lines (dim) and the overlay's
  address-level detail.

The timezone comes from the game's `time:u` service: the WebKit has no `Intl`
and its `Date` is UTC. `ui.mjs` re-reads `__AUTOLOADER_TZ_OFFSET` until the
probe publishes it, so a panel mounted before the probe still switches to
local time. The probe scripts and the exact input-API findings are kept
outside this repository.

## Upstream sync log

### 2026-12-28 — fork hardening port

Ported the reliability and safety changes from the fork branch's
`ultima-fury-kaihen` work without replacing our kaiHEN chain:

- pin timing: W9 starts 100 µs after W6 in the pin mini-wave and the full-wave
  delay is restored after each pin wave; the W0 commit span is logged.
- follow-up architecture: promotion publishes `fsKaihen`, the endpoint re-arms
  from the snapshot, and the kaiHEN stage runs after cleanup only when the
  retained session is proven clean. No `onElevated` callback.
- RO donor packaged as `/kaihen/cache/ro-donor.nsp` (live RO `main.npdm` +
  `/kaihen/bin/ro/main`, zero-commit cache hit) with a bare pre-retire save
  commit; cleanup only wipes legacy save-root donor leftovers (SD-root files
  are left alone). `/kaihen/bin/ro/main` is required.
- Loader-root discovery reads one bounded table page with live-owner and
  re-read stability checks and falls back to a bounded capture scan; no
  full-table sweep.
- Launch gate settle polling, a quiet drain window before gate restore,
  compare-and-write swap with rollback and owning-reference verification,
  launch proof retained on failure, and original restore errors preserved.
- Notifier, FS SM, SDK cancel/event stub, pthread code, mapped NRO segment and
  NRO unmap verification; bootstrap operation trace and join/record validation;
  one launch and one HEN attempt per boot.
- Failure before HEN startup retires the endpoint and closes chain handles;
  success closes Civ7 cleanly through `nn::oe::ExitApplication`.
- Parent: S2 manual detection uses only the marker `mode=` flag; the ESP32 and
  S2 build limits match the larger combined payload; docs no longer quote
  concrete generated sizes.

### 2026-12-28 — firmware config and SD layout check

- Firmware-specific constants moved from `autoloader-ro-data.mjs` into
  `src/core/firmware-config.json`, keyed by firmware (`23.0.1`). The runtime
  reads only the selected firmware entry; nothing is cached on the SD card.
- SD validation now checks only the four boot files (bootstrap at either
  `/kaihen/bin/bootstrap.bin` or `/kaihen/bootstrap.bin`, `ro/main`, `hen/main`,
  `game/main`) and uses a header signature check (`NSO0` for the three NSO
  files; readable non-zero header for the raw bootstrap). Missing or invalid
  optional files are not reported; `hbmenu.nro`, libs, `system.json`,
  `attach/subsdk`, `hen-options.txt` and OunceShell are optional.
- `bootKaihen` now verifies both the original and replacement PIDs with
  `pm:dmnt GetProgramId` before terminating/starting the RO process.

### 2026-12-28 — full LoaderGate port and BigInt program-id check

- `launchLoop` now uses the full fork-style `LoaderGate`: park on the
  notifier event, mask the request header, inject one-shot waiter selections,
  cancel all seven FS API workers (exported and thread-id verified), and wait
  for each step to settle before reading FS memory or draining post-swap
  requests. This replaces the fixed event-pulse timing that could freeze after
  mount 2, before the donor exchange.
- `pmProgramId` parses the 64-bit program id with `readU64Big`; the old
  `Number` path rounded `0x0400000000000037` to `0x0400000000000040` and failed
  the RO title check.

### 2026-12-28 — reliability retuning after hardware logs

Hardware logs (`stage2-1.7.1-manual-1..10.log`) showed copy-wave gates accept about
two thirds of waves, so a three-wave step budget aborted several otherwise usable
attempts. Fields tuned for retry rate:

- `MAX_COPY_WAVES_PER_STEP` 3 -> 6; keeps the same timing gates and only retries a
  rejected copy step.
- `CACHE_READ_SIZE` 512 KiB -> 2 MiB (the 1.6.x/1.7.0 window), because blind
  discovery sweeps with no changed links still occurred after the upstream narrowing.
- `BASE_ATTEMPTS` 3 -> 5 and `HIT_REPLAY_ATTEMPTS` 2 -> 3 (maximum 8 attempts, matching
  the previous 6+2 budget).
- Stock-rescue extras are only armed when the attempt's absorber did **not** carve the
  class-51 slab. On this console the absorber carves every run; keeping it open on a
  rescue attempt shifts the candidate to a later chunk where the fixed `0x670` aim cannot
  land, so rescue attempts were guaranteed misses. A clean miss with a carved absorber
  now retries the normal placement instead.

### 2026-12-27 — CivSwitchFS `b933977` (Ultima Fury)

Merged `upstream/main` `b933977` into `1.7.1` (`0e0e823`). Brings the resident
VM, worker pool, deterministic fixed `0x670` shot, new wave geometry, Z85 stage
encoding and save-trigger update, and the new host tests. Conflict files:
`persist/core.js`, `src/core.js`, `src/core/logger.mjs`,
`tools/persist-build.mjs`, `tools/test-log-split.mjs`.

Kept our side where it owns the overlay:

- `src/core/steps/promotion.mjs`: replaced the `onElevated` hook and unverified
  helpers with the `fsKaihen` snapshot; the overlay re-arms the retained
  endpoint from that snapshot.
- `src/core.js`: kept the autoloader panel hook, cleanup verdict and verbose
  success lines; dropped the obsolete shot-plan block.
- `src/core/logger.mjs`: kept producer-level level tagging and frame milestones.
- `persist/core.js`: kept panel injection; upstream's lazyLog fallback stays
  removed, so its new `test-persist-log` test was dropped.
- `tools/persist-build.mjs`: combined the panel prelude, hashes, save marker and
  manual payload with upstream's Z85 encoding, decode verification, payload
  minification and relay options; the stage limit was raised for the overlay's
  larger payload, and the ESP32 region limits are checked on every build.
- `tools/test-log-split.mjs` kept our logMilestone tests; `test-anchor.mjs`
  accounts for the tagged info line.
- Parent `check-core-api.mjs` accepts shorthand properties after payload
  minification; `check-persist-payload.mjs` decodes Z85 stages.
- `packages/installer/switch2/source/main.c`: reads the save marker line (plain
  text in current saves, legacy hex in older ones) and takes the manual flag
  from `mode=`; file size is not a mode signal.

Verified: 46 host tests, `check-core-api`, `check-persist-payload`,
`test-log-pipeline`, persist builds (embedded and manual), ESP32 blob limits and
the S2 save build.

### 2026-11-27 — CivSwitchFS `ui`

Merged `upstream/main` `1685978` (8 commits: style pass, guard extraction,
lint/format gates, deduplicated wave verdict/cache-tail, reintroduced verbose
wave summary). Conflict files: `src/core.js`, `config.mjs`, `ipc/domain.js`,
`logger.mjs`, `visuals.mjs`, `wave/orchestration.js`, `tools/bundle.mjs`,
`tools/persist-build.mjs`.

Kept our side where it owns a measured behavior:

- `config.mjs`: 13 `workerRoles` including the two fillers, and `VERBOSE_LOGGING`.
- `wave/orchestration.js`: equal worker priorities (`scheduling.priority`, not
  `+ wi`).
- `logger.mjs`: level-tagged `log`/`verboseLog`/`emitInfo`/`emitOk`/`emitError`.
- `visuals.mjs`: the upstream input controls (no debug input).
- `src/core.js`: timing record, credit line, debug flag, overlay hook.
- `tools/bundle.mjs` / `persist-build.mjs`: payload limits, panel prelude,
  `CORE_SHA256`, `coreSha256`, manual payload.

Non-conflicting upstream refactors were merged. `check-core-api` reports all 33
overlay bindings present; `check-persist-payload`, `test-log-pipeline` and
`run-payload-dry` pass.

### 2026-11-29 — kaihen `20261128.1`

Merged `upstream/main` `455b5ac` (4 commits: LayeredFS, its IPS/NRO patch
support, and the Switch 1 R-launch fix). Conflicts were limited to
`README.md`, `hen/source/game_arm.cpp`, `hen/source/game_arm.hpp`,
`hen/source/server.cpp` and `ro/source/fs_memory.cpp`.

Kept the fork's Switch 1 donor build and donor hash stamp. `01` games still
take the donor path, so an R launch can open hbmenu; upstream's release-Loader
fallback remains for content attributes HEN cannot replace. Upstream's
`publishCodeFsDonor` excludes the donor object from LayeredFS CodeFS hooks.
HEN, RO, bootstrap and libkaihen build with the local devkit. The SD runtime
now uses the 20261128.1 `hbmenu.nro`, bootstrap, RO, HEN, OunceShell and
`kaihen/system.json`; `game/main` and `kaihen/lib` are unchanged. Hardware
testing of LayeredFS, the donor path and the autoloader proof commands is
pending.

### 2026-11-27 — kaihen `switch1-titles`

Merged `upstream/main` `8f76252` (19 commits: RO address search per block, NRO
session limits/release, fsp-ldr root clones, PM completion polling, dynamic
linking/shared libraries, new release layout). The Switch 1 donor-build patch
(`hen/source/donor_build.*`, `game_arm`) auto-merged. HEN, RO and bootstrap
build with libounce 20261127.

The upstream release binaries (`hbmenu.nro`, `game/main`) are not rebuilt here;
`packages/sdcard/vendor` still carries the pinned prebuilts. Update them with
the release target when the SD contents are regenerated.

### 2026-11-27 — NRO v1.2.0

Ported the one behavioral change: the classic trigger's encoded stage is wrapped
in `<span style="display:none">` so the game does not lay out the full hex
payload (`installer-creator/install.py`, `NEWVAL`). The R autoloader persist save
does not use this path. The upstream NRO's version labels are not imported; our
NRO version comes from `packages/userland/version.json`.

## Merge checklist

```sh
cd third_party/CivSwitchFS
node tools/persist-build.mjs --manual-payload
cd ../../packages/userland
node tools/check-core-api.mjs          # overlay bindings vs the built payload
node tools/check-persist-payload.mjs   # panel injected, upstream surface gone
node tools/test-log-pipeline.mjs       # pipeline sinks and replay
node tools/run-payload-dry.mjs         # log path does not throw

# release build
cd ../../third_party/CivSwitchFS
node tools/persist-build.mjs           # embedded, not --manual-payload
cd ../../packages/installer/esp32
python3 tools/make_persist_blobs.py --no-build
python3 tools/make_payload.py
```

Then re-read the constant table above. A merge can revert a constant with no
error at all — the payload builds, the panel draws, and the exploit simply stops
where it used to work.
