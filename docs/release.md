# Release checklist

## Notes

Every release note must include the **compatible kaiHEN range and the
recommended release link**:

```markdown
## kaiHEN compatibility

- **Minimum:** kaiHEN 20261127.1.
- **Recommended:** official [kaiHEN latest](https://github.com/ouncebrew/kaihen/releases/latest).
```

This project **does not bundle kaiHEN**. The SD card is prepared from the
kaiHEN release; the autoloader release must not ship a `kaihen/` tree or an SD
zip containing one.

The values live in `versions.json` under `upstream.kaihen`:

```json
"minimum_release": "20261127.1",
"recommended_release_url": "https://github.com/ouncebrew/kaihen/releases/latest"
```

Update them whenever the minimum kaiHEN changes, then use them in the release
notes. Do not write the release notes without this section. The notes link to
the latest release and do not name a version, so they do not go stale.

## Draft first

Create the GitHub release as a **draft**, review the rendered page, then
publish. Do not publish directly.

## Assets

- `dist/Civ-Autoloader-esp32-<version>.zip` (ESP32-S3 default package)
- optional per-chip packages when built: `dist/Civ-Autoloader-esp32c3-<version>.zip`,
  `esp32c6`, `esp32c2`, `esp32s2`, `esp32-classic`
- `packages/installer/switch1/Civ-Autoloader-S1.nro`
- `packages/installer/switch2/Civ-Autoloader-S2.nro`
- `dist/SHA256SUMS.txt`

There is no `civ-autoloader-sd-<version>.zip`: the SD card files come from the
kaiHEN release.

Verify the uploaded assets with `shasum -a 256 -c SHA256SUMS.txt`.
