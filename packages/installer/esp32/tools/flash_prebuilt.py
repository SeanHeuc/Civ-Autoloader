#!/usr/bin/env python3
"""Flash the prebuilt civ-autoloader ESP32 package in this folder.

The package contains the firmware images and this script, but no console keys.
Run it from the unzipped package:

  python3 flash_prebuilt.py --keys /path/to/prod.keys

The serial port is auto-detected. Add --port PORT if auto-detection fails or
several ports are present (macOS: ls /dev/cu.usbmodem*; Linux: ls /dev/ttyACM*;
Windows: COM5).

It writes the four LDN keys into a small CRC-checked blob, does a full chip
erase, and flashes the firmware plus that key blob.

Requirements: Python 3.10+ and esptool 5.0+
  python3 -m pip install --upgrade "esptool>=5"
"""
from __future__ import annotations

import argparse
import hashlib
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))

MIN_PYTHON = (3, 10)
MIN_ESTOOL = (5, 0)

MAGIC = b"CIVK"
VERSION = 1
PARTITION_SIZE = 0x100
NEEDED = [
    "aes_kek_generation_source",
    "aes_key_generation_source",
    "master_key_00",
    "master_key_12",
]

# address, file. These offsets are the layout in partitions.csv and must match
# the app's `storage` / `keys` partitions.
IMAGES = [
    ("0x0", "bootloader.bin"),
    ("0x8000", "partition-table.bin"),
    ("0x10000", "Civ-Autoloader-esp32.bin"),
    ("0x110000", "blob_tpl.bin"),
    ("0x290000", "blob_apply.bin"),
]
KEYS_OFFSET = "0x390000"


def load_keys(path: str) -> dict[str, bytes]:
    keys: dict[str, bytes] = {}
    with open(path, encoding="utf-8", errors="replace") as fh:
        for line in fh:
            line = line.strip()
            if not line or line.startswith("#") or "=" not in line:
                continue
            name, value = line.split("=", 1)
            name = name.strip()
            value = value.strip().replace(" ", "")
            try:
                keys[name] = bytes.fromhex(value)
            except ValueError:
                continue
    return keys


def build_key_blob(keys: dict[str, bytes]) -> bytes:
    missing = [name for name in NEEDED if name not in keys]
    if missing:
        raise ValueError("prod.keys is missing: " + ", ".join(missing))
    for name in NEEDED:
        if len(keys[name]) != 16:
            raise ValueError(f"{name} must be 16 bytes, got {len(keys[name])}")

    # The firmware validates this with esp_rom_crc32_le(0, ...), which is
    # bit-identical to zlib.crc32 for the same bytes.
    body = struct.pack(
        "<4sHH16s16s16s16s",
        MAGIC,
        VERSION,
        0,
        keys["aes_kek_generation_source"],
        keys["aes_key_generation_source"],
        keys["master_key_00"],
        keys["master_key_12"],
    )
    blob = body + struct.pack("<I", zlib.crc32(body) & 0xFFFFFFFF)
    if len(blob) > PARTITION_SIZE:
        raise ValueError("key blob is larger than the keys partition")
    return blob


def sha256(path: str) -> str:
    digest = hashlib.sha256()
    with open(path, "rb") as fh:
        for block in iter(lambda: fh.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def verify_checksums(package: str) -> None:
    sums = os.path.join(package, "SHA256SUMS")
    if not os.path.exists(sums):
        raise SystemExit(
            "E: SHA256SUMS is missing.\n"
            "   Run this script from the unzipped ESP32 package."
        )
    with open(sums, encoding="utf-8") as fh:
        for line in fh:
            line = line.strip()
            if not line:
                continue
            parts = line.split(None, 1)
            if len(parts) != 2:
                raise SystemExit(f"E: bad SHA256SUMS line: {line}")
            expected, name = parts
            path = os.path.join(package, name.lstrip("*"))
            if not os.path.exists(path):
                raise SystemExit(f"E: package is missing {name}")
            actual = sha256(path)
            if actual.lower() != expected.lower():
                raise SystemExit(f"E: checksum mismatch for {name}")
    print("package checksums: OK")


def find_esptool() -> tuple[list[str], str] | None:
    candidates = [
        [sys.executable, "-m", "esptool"],
        ["esptool.py"],
        ["esptool"],
    ]
    for command in candidates:
        try:
            result = subprocess.run(
                command + ["version"], capture_output=True, text=True, timeout=20
            )
        except (OSError, subprocess.TimeoutExpired):
            continue
        if result.returncode == 0:
            output = (result.stdout or "") + (result.stderr or "")
            lines = [line.strip() for line in output.splitlines() if line.strip()]
            return command, (lines[0] if lines else "")
    return None


def parse_esptool_version(text: str) -> tuple[int, int] | None:
    match = re.search(r"(\d+)\.(\d+)", text)
    if not match:
        return None
    return int(match.group(1)), int(match.group(2))


def connection_hint() -> None:
    print(
        "   If esptool cannot connect, hold BOOT, tap RESET, release BOOT, "
        "then retry.\n"
        "   If several serial ports exist, pass --port PORT (macOS: "
        "ls /dev/cu.usbmodem*; Linux: ls /dev/ttyACM*; Windows: COM5).",
        file=sys.stderr,
    )


def package_images(package: str) -> list[tuple[str, str]]:
    images: list[tuple[str, str]] = []
    missing: list[str] = []
    for address, name in IMAGES:
        path = os.path.join(package, name)
        if not os.path.exists(path):
            missing.append(path)
        else:
            images.append((address, path))
    if missing:
        print("E: package is incomplete:", file=sys.stderr)
        for path in missing:
            print("     " + path, file=sys.stderr)
        raise SystemExit(1)
    return images


def main() -> int:
    ap = argparse.ArgumentParser(
        description="Flash the prebuilt civ-autoloader ESP32 package."
    )
    ap.add_argument("--keys", required=True, help="path to your prod.keys")
    ap.add_argument(
        "--port",
        default=os.environ.get("ESPPORT", ""),
        help="optional serial port (default: let esptool auto-detect)",
    )
    ap.add_argument("--baud", type=int, default=460800, help="flash baud rate")
    ap.add_argument(
        "--no-erase",
        action="store_true",
        help="skip the full chip erase (advanced: only for an already-erased board)",
    )
    ap.add_argument(
        "--keep-keys",
        action="store_true",
        help="keep the generated keys.bin instead of deleting it",
    )
    ap.add_argument(
        "--check",
        action="store_true",
        help="validate the package and keys, print the esptool command, do not flash",
    )
    ap.add_argument("--chip", default=None, choices=("esp32s3", "esp32c3"),
                    help="target chip (default: auto-detect from package folder name)")
    args = ap.parse_args()

    detected_chip = "esp32c3" if "esp32c3" in os.path.basename(HERE).lower() else "esp32s3"
    if args.chip is None:
        args.chip = detected_chip
    elif args.chip != detected_chip:
        print(f"E: this package is built for {detected_chip}, but --chip {args.chip} was given.\n"
              f"   Use the {args.chip} package or omit --chip to use {detected_chip}.",
              file=sys.stderr)
        return 1

    if sys.version_info < MIN_PYTHON:
        print(
            "E: Python 3.10 or newer is required "
            f"(found {sys.version.split()[0]}).\n"
            "   esptool 5.x requires Python 3.10+.\n"
            "   On macOS, /usr/bin/python3 may be 3.9; install Python 3.10+\n"
            "   (for example from python.org or Homebrew) and run this script with it.",
            file=sys.stderr,
        )
        return 1

    package = HERE
    verify_checksums(package)
    images = package_images(package)

    try:
        keys = load_keys(args.keys)
        blob = build_key_blob(keys)
    except (OSError, ValueError) as error:
        print(f"E: {error}", file=sys.stderr)
        return 1

    found = find_esptool()
    if not found:
        print(
            "E: esptool was not found.\n"
            "   Install esptool 5.0+ with:\n"
            '     python3 -m pip install --upgrade "esptool>=5"\n'
            "   Then run this script again.",
            file=sys.stderr,
        )
        return 1
    esptool, version_text = found
    version = parse_esptool_version(version_text)
    if version is None or version < MIN_ESTOOL:
        print(
            "E: esptool 5.0 or newer is required "
            f"(found {version_text or 'unknown version'}).\n"
            "   This helper uses esptool 5 options (usb-reset, watchdog-reset).\n"
            f'   Upgrade it with:  "{sys.executable}" -m pip install --upgrade "esptool>=5"\n'
            "   If pip cannot find a matching version, use Python 3.10+.",
            file=sys.stderr,
        )
        return 1

    temp_dir = tempfile.mkdtemp(prefix="civ-autoloader-keys-")
    keys_path = os.path.join(temp_dir, "keys.bin")
    with open(keys_path, "wb") as fh:
        fh.write(blob)

    base = esptool + [
        "--chip",
        args.chip,
        "-b",
        str(args.baud),
        "--before",
        "usb-reset",
        "--after",
        "watchdog-reset",
        "--connect-attempts",
        "3",
    ]
    if args.port:
        base += ["-p", args.port]

    write = base + [
        "write-flash",
        "--flash-mode",
        "dio",
        "--flash-freq",
        "80m",
        "--flash-size",
        "4MB",
    ]
    for address, path in images:
        write += [address, path]
    write += [KEYS_OFFSET, keys_path]

    if args.check:
        print("package: " + package)
        print("keys:    OK (" + ", ".join(NEEDED) + ")")
        print("images:")
        for address, path in images:
            print(f"  {address:>8}  {os.path.basename(path)}")
        print(f"  {KEYS_OFFSET:>8}  keys.bin (generated)")
        print("command:")
        print("  " + " ".join(write))
        if not args.no_erase:
            print("  (a full chip erase runs before the write)")
        shutil.rmtree(temp_dir, ignore_errors=True)
        return 0

    try:
        if not args.no_erase:
            print("full chip erase ...", flush=True)
            result = subprocess.run(base + ["erase-flash"])
            if result.returncode != 0:
                print("E: chip erase failed", file=sys.stderr)
                connection_hint()
                return 1

        print("writing firmware and keys ...", flush=True)
        result = subprocess.run(write)
        if result.returncode != 0:
            print("E: flash failed", file=sys.stderr)
            connection_hint()
            return 1
    finally:
        if not args.keep_keys:
            shutil.rmtree(temp_dir, ignore_errors=True)
        else:
            print("keys blob kept at: " + keys_path)

    print()
    print("Flash complete. The board resets into its N-Hole hotspot.")
    print("Next:")
    print("  1. Create the Civ VII wireless lobby.")
    print("  2. Press BOOT once on the board.")
    print("  3. Wait for 'Install finished', restart Civ VII, then Load Game.")
    print("A full erase removes the old save; the BOOT step reinstalls it.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
