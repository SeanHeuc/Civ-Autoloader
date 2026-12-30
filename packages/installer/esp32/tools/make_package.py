#!/usr/bin/env python3
"""Build the user-facing ESP32 prebuilt zip.

The zip contains the firmware images and flash_prebuilt.py, but never
prod.keys or keys.bin. Run it after build_and_flash.py has produced build/ and
blobs/.

  python3 tools/make_package.py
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
ROOT = os.path.dirname(HERE)                       # packages/installer/esp32
PROJECT = os.path.dirname(os.path.dirname(os.path.dirname(ROOT)))
VERSION_JSON = os.path.join(PROJECT, "packages", "userland", "version.json")
README = os.path.join(PROJECT, "README.md")
LICENSE = os.path.join(PROJECT, "LICENSE")
NOTICES = os.path.join(PROJECT, "THIRD_PARTY_NOTICES.md")
GPL = os.path.join(PROJECT, "packages", "installer", "linux",
                   "LICENSE-CivSwitchLDN-GPL-3.0.txt")
AGPL = os.path.join(ROOT, "LICENSE-AGPL-3.0.txt")
APACHE = os.path.join(ROOT, "LICENSE-APACHE-2.0.txt")

def build_dir_for(chip: str) -> str:
    return "build" if chip == "esp32s3" else "build-" + chip


def image_paths(build_dir: str) -> list[tuple[str, str]]:
    return [
        (build_dir + "/bootloader/bootloader.bin", "bootloader.bin"),
        (build_dir + "/partition_table/partition-table.bin", "partition-table.bin"),
        (build_dir + "/esp32-ldn-civ7.bin", "Civ-Autoloader-esp32.bin"),
        ("blobs/blob_tpl.bin", "blob_tpl.bin"),
        ("blobs/blob_apply.bin", "blob_apply.bin"),
]
EXTRAS = [
    ("tools/flash_prebuilt.py", "flash_prebuilt.py"),
]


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


def readme_text(name: str, chip: str) -> str:
    chip_label = "ESP32-S3" if chip == "esp32s3" else "ESP32-C3"
    return f"""Civ-Autoloader {chip_label} prebuilt firmware
Package: {name}

This package contains the firmware images and a flash helper. It does NOT
contain prod.keys.

Requirements
  - an {chip_label} board with at least 4 MB flash (PSRAM is optional and unused)
  - Python 3.10 or newer (python3 --version)
  - esptool 5.0 or newer (python3 -m esptool version):
      python3 -m pip install --upgrade "esptool>=5"
  - a USB-C data cable and the board's USB-Serial/JTAG port

  This package contains firmware for {chip_label} only. Do not flash it to a
  different chip; flash_prebuilt.py checks the chip against this package.

  On macOS, /usr/bin/python3 may be Python 3.9. Use a Python 3.10+ install
  from python.org or Homebrew and install esptool into that interpreter.

Flash
  python3 flash_prebuilt.py --keys /path/to/prod.keys

Run the script from this unzipped folder. It uses the images next to it and
does not download anything. The serial port is auto-detected; add --port PORT
only if detection fails or several ports are present. Find the port with:
  macOS:   ls /dev/cu.usbmodem*
  Linux:   ls /dev/ttyACM*
  Windows: Device Manager -> Ports (COM & LPT), e.g. COM5
On Windows use:  py -3 flash_prebuilt.py ...

The script erases the whole chip by default, writes the firmware and your keys,
and resets the board. The keys go into a separate `keys` partition; the app
image itself contains no console keys. Add --check to validate everything
without touching the board.

After flashing
  1. Create the Civ VII wireless lobby
     (MULTIPLAYER -> WIRELESS -> CREATE GAME -> HOST LOBBY).
  2. Press BOOT once on the board.
  3. Wait for "Install finished", restart Civ VII, then Load Game.

A full erase removes any previous autoloader save; the BOOT step installs the
current one.

Source and license
  https://github.com/SeanHeuc/civ-autoloader
The ESP32 LDN transport is GPL-3.0-only/AGPL-3.0; see LICENSE,
THIRD_PARTY_NOTICES.md and LICENSES/. The JavaScript payloads remain MIT.
"""


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--out", default=os.path.join(PROJECT, "dist"))
    ap.add_argument("--chip", default="esp32s3", choices=("esp32s3", "esp32c3"),
                    help="target chip this package's build was compiled for (default: esp32s3)")
    args = ap.parse_args()

    chip = args.chip
    bdir = build_dir_for(chip)
    images = image_paths(bdir)
    prefix = "esp32" if chip == "esp32s3" else chip
    name = f"Civ-Autoloader-{prefix}-{version()}"
    staging = tempfile.mkdtemp(prefix="civ-autoloader-package-")
    folder = os.path.join(staging, name)
    os.makedirs(os.path.join(folder, "LICENSES"))

    missing: list[str] = []
    for source, target in images + EXTRAS:
        path = os.path.join(ROOT, source)
        if not os.path.exists(path):
            missing.append(path)
            continue
        shutil.copy2(path, os.path.join(folder, target))
    if missing:
        shutil.rmtree(staging, ignore_errors=True)
        print(f"E: {chip} build output is missing (looked in {bdir}/):", file=sys.stderr)
        for path in missing:
            print("     " + path, file=sys.stderr)
        print(f"   Run build_and_flash.py --chip {chip} first.", file=sys.stderr)
        return 1

    shutil.copy2(LICENSE, os.path.join(folder, "LICENSE"))
    shutil.copy2(NOTICES, os.path.join(folder, "THIRD_PARTY_NOTICES.md"))
    shutil.copy2(GPL, os.path.join(folder, "LICENSES", "GPL-3.0.txt"))
    shutil.copy2(AGPL, os.path.join(folder, "LICENSES", "AGPL-3.0.txt"))
    shutil.copy2(APACHE, os.path.join(folder, "LICENSES", "Apache-2.0.txt"))
    with open(os.path.join(folder, "README.txt"), "w", encoding="utf-8") as fh:
        fh.write(readme_text(name, chip))

    checksummed = [target for _, target in images + EXTRAS]
    checksummed += ["README.txt", "LICENSE", "THIRD_PARTY_NOTICES.md",
                    "LICENSES/GPL-3.0.txt", "LICENSES/AGPL-3.0.txt",
                    "LICENSES/Apache-2.0.txt"]
    with open(os.path.join(folder, "SHA256SUMS"), "w", encoding="utf-8") as fh:
        for target in checksummed:
            fh.write(f"{sha256(os.path.join(folder, target))}  {target}\n")

    os.makedirs(args.out, exist_ok=True)
    archive = os.path.join(args.out, name + ".zip")
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as zf:
        for base, _, files in os.walk(folder):
            for filename in sorted(files):
                path = os.path.join(base, filename)
                zf.write(path, os.path.relpath(path, staging))
    shutil.rmtree(staging, ignore_errors=True)

    size = os.path.getsize(archive)
    print(f"wrote {archive} ({size / (1024 * 1024):.1f} MiB)")
    print("contents: firmware images, flash_prebuilt.py, licenses; no keys")
    return 0


if __name__ == "__main__":
    sys.exit(main())
