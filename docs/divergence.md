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

The Gamepad API exists in the save payload but returns **zero pads**, so
`navigator.getGamepads()` cannot see R1. The game's own input system exposes
R1 as the `navigate-input` event `nav-shell-next`:

```text
InputNavigationAction.SHELL_NEXT = 64
InputKeys.PAD_RSHOULDER = 134
```

`src/core/visuals.mjs` listens for `navigate-input` and calls
`requestDebugMode()` on `nav-shell-next` START/HOLD. L1 is
`nav-shell-previous` (`SHELL_PREVIOUS = 128`). Press R1 after the panel
appears; no Gamepad polling and no guessed action names are involved.

The verbose **collection** stays on in every run (`VERBOSE_LOGGING = true`);
R1 changes what is shown, not the heap/timing. Y only toggles verbose emission
at runtime; it is not a debug trigger.

### Debug chat path (separate from the autoloader)

`python3 tools/make_payload.py --plain` builds a chat payload that leaves
`remote_js_loader()` in place. The board sends it over the lobby; the game runs
the userland exploit and opens TCP `:9026`. From the Mac:

```sh
python3 packages/userland/tools/tcp-raw-payload.py <console-ip> \
    packages/userland/tools/input-probe2.js --out logs/input-probe2.log
```

This is the stage-one raw/FIN protocol, not the stage-two length-prefixed one.
No save is installed and no autoloader stage runs. The probe discovered the
input API above; keep it for future game-API work. Restore the normal chat
payload with `python3 tools/make_payload.py` (no `--plain`) afterwards.

### Timezone (probe result)

The game's WebKit has **no `Intl`**, and its `Date` is UTC
(`getTimezoneOffset() == 0`, `GMT+0000`). The only local time is the game's
`time:u` service:

```text
SM GetService "time:u"
  command 0 -> clock service
  command 3 -> timezone service
clock command 0 -> current POSIX seconds
timezone command 101 (ToCalendarTime) -> offset at reply+0x1C, in seconds
```

`udp_loader.js` `probe_game_time()` does exactly this and stores
`__AUTOLOADER_TZ_OFFSET = offset / 60` (minutes); the panel adds it to
`Date.now()`. Probe result on this console: `offsetSeconds=32400`,
`offsetMinutes=540` — **UTC+9**. The sign is "seconds east of UTC", so the UI
adds it directly.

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
