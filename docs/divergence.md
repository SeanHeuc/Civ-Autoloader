# Divergence from upstream

This tree is upstream [CivSwitchFS](https://github.com/ItsNerisma/CivSwitchFS)
plus the autoloader. Everything below is a deliberate difference. A merge that
silently reverts one of these changes the behaviour we measured on hardware, and
most of them fail without any error at build time.

## The autoloader overlay

- `src/core/autoloader.mjs`, `autoloader-fs.mjs`, `autoloader-kaihen.mjs` and
  `timing-slot.mjs` are ours.
- `src/core.js` passes `onElevated: runAutoloaderStage` to `runPromotionStep`.
  Upstream's `core.js` has no such hook. A merge dropped it once and the payload
  finished after the FS stage without ever starting kaiHEN — the screen said
  "You just Civ Sevened your machine" and then nothing.
- `src/core/logger.mjs` tags at the producer: `log()` is info, `verboseLog()` is
  debug. Upstream emits bare strings, and this pipeline treats an unmarked line
  as developer detail, so without the tagging every stage line would reach the
  socket and none would reach the screen.
- `autoloader-fs.mjs` converts a dedicated clone of the save filesystem for
  donor capture and keeps it open. Never call `ConvertToDomain` on the shared
  `savedHandle`: a converted session rejects plain path commands, so the final
  `/hole` delete/commit returns `0x25A0B` and forces the `/hole` fallback.
  Upstream and the reference chains likewise keep a separate converted donor
  session and use a fresh save clone for cleanup.

## Functions upstream deletes but the overlay uses

Upstream deletes "dead code" aggressively. The overlay is not upstream, so a
function it calls can vanish with no build error: the destructuring yields
`undefined` and the failure appears on the console, mid-install.

| function | module | used by |
|---|---|---|
| `ipcSimpleCmd` | `src/core/ipc/filesystem.js` | `exportSmHandle` (GetEventHandle) |
| `sendDomainCmdB` | `src/core/ipc/domain.js` | RO loader commands |
| `launchRawWorker` | `src/core/threads.js` | SD probe, RO donor staging, kaiHEN launch |

`packages/userland/tools/check-core-api.mjs` reads the built payload's
`__CIVSWITCH_CORE_API__` and verifies every name the overlay destructures is
provided. Run it after every merge.

## Exploit constants measured on this console

| constant | upstream | here | why |
|---|---|---|---|
| `FIELD_MINIMUM_CACHE_HELD` | `0x2810` | `0x2690` | At `0x2690` the alias copy is complete here: `readback=aliased`, snapshot captured, 13 candidates, address verified, user storage verified, kaiHEN booted. At `0x2810` every wave was rejected and the step never ran. |
| `workerRoles` | 11 roles (no fillers) | 13 roles | With 11 the cache holds `0x690` — below even the `0x2600` floor — so every control wave is rejected with `reject=pre-release` and the campaign never reaches the positive waves. The two filler roles are worth exactly `0x2000`. |
| worker priority | `base + index` | `base` | Staggering makes the trigger (role 12) the lowest priority of the set. One wave was observed where it never signalled its gates: the guards waited, `svcWaitSynchronization` timed out after five seconds, and the run ended "worker state unsafe" with cleanup skipped (hard reboot). Equal priorities round-robin, so no role can be starved. |
| `VERBOSE_LOGGING` | `false` | `true`, not a flag | The per-wave timing tables are what diagnoses a failed window. They are debug-level: the panel hides them in a normal run and shows them in the --debug-ui build. It is not a build flag because the collection allocates strings on the same heap the race is calibrated against: on/off is a different heap, not a different log level. Every verified run had it on. |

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

### 2026-12-27 — CivSwitchFS `b933977` (Ultima Fury)

Merged `upstream/main` `b933977` into `1.7.0` (`0e0e823`). Brings the resident
VM, worker pool, deterministic fixed `0x670` shot, new wave geometry, Z85 stage
encoding and save-trigger update, and the new host tests. Conflict files:
`persist/core.js`, `src/core.js`, `src/core/logger.mjs`,
`tools/persist-build.mjs`, `tools/test-log-split.mjs`.

Kept our side where it owns the overlay:

- `src/core/steps/promotion.mjs`: restored the `onElevated` hook and the
  unverified/compare memory helpers the overlay uses; upstream removed them.
- `src/core.js`: kept the autoloader panel hook, cleanup verdict and verbose
  success lines; dropped the obsolete shot-plan block.
- `src/core/logger.mjs`: kept producer-level level tagging and frame milestones.
- `persist/core.js`: kept panel injection; upstream's lazyLog fallback stays
  removed, so its new `test-persist-log` test was dropped.
- `tools/persist-build.mjs`: combined the panel prelude, hashes, save marker and
  manual payload with upstream's Z85 encoding, decode verification, payload
  minification and relay options; `MAX_STAGE_BYTES` is 256000 for the overlay's
  larger payload (ESP32 apply blob: 314288 of 327676 bytes).
- `tools/test-log-split.mjs` kept our logMilestone tests; `test-anchor.mjs`
  accounts for the tagged info line.
- Parent `check-core-api.mjs` accepts shorthand properties after payload
  minification; `check-persist-payload.mjs` decodes Z85 stages.

Verified: 46 host tests, `check-core-api`, `check-persist-payload`,
`test-log-pipeline`, persist builds (embedded stage 213021 B, bootstrap
235711 B, payload 469111 B), ESP32 blob limits and the S2 save build.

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
