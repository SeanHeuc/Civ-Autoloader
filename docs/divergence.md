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
| `VERBOSE_LOGGING` | `false` | `true`, not a flag | The per-wave timing tables are what diagnoses a failed window. They are debug-level, so the panel never shows them. It is not a build flag because the collection allocates strings on the same heap the race is calibrated against: on/off is a different heap, not a different log level. Every verified run had it on. |

## UI and logging

- `src/core/visuals.mjs` is upstream's `<pre>` console. We never call
  `installLoaderLogPatch()`. The panel is `packages/userland/lib/ui.mjs`,
  injected into the standalone by `tools/persist-build.mjs` and imported by the
  payload through `src/core/ui.mjs`.
- `persist/core.js` carries our log sink and the length-framed loader. Upstream
  wraps `window.log`; we register a sink on the shared pipeline instead, because
  wrapping was how one layer silently replaced another.

## Merge checklist

```sh
cd third_party/CivSwitchFS
node tools/persist-build.mjs --manual-payload
cd ../../packages/userland
node tools/check-core-api.mjs          # overlay bindings vs the built payload
node tools/check-persist-payload.mjs   # panel injected, upstream surface gone
node tools/test-log-pipeline.mjs       # pipeline sinks and replay
```

Then re-read the constant table above. A merge can revert a constant with no
error at all — the payload builds, the panel draws, and the exploit simply stops
where it used to work.
