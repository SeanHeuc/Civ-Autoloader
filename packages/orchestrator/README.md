# orchestrator

The orchestrator is currently `third_party/CivSwitchFS/src/core/autoloader.mjs`.
It runs after the FS attempt loop and a clean retained promotion:

```text
openFsKaihenInput()           # re-arm retained endpoint from fsKaihen
runFs(input)                  # FS facade: SD handle, PM, RO, promotion
createKaihen(fs)              # kaiHEN facade
kaihen.prepare()              # SD layout + SD-root RO donor + cached HEN files
if kaihenAuto && !dev: boot() # one-click path
fs.requestCleanExit()         # clean game close after HEN startup (unless disabled)
```

A failure before HEN startup retires the endpoint and closes the chain's
handles. `kaihenAuto` is **true** by default. `devMode` (or
`globalThis.__CIVSWITCH_DEV__`) skips automatic boot. The firmware build stamps
`BUILD_UTC` into this file and restores it afterwards.

The next refactor is to move this file to `packages/orchestrator/` and have the
CFS build import it, so the FS fork stays clean. Until then, the file lives in
the CFS checkout and is listed in `versions.json`.
