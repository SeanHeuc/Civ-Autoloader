#!/usr/bin/env python3
"""Flash the prebuilt civ-autoloader ESP32 package in this folder.

The package contains the firmware images and this script, but no console keys.
Run it from the unzipped package:

  python3 flash_prebuilt.py --keys /path/to/prod.keys

The serial port is auto-detected. Add --port PORT if auto-detection fails or
several ports are present (use --list-ports to list them).

It writes the four LDN keys into a small CRC-checked blob, does a full chip
erase, and flashes the firmware plus that key blob.

Requirements: Python 3.9+ and esptool 4.8+ (esptool 5.x needs Python 3.10+)
  python3 -m pip install --upgrade "esptool>=4.8"
"""
from __future__ import annotations

import argparse
import glob
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)
try:
    import esp_chips
except ImportError:
    print(
        "E: esp_chips.py is missing next to flash_prebuilt.py.\n"
        "   Unzip/extract the whole Civ-Autoloader package and run the script "
        "from that folder.",
        file=sys.stderr,
    )
    sys.exit(1)

MIN_PYTHON = (3, 9)
MIN_ESTOOL = (4, 8)

MAGIC = b"CIVK"
VERSION = 1
PARTITION_SIZE = 0x100
NEEDED = [
    "aes_kek_generation_source",
    "aes_key_generation_source",
    "master_key_00",
    "master_key_12",
]

# Legacy package layout (packages made before flash_config.json existed).
# address, file. These offsets are the layout in partitions.csv and must match
# the app's `storage` / `keys` partitions.
LEGACY_IMAGES = [
    ("0x0", "bootloader.bin"),
    ("0x8000", "partition-table.bin"),
    ("0x10000", "Civ-Autoloader-esp32.bin"),
    ("0x110000", "blob_tpl.bin"),
    ("0x290000", "blob_apply.bin"),
]
KEYS_OFFSET = "0x390000"


def load_keys(path: str) -> dict:
    keys: dict = {}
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


def build_key_blob(keys: dict) -> bytes:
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


def resolve_package(package: str, explicit_chip: str | None) -> dict:
    """Read flash_config.json, or fall back to the legacy folder-name layout."""
    manifest_path = os.path.join(package, "flash_config.json")
    manifest = None
    if os.path.exists(manifest_path):
        try:
            with open(manifest_path, encoding="utf-8") as fh:
                manifest = json.load(fh)
        except (OSError, ValueError) as error:
            raise SystemExit(f"E: cannot read flash_config.json: {error}")

    if manifest:
        chip = manifest.get("chip")
        try:
            esp_chips.chip_info(chip)
        except ValueError:
            raise SystemExit(
                f"E: flash_config.json names unsupported chip {chip!r}; "
                f"expected one of: {', '.join(esp_chips.SUPPORTED_CHIPS)}"
            )
        flash = dict(esp_chips.default_flash_settings(chip))
        flash.update(manifest.get("flash") or {})
        images = []
        for item in manifest.get("images") or []:
            images.append((str(item["address"]),
                           os.path.join(package, str(item["file"]))))
        if not images:
            raise SystemExit("E: flash_config.json has no images")
        keys_offset = str((manifest.get("keys") or {}).get("address", KEYS_OFFSET))
        source = "flash_config.json"
    else:
        chip = esp_chips.detect_chip_from_package(
            os.path.basename(package.rstrip(os.sep)))
        flash = esp_chips.default_flash_settings(chip)
        boot_offset = hex(esp_chips.bootloader_offset(chip))
        images = [
            (boot_offset if address == LEGACY_IMAGES[0][0] else address,
             os.path.join(package, name))
            for address, name in LEGACY_IMAGES
        ]
        keys_offset = KEYS_OFFSET
        source = "package folder name"

    if explicit_chip is not None and explicit_chip != chip:
        raise SystemExit(
            f"E: this package is built for {esp_chips.label(chip)} ({chip}), "
            f"but --chip {explicit_chip} was given.\n"
            f"   Use the {explicit_chip} package or omit --chip to use {chip}."
        )
    return {
        "chip": chip,
        "flash": flash,
        "images": images,
        "keys_offset": keys_offset,
        "source": source,
    }


def find_esptool():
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
            help_text = ""
            try:
                # Wide COLUMNS stops rich's table from wrapping option names
                # like "watchdog-reset" across two cells.
                helpr = subprocess.run(
                    command + ["--help"], capture_output=True, text=True,
                    timeout=20, env=dict(os.environ, COLUMNS="240")
                )
                help_text = (helpr.stdout or "") + (helpr.stderr or "")
            except (OSError, subprocess.TimeoutExpired):
                pass
            return command, (lines[0] if lines else ""), help_text
    return None


def parse_esptool_version(text: str):
    match = re.search(r"(\d+)\.(\d+)", text)
    if not match:
        return None
    return int(match.group(1)), int(match.group(2))


def esptool_profile(version, help_text: str) -> dict:
    """esptool 4.x and 5.x use different command and option spellings."""
    v5 = version[0] >= 5
    sep = "-" if v5 else "_"
    # esptool 5's rich help wraps option names like "wa\ntchdog-reset";
    # join wrapped cells before looking for the reset strategy.
    compact = re.sub(r"[\s\u2500-\u257f|]+", "", help_text).lower()
    watchdog = ("watchdog-reset" in compact) or ("watchdog_reset" in compact)
    return {
        "write": "write-flash" if v5 else "write_flash",
        "erase": "erase-flash" if v5 else "erase_flash",
        "opt_mode": f"--flash{sep}mode",
        "opt_freq": f"--flash{sep}freq",
        "opt_size": f"--flash{sep}size",
        "before": f"default{sep}reset",
        "hard_after": f"hard{sep}reset",
        "watchdog_after": (f"watchdog{sep}reset") if watchdog else None,
    }


def list_ports() -> None:
    try:
        from serial.tools import list_ports as serial_list_ports
        ports = list(serial_list_ports.comports())
        if ports:
            for port in ports:
                desc = port.description or ""
                hwid = port.hwid or ""
                suffix = f"  [{hwid}]" if hwid else ""
                print(f"  {port.device}  {desc}{suffix}".rstrip())
        else:
            print("  (no serial ports found)")
        return
    except Exception:
        pass
    if os.name == "posix":
        found = []
        for pattern in ("/dev/cu.*", "/dev/ttyACM*", "/dev/ttyUSB*"):
            for device in sorted(glob.glob(pattern)):
                base = os.path.basename(device)
                if "Bluetooth" in base or "debug-console" in base:
                    continue
                if device not in found:
                    found.append(device)
        for device in found:
            print("  " + device)
        if not found:
            print("  (no serial ports found)")
    else:
        print("  pyserial is not available in this Python; check Device Manager "
              "-> Ports (COM & LPT).")


def connection_hint(chip: str) -> None:
    if esp_chips.has_usb_serial_jtag(chip):
        ports = ("macOS: ls /dev/cu.usbmodem*; Linux: ls /dev/ttyACM*; "
                 "Windows: COM5")
    else:
        ports = ("macOS: ls /dev/cu.usbserial* /dev/cu.SLAB_USBtoUART "
                 "/dev/cu.wchusbserial*; Linux: /dev/ttyUSB* or /dev/ttyACM*; "
                 "Windows: COM5")
    print(
        "   If esptool cannot connect, hold BOOT, tap RESET, release BOOT, "
        "then retry.\n"
        "   If several serial ports exist, pass --port PORT (or --list-ports). "
        f"Examples: {ports}.\n"
        "   If writing fails at 460800 baud, retry with --baud 115200.",
        file=sys.stderr,
    )


def package_images(images: list) -> list:
    result = []
    missing: list[str] = []
    for address, path in images:
        if not os.path.exists(path):
            missing.append(path)
        else:
            result.append((address, path))
    if missing:
        print("E: package is incomplete:", file=sys.stderr)
        for path in missing:
            print("     " + path, file=sys.stderr)
        raise SystemExit(1)
    return result


def write_merged(path: str, images: list, keys_path: str, keys_offset: str) -> int:
    entries = [(int(address, 0), image_path) for address, image_path in images]
    entries.append((int(keys_offset, 0), keys_path))
    end = max(offset + os.path.getsize(image_path)
              for offset, image_path in entries)
    data = bytearray(b"\xff" * end)
    for offset, image_path in entries:
        with open(image_path, "rb") as fh:
            blob = fh.read()
        data[offset:offset + len(blob)] = blob
    with open(path, "wb") as fh:
        fh.write(data)
    return len(data)


def main() -> int:
    ap = argparse.ArgumentParser(
        description="Flash the prebuilt civ-autoloader ESP32 package."
    )
    ap.add_argument("--keys", default=None, help="path to your prod.keys")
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
    ap.add_argument(
        "--merged",
        metavar="PATH",
        default=None,
        help="write a single merged flash image (including keys) to PATH for "
             "GUI/web flashers; does not flash the board",
    )
    ap.add_argument(
        "--list-ports", action="store_true",
        help="list serial ports and exit",
    )
    ap.add_argument("--chip", default=None,
                    choices=esp_chips.SUPPORTED_CHIPS,
                    help="target chip (default: read from the package)")
    args = ap.parse_args()

    if args.list_ports:
        list_ports()
        return 0

    if not args.keys:
        ap.error("--keys is required")

    if sys.version_info < MIN_PYTHON:
        print(
            "E: Python 3.9 or newer is required "
            f"(found {sys.version.split()[0]}).\n"
            "   esptool 4.8/5.x requires Python 3.9+ (esptool 5.x needs 3.10+).\n"
            "   On macOS, /usr/bin/python3 is 3.9 and can run this helper with "
            "esptool 4.8; install Python 3.10+ (python.org or Homebrew) to use "
            "esptool 5.",
            file=sys.stderr,
        )
        return 1

    package = HERE
    verify_checksums(package)
    resolved = resolve_package(package, args.chip)
    chip = resolved["chip"]
    flash = resolved["flash"]
    images = package_images(resolved["images"])
    keys_offset = resolved["keys_offset"]

    try:
        keys = load_keys(args.keys)
        blob = build_key_blob(keys)
    except (OSError, ValueError) as error:
        print(f"E: {error}", file=sys.stderr)
        return 1

    temp_dir = tempfile.mkdtemp(prefix="civ-autoloader-keys-")
    keys_path = os.path.join(temp_dir, "keys.bin")
    with open(keys_path, "wb") as fh:
        fh.write(blob)

    try:
        if args.merged:
            merged_path = os.path.abspath(args.merged)
            try:
                total = write_merged(merged_path, images, keys_path, keys_offset)
            except OSError as error:
                print(f"E: cannot write merged image: {error}", file=sys.stderr)
                return 1
            print(f"package: {package}")
            print(f"chip:    {esp_chips.label(chip)} ({chip})")
            print(f"flash:   mode {flash['mode']}, freq {flash['freq']}, "
                  f"size {flash['size']}")
            print(f"wrote merged image: {merged_path} ({total} bytes)")
            print("  Flash it at address 0x0 with the settings above (Espressif "
                  "Flash Download Tool, web flasher, esptool).")
            print(f"  Bootloader is at {hex(esp_chips.bootloader_offset(chip))}; "
                  f"keys are at {keys_offset}.")
            print("  This merged image contains your LDN keys; do not share it.")
            return 0

        found = find_esptool()
        if not found:
            print(
                "E: esptool was not found.\n"
                "   Install esptool 4.8 or newer with:\n"
                '     python3 -m pip install --upgrade "esptool>=4.8"\n'
                "   Then run this script again.",
                file=sys.stderr,
            )
            return 1
        esptool, version_text, help_text = found
        version = parse_esptool_version(version_text)
        if version is None or version < MIN_ESTOOL:
            print(
                "E: esptool 4.8 or newer is required "
                f"(found {version_text or 'unknown version'}).\n"
                f'   Upgrade it with:  "{sys.executable}" -m pip install --upgrade "esptool>=4.8"\n'
                "   esptool 5.x needs Python 3.10+; on Python 3.9 pip selects "
                "esptool 4.8.x.",
                file=sys.stderr,
            )
            return 1
        profile = esptool_profile(version, help_text)
        after = profile["hard_after"]
        if esp_chips.has_usb_serial_jtag(chip) and profile["watchdog_after"]:
            after = profile["watchdog_after"]

        base = esptool + [
            "--chip", chip,
            "-b", str(args.baud),
            "--before", profile["before"],
            "--after", after,
            "--connect-attempts", "3",
        ]
        if args.port:
            base += ["-p", args.port]

        write = base + [
            profile["write"],
            profile["opt_mode"], flash["mode"],
            profile["opt_freq"], flash["freq"],
            profile["opt_size"], flash["size"],
        ]
        for address, path in images:
            write += [address, path]
        write += [keys_offset, keys_path]

        if args.check:
            print("package: " + package)
            print(f"chip:    {esp_chips.label(chip)} ({chip}, from "
                  f"{resolved['source']})")
            print(f"flash:   mode {flash['mode']}, freq {flash['freq']}, "
                  f"size {flash['size']}")
            print(f"console: {esp_chips.console_kind(chip)}")
            print("keys:    OK (" + ", ".join(NEEDED) + ")")
            print("images:")
            for address, path in images:
                print(f"  {address:>8}  {os.path.basename(path)}")
            print(f"  {keys_offset:>8}  keys.bin (generated)")
            print("command:")
            print("  " + " ".join(write))
            if not args.no_erase:
                print("  (a full chip erase runs before the write)")
            print("tip: --merged out.bin creates a single image for GUI/web flashers")
            return 0

        if not args.no_erase:
            print("full chip erase ...", flush=True)
            result = subprocess.run(base + [profile["erase"]])
            if result.returncode != 0:
                print("E: chip erase failed", file=sys.stderr)
                connection_hint(chip)
                return 1

        print("writing firmware and keys ...", flush=True)
        result = subprocess.run(write)
        if result.returncode != 0:
            print("E: flash failed", file=sys.stderr)
            connection_hint(chip)
            return 1

        print()
        print("Flash complete. The board resets into its N-Hole hotspot.")
        print("Next:")
        print("  1. Create the Civ VII wireless lobby.")
        print("  2. Press BOOT once on the board.")
        print("  3. Wait for 'Install finished', restart Civ VII, then Load Game.")
        print("A full erase removes the old save; the BOOT step reinstalls it.")
        return 0
    finally:
        if not args.keep_keys:
            shutil.rmtree(temp_dir, ignore_errors=True)
        else:
            print("keys blob kept at: " + keys_path)


if __name__ == "__main__":
    sys.exit(main())
