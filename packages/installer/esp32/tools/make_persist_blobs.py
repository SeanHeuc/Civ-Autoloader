#!/usr/bin/env python3
"""Build blob_tpl.bin and blob_apply.bin for the persistent autoloader save.

The CivSwitchFS persist build produces:

  dist/persist/save-template.bin     pristine Civ7 save template
  dist/persist/persist-bootstrap.js  save installer + compressed CFS stage

The ESP32 streams the template as T<i> chunks and the bootstrap as J<i>
chunks. The console writes the save; Load Game then runs the autoloader.

The build output is removed before every rebuild: `dist/` is gitignored, so a
checkout or reset leaves the previous payload in place and a later build would
glue old and new files together. Pass --no-build to reuse an existing build.

`--manual-payload` installs the development save instead: after Load Game it
mounts the panel and listens on TCP :9026, and the operator sends
`dist/persist/tcp-payload.js` with `packages/userland/tools/tcp-payload.py`.
"""
from __future__ import annotations

import argparse
import base64
import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
PROJECT = os.path.dirname(os.path.dirname(os.path.dirname(ROOT)))
CFS = os.path.join(PROJECT, "third_party", "CivSwitchFS")
BLOBS = os.path.join(ROOT, "blobs")
# The firmware writes the blobs at fixed offsets inside the 0x280000 `storage`
# partition: TPL_OFF 0x000000, APPLY_OFF 0x180000, CFS_OFF 0x1D0000,
# LOADERJS_OFF 0x240000. The encoded blob (including its u32 length) must fit
# its own region. APPLY grew to 0x50000 when the 1.6.0 bootstrap crossed
# 0x40000; CFS and LOADERJS moved up by 0x10000 to make room and keep every
# region disjoint. The compact layout fits 4 MB flash modules.
MAX_TEMPLATE_ENCODED = 0x180000 - 4
MAX_BOOTSTRAP_ENCODED = 0x50000 - 4


def write_blob(path: str, data: bytes) -> int:
    encoded = base64.b64encode(data)
    with open(path, "wb") as fh:
        fh.write(struct.pack("<I", len(encoded)))
        fh.write(encoded)
    return len(encoded)


def check_build_matches_source(root: str, dist: str) -> str | None:
    """Returns an error string when dist/ was not built from the current source."""
    manifest = os.path.join(dist, "persist", "install-image.json")
    core = os.path.join(root, "persist", "core.js")
    if not os.path.exists(manifest):
        return None
    try:
        recorded = json.load(open(manifest, encoding="utf-8"))["coreSha256"]
    except (OSError, ValueError, KeyError):
        return None
    actual = hashlib.sha256(open(core, "rb").read()).hexdigest()
    if recorded == actual:
        return None
    return (f"{dist} was built from a different persist/core.js "
            f"(recorded {recorded[:12]}, actual {actual[:12]}); "
            f"drop --no-build or remove {dist}")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--cfs", default=CFS, help="CivSwitchFS checkout")
    ap.add_argument("--out", default=BLOBS)
    ap.add_argument("--no-build", action="store_true",
                    help="use an existing dist/persist build")
    ap.add_argument("--manual-payload", action="store_true",
                    help="build the save as a TCP :9026 listener instead of "
                         "embedding the stage-two payload (development)")
    args = ap.parse_args()

    root = os.path.abspath(args.cfs)
    dist = os.path.join(root, "dist")
    if not args.no_build:
        # `dist/` is gitignored, so it survives checkouts and resets. A stale
        # build from another revision would be silently reused (the persist
        # build overwrites its own outputs but does not prune the tree),
        # producing a blob that mixes two payloads. Start from nothing every
        # time.
        if os.path.isdir(dist):
            shutil.rmtree(dist)
            print(f"removed stale build: {dist}")
        command = ["node", "tools/persist-build.mjs"]
        if args.manual_payload:
            command.append("--manual-payload")
        subprocess.run(command, cwd=root, check=True)
    else:
        mismatch = check_build_matches_source(root, dist)
        if mismatch:
            print(f"E: {mismatch}", file=sys.stderr)
            return 1

    template = open(os.path.join(dist, "persist",
                                 "save-template.bin"), "rb").read()
    bootstrap = open(os.path.join(dist, "persist",
                                  "persist-bootstrap.js"), "rb").read()
    template_encoded = 4 + ((len(template) + 2) // 3) * 4
    bootstrap_encoded = 4 + ((len(bootstrap) + 2) // 3) * 4
    if not template or template_encoded > MAX_TEMPLATE_ENCODED:
        print(f"E: template needs {template_encoded} bytes; region holds "
              f"{MAX_TEMPLATE_ENCODED}", file=sys.stderr)
        return 1
    if not bootstrap or bootstrap_encoded > MAX_BOOTSTRAP_ENCODED:
        print(f"E: bootstrap needs {bootstrap_encoded} bytes; region holds "
              f"{MAX_BOOTSTRAP_ENCODED}", file=sys.stderr)
        return 1

    os.makedirs(args.out, exist_ok=True)
    tpl_len = write_blob(os.path.join(args.out, "blob_tpl.bin"), template)
    apply_len = write_blob(os.path.join(args.out, "blob_apply.bin"), bootstrap)
    print(f"template {len(template)} -> base64 {tpl_len}")
    print(f"bootstrap {len(bootstrap)} -> base64 {apply_len}")
    print(f"wrote {args.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
