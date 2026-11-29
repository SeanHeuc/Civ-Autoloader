# Release checklist

## Notes

Every release note must include the **bundled kaiHEN version and link**:

```markdown
## Bundled kaiHEN

[20261128.1](https://github.com/SeanHeuc/kaihen/releases/tag/20261128.1) — official version 20261128.1 plus Switch 1 title support.
```

The values live in `versions.json` under `upstream.kaihen`:

```json
"bundle_release": "20261128.1",
"bundle_release_url": "https://github.com/SeanHeuc/kaihen/releases/tag/20261128.1"
```

Update both fields whenever the bundled HEN/RO/bootstrap changes, then use
them in the release notes. Do not write the release notes without this line.

## Draft first

Create the GitHub release as a **draft**, review the rendered page, then
publish. Do not publish directly.

## Assets

- `dist/civ-autoloader-esp32-<version>.zip`
- `dist/civ-autoloader-sd-<version>.zip`
- `packages/transport/nro/civ-autoloader-nx.nro`
- `dist/SHA256SUMS.txt`

Verify the uploaded assets with `shasum -a 256 -c SHA256SUMS.txt`.
