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
| `VERBOSE_LOGGING` | `false` | `true`, not a flag | The per-wave timing tables are what diagnoses a failed window. They are debug-level: the panel hides them in a normal run and shows them in the R1 debug run. It is not a build flag because the collection allocates strings on the same heap the race is calibrated against: on/off is a different heap, not a different log level. Every verified run had it on. |

## UI and logging

- `src/core/visuals.mjs` is upstream's `<pre>` console. We never call
  `installLoaderLogPatch()`. The panel is `packages/userland/lib/ui.mjs`,
  injected into the standalone by `tools/persist-build.mjs` and imported by the
  payload through `src/core/ui.mjs`.
- `persist/core.js` carries our log sink and the length-framed loader. Upstream
  wraps `window.log`; we register a sink on the shared pipeline instead, because
  wrapping was how one layer silently replaced another.

## Debug mode (R1 at Load Game)

`persist/core.js` polls the standard gamepad for a short window before it
replaces the game's UI: tap R1 (button 5) repeatedly after choosing **Load
Game**, until the panel appears. The Load Game menu may consume the first
press, so a single hold is not enough. A press after the panel is also caught
by the gamepad poll and the engine's R1 action names.

- `src/core/autoloader-fs.mjs` stops filtering its address-level detail to the
  milestone prefixes.
- `packages/userland/lib/ui.mjs` shows `debug` lines (dim) and stops running the
  copy table over them, so a diagnostic line containing "Cleanup failed" cannot
  end the panel.
- `src/core/visuals.mjs` still polls the gamepad and accepts the engine's R1
  action names; the first R1 press latches the same flag if the early poll
  missed it.
- The verbose **collection** stays on in every run (`VERBOSE_LOGGING = true`);
  R1 changes what is shown, not the heap/timing. Y only toggles verbose
  emission at runtime; it is not a debug trigger.

The old startup line `Verbose logging is on (controller Y toggles the mode).` is
gone; the debug run announces itself once.

## Upstream sync log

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
- `visuals.mjs`: our R1/`onDebugMode` input control.
- `src/core.js`: timing record, credit line, debug wiring, overlay hook.
- `tools/bundle.mjs` / `persist-build.mjs`: payload limits, panel prelude,
  `CORE_SHA256`, `coreSha256`, manual payload.

Non-conflicting upstream refactors were merged. `check-core-api` reports all 33
overlay bindings present; `check-persist-payload`, `test-log-pipeline` and
`run-payload-dry` pass.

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
cd ../../packages/firmware/esp32
python3 tools/make_persist_blobs.py --no-build
python3 tools/make_payload.py
```

Then re-read the constant table above. A merge can revert a constant with no
error at all — the payload builds, the panel draws, and the exploit simply stops
where it used to work.
