#!/usr/bin/env python3
"""Write blobs/keys.bin from a prod.keys file.

The firmware reads the LDN key material from the `keys` flash partition, so a
prebuilt app image contains no console keys. This script is the developer-side
counterpart of the standalone `flash_prebuilt.py` helper: it produces the same
76-byte, CRC-checked blob.

  python3 tools/make_keys_bin.py /path/to/prod.keys
"""
from __future__ import annotations

import argparse
import os
import struct
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
DEFAULT_OUT = os.path.join(ROOT, "blobs", "keys.bin")

MAGIC = b"CIVK"
VERSION = 1
PARTITION_SIZE = 0x1000
NEEDED = [
    "aes_kek_generation_source",
    "aes_key_generation_source",
    "master_key_00",
    "master_key_12",
]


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


def build_blob(keys: dict[str, bytes]) -> bytes:
    missing = [name for name in NEEDED if name not in keys]
    if missing:
        raise ValueError("prod.keys is missing: " + ", ".join(missing))
    for name in NEEDED:
        if len(keys[name]) != 16:
            raise ValueError(f"{name} must be 16 bytes, got {len(keys[name])}")

    # The C side computes esp_rom_crc32_le(0, ..., offsetof(crc)), which is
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
    return blob.ljust(PARTITION_SIZE, b"\xff")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("keys", nargs="?", default=os.path.join(ROOT, "prod.keys"))
    ap.add_argument("--out", default=DEFAULT_OUT)
    args = ap.parse_args()

    try:
        blob = build_blob(load_keys(args.keys))
    except (OSError, ValueError) as error:
        print(f"E: {error}", file=sys.stderr)
        return 1

    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    with open(args.out, "wb") as fh:
        fh.write(blob)
    print(f"wrote {args.out} ({len(blob)} bytes)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
