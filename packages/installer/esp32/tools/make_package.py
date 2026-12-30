#!/usr/bin/env python3
"""Build the user-facing ESP32 prebuilt zip.

The zip contains the firmware images, flash_prebuilt.py, esp_chips.py and
flash_config.json, but never prod.keys or keys.bin. Run it after
build_and_flash.py has produced build/ or build-<chip>/ and blobs/.

  python3 tools/make_package.py
  python3 tools/make_package.py --chip esp32c3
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
if HERE not in sys.path:
    sys.path.insert(0, HERE)
import esp_chips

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

EXTRAS = [
    ("tools/flash_prebuilt.py", "flash_prebuilt.py"),
    ("tools/esp_chips.py", "esp_chips.py"),
]
KEYS_OFFSET = 0x390000
KEY_PARTITION_SIZE = 0x100


def image_paths(build_dir: str, chip: str) -> list[tuple[str, str, str]]:
    """Return (offset_hex, source_path, package_filename)."""
    cfg = esp_chips.flash_config_for_build(os.path.join(ROOT, build_dir), chip)
    return [
        (hex(cfg["bootloader_offset"]),
         build_dir + "/bootloader/bootloader.bin", "bootloader.bin"),
        ("0x8000",
         build_dir + "/partition_table/partition-table.bin", "partition-table.bin"),
        ("0x10000",
         build_dir + "/esp32-ldn-civ7.bin", esp_chips.app_filename(chip)),
        ("0x110000", "blobs/blob_tpl.bin", "blob_tpl.bin"),
        ("0x290000", "blobs/blob_apply.bin", "blob_apply.bin"),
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


def readme_text(name: str, chip: str, flash: dict, images: list[tuple[str, str, str]]) -> str:
    chip_label = esp_chips.label(chip)
    console = esp_chips.console_kind(chip)
    if esp_chips.has_usb_serial_jtag(chip):
        port_text = "the board's USB-Serial/JTAG port (usually the USB-C port marked USB)"
        port_examples = (
            "macOS:   ls /dev/cu.usbmodem*\n"
            "  Linux:   ls /dev/ttyACM*\n"
            "  Windows: Device Manager -> Ports (COM & LPT), e.g. COM5"
        )
    else:
        port_text = (
            "the board's UART0 USB-UART bridge port (an ESP32-S2/ESP32-C2 "
            "native USB-OTG port is not a flasher port)"
        )
        port_examples = (
            "macOS:   ls /dev/cu.usbserial* /dev/cu.SLAB_USBtoUART /dev/cu.wchusbserial*\n"
            "  Linux:   ls /dev/ttyUSB* /dev/ttyACM*\n"
            "  Windows: Device Manager -> Ports (COM & LPT), e.g. COM5"
        )
    # Keep the table focused on offsets and flat package filenames.
    offset_lines = "\n".join(
        f"  {address:>8}  {filename}"
        for address, _source, filename in images
    )
    return f"""Civ-Autoloader {chip_label} prebuilt firmware
Package: {name}

This package contains the firmware images and a flash helper. It does NOT
contain prod.keys or keys.bin.

Requirements
  - an {chip_label} board with at least 4 MB flash (PSRAM is optional and unused)
  - Python 3.9 or newer (python3 --version)
  - esptool 4.8 or newer (python3 -m esptool version):
      python3 -m pip install --upgrade "esptool>=4.8"
      (esptool 5.x requires Python 3.10+; on Python 3.9 pip installs esptool 4.8.x)
  - a USB data cable and {port_text}

  This package contains firmware for {chip_label} only. Do not flash it to a
  different chip; flash_prebuilt.py checks the chip against this package.

  On macOS, /usr/bin/python3 is 3.9. It can run the helper with esptool 4.8,
  or install Python 3.10+ from python.org or Homebrew for esptool 5.x.

Flash
  python3 flash_prebuilt.py --keys /path/to/prod.keys

Run the script from this unzipped folder. It uses the images next to it and
does not download anything. The serial port is auto-detected; add --port PORT
only if detection fails or several ports are present. Use --list-ports to list
serial ports. Find the port with:
  {port_examples}
On Windows use:  py -3 flash_prebuilt.py ...

The script erases the whole chip by default, writes the firmware and your keys,
and resets the board. The keys go into a separate `keys` partition; the app
image itself contains no console keys. Add --check to validate everything
without touching the board.

Other flashing tools
  Generate a single merged image (including your keys) for Espressif Flash
  Download Tool, esptool-js / web flashers, or any tool that takes one binary
  at address 0x0:

    python3 flash_prebuilt.py --keys /path/to/prod.keys --merged full.bin

  Flash full.bin at address 0x0 with flash mode {flash['mode']}, frequency {flash['freq']}, size {flash['size']}.
  The merged image contains your keys; do not share it.

  Manual image offsets (same layout as partitions.csv):
{offset_lines}
  {hex(KEYS_OFFSET):>8}  keys.bin (generated from your prod.keys)

  Console: {console}. Chip: {chip_label} ({chip}). Bootloader offset: {images[0][0]}.
  Flash settings: mode {flash['mode']}, freq {flash['freq']}, size {flash['size']}.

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
    ap.add_argument("--chip", default=esp_chips.DEFAULT_CHIP,
                    choices=esp_chips.SUPPORTED_CHIPS,
                    help="target chip this package's build was compiled for (default: esp32s3)")
    args = ap.parse_args()

    chip = args.chip
    bdir = esp_chips.build_dir_for(chip)
    build_cfg = esp_chips.flash_config_for_build(os.path.join(ROOT, bdir), chip)
    expected_boot = esp_chips.bootloader_offset(chip)
    if build_cfg["bootloader_offset"] != expected_boot:
        print(
            f"W: build bootloader offset {hex(build_cfg['bootloader_offset'])} differs "
            f"from esp_chips.py value {hex(expected_boot)} for {chip}",
            file=sys.stderr,
        )
    flash = {"mode": build_cfg["mode"], "freq": build_cfg["freq"],
             "size": build_cfg["size"]}
    images = image_paths(bdir, chip)
    name = esp_chips.package_name(chip, version())
    staging = tempfile.mkdtemp(prefix="civ-autoloader-package-")
    folder = os.path.join(staging, name)
    os.makedirs(os.path.join(folder, "LICENSES"))

    missing: list[str] = []
    for source, target in EXTRAS:
        src = os.path.join(ROOT, source)
        if not os.path.exists(src):
            missing.append(src)
            continue
        shutil.copy2(src, os.path.join(folder, target))
    for _address, source, target in images:
        src = os.path.join(ROOT, source)
        if not os.path.exists(src):
            missing.append(src)
            continue
        shutil.copy2(src, os.path.join(folder, target))
    if missing:
        shutil.rmtree(staging, ignore_errors=True)
        print(f"E: {chip} build output is missing (looked in {bdir}/):", file=sys.stderr)
        for path in missing:
            print("     " + path, file=sys.stderr)
        print(f"   Run build_and_flash.py --chip {chip} first.", file=sys.stderr)
        return 1

    manifest = {
        "format": "civ-autoloader.flash",
        "version": 1,
        "package": name,
        "chip": chip,
        "chip_label": esp_chips.label(chip),
        "console": esp_chips.console_kind(chip),
        "flash": flash,
        "images": [
            {"address": address, "file": filename}
            for address, _source, filename in images
        ],
        "keys": {"address": hex(KEYS_OFFSET), "size": hex(KEY_PARTITION_SIZE)},
    }
    with open(os.path.join(folder, "flash_config.json"), "w", encoding="utf-8") as fh:
        json.dump(manifest, fh, indent=2)
        fh.write("\n")

    shutil.copy2(LICENSE, os.path.join(folder, "LICENSE"))
    shutil.copy2(NOTICES, os.path.join(folder, "THIRD_PARTY_NOTICES.md"))
    shutil.copy2(GPL, os.path.join(folder, "LICENSES", "GPL-3.0.txt"))
    shutil.copy2(AGPL, os.path.join(folder, "LICENSES", "AGPL-3.0.txt"))
    shutil.copy2(APACHE, os.path.join(folder, "LICENSES", "Apache-2.0.txt"))
    with open(os.path.join(folder, "README.txt"), "w", encoding="utf-8") as fh:
        fh.write(readme_text(name, chip, flash, images))

    checksummed = [target for _, target in EXTRAS]
    checksummed += [filename for _address, _source, filename in images]
    checksummed += ["flash_config.json", "README.txt", "LICENSE",
                    "THIRD_PARTY_NOTICES.md",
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
    print("contents: firmware images, flash_prebuilt.py, esp_chips.py, "
          "flash_config.json, licenses; no keys")
    return 0


if __name__ == "__main__":
    sys.exit(main())
