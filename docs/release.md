# Release checklist

## Notes

Every release note must include the **compatible kaiHEN range and the
recommended release link**:

```markdown
## kaiHEN compatibility

- **Minimum:** kaiHEN 20261127.1.
- **Recommended:** our [kaiHEN latest](https://github.com/SeanHeuc/kaihen/releases/latest),
  currently 20261201.2.
```

This project **does not bundle kaiHEN**. The SD card is prepared from the
kaiHEN release; the autoloader release must not ship a `kaihen/` tree or an SD
zip containing one.

The values live in `versions.json` under `upstream.kaihen`:

```json
"minimum_release": "20261127.1",
"recommended_release": "20261201.2",
"recommended_release_url": "https://github.com/SeanHeuc/kaihen/releases/latest"
```

Update both fields whenever the recommended kaiHEN changes, then use them in
the release notes. Do not write the release notes without this section.

## Draft first

Create the GitHub release as a **draft**, review the rendered page, then
publish. Do not publish directly.

## Assets

- `dist/civ-autoloader-esp32-<version>.zip`
- `packages/installer/nx1-installer/civ-autoloader-nx.nro`
- `packages/installer/nx2/civ-autoloader-nx2.nro`
- `dist/SHA256SUMS.txt`

There is no `civ-autoloader-sd-<version>.zip`: the SD card files come from the
kaiHEN release.

Verify the uploaded assets with `shasum -a 256 -c SHA256SUMS.txt`.
