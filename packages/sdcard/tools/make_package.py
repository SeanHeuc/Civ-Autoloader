#!/usr/bin/env python3
"""Build the user-facing SD card zip for a release.

The local `stage.py` keeps the optional background FTP plugin so hardware
tests can use it. Release SD zips must not ship that plugin, so this script
stages a copy of `contents/` and removes only `kaihen/plugins/ftpd.nso`.
OunceShell is an app, not a background plugin, and stays in the release.

The zip keeps the SD layout at its root (hbmenu.nro, kaihen/, switch/,
licenses/), so the user copies the zip contents straight to the card.

  python3 packages/sdcard/tools/make_package.py
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import sys
import tempfile
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)                       # packages/sdcard
PROJECT = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
CONTENTS = os.path.join(ROOT, "contents")
VERSION_JSON = os.path.join(PROJECT, "packages", "userland", "version.json")

# Local testing keeps the background plugin; the release zip does not.
EXCLUDE = {
    "kaihen/plugins/ftpd.nso",
}


def version() -> str:
    try:
        with open(VERSION_JSON, encoding="utf-8") as fh:
            raw = json.load(fh).get("version", "0")
    except (OSError, ValueError):
        raw = "0"
    clean = re.sub(r"[^A-Za-z0-9._-]+", "-", str(raw)).strip("-")
    return clean or "0"


def sha256(path: str) -> str:
    digest = hashlib.sha256()
    with open(path, "rb") as fh:
        for block in iter(lambda: fh.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--out", default=os.path.join(PROJECT, "dist"))
    args = ap.parse_args()

    if not os.path.isdir(CONTENTS):
        print("E: packages/sdcard/contents is missing", file=sys.stderr)
        print("   Run: python3 packages/sdcard/stage.py", file=sys.stderr)
        return 1

    name = "civ-autoloader-sd-" + version()
    staging = tempfile.mkdtemp(prefix="civ-autoloader-sd-")
    try:
        copied = 0
        for base, _, files in os.walk(CONTENTS):
            for filename in sorted(files):
                source = os.path.join(base, filename)
                relative = os.path.relpath(source, CONTENTS).replace(os.sep, "/")
                if relative in EXCLUDE:
                    continue
                target = os.path.join(staging, relative)
                os.makedirs(os.path.dirname(target), exist_ok=True)
                shutil.copy2(source, target)
                copied += 1

        os.makedirs(args.out, exist_ok=True)
        archive = os.path.join(args.out, name + ".zip")
        with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as zf:
            for base, _, files in os.walk(staging):
                for filename in sorted(files):
                    path = os.path.join(base, filename)
                    zf.write(path, os.path.relpath(path, staging))
    finally:
        shutil.rmtree(staging, ignore_errors=True)

    size = os.path.getsize(archive)
    print(f"wrote {archive} ({size / (1024 * 1024):.1f} MiB, {copied} files)")
    print("excluded: " + ", ".join(sorted(EXCLUDE)))
    print("sha256: " + sha256(archive))
    return 0


if __name__ == "__main__":
    sys.exit(main())
