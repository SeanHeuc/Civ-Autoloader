#!/usr/bin/env python3
"""Flash the latest prebuilt civ-autoloader ESP32 release with your prod.keys.

By default this checks the GitHub release marked `latest`, downloads its
`civ-autoloader-esp32-*.zip`, verifies the package checksums, writes your keys
into a small CRC-checked blob, and flashes the board with a full chip erase.

  python3 flash_prebuilt.py --keys /path/to/prod.keys \
      --port /dev/cu.usbmodemXXXX

Offline / pinned use:

  python3 flash_prebuilt.py --keys prod.keys --local .
  python3 flash_prebuilt.py --keys prod.keys --package civ-autoloader-esp32-1.0-beta.zip
  python3 flash_prebuilt.py --keys prod.keys --tag v1.0-beta

Requirements: Python 3.10+ and esptool (`python3 -m pip install esptool`).
"""
from __future__ import annotations

import argparse
import atexit
import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import urllib.error
import urllib.request
import zipfile
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_REPO = "SeanHeuc/civ-autoloader"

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
    ("0x10000", "esp32-ldn-civ7.bin"),
    ("0x110000", "blob_tpl.bin"),
    ("0x290000", "blob_apply.bin"),
]
KEYS_OFFSET = "0x510000"


# ---------------------------------------------------------------------------
# keys
# ---------------------------------------------------------------------------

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


# ---------------------------------------------------------------------------
# release download
# ---------------------------------------------------------------------------

def cache_root() -> str:
    override = os.environ.get("CIV_AUTOLOADER_CACHE")
    if override:
        return override
    if os.name == "nt":
        base = os.environ.get("LOCALAPPDATA") or tempfile.gettempdir()
        return os.path.join(base, "civ-autoloader", "cache")
    return os.path.join(os.path.expanduser("~"), ".cache", "civ-autoloader")


def api_request(url: str) -> dict | list:
    headers = {
        "Accept": "application/vnd.github+json",
        "User-Agent": "civ-autoloader-flash",
    }
    token = os.environ.get("GITHUB_TOKEN")
    if token:
        headers["Authorization"] = "Bearer " + token
    request = urllib.request.Request(url, headers=headers)
    with urllib.request.urlopen(request, timeout=30) as response:
        return json.load(response)


def find_release(repo: str, tag: str | None) -> dict:
    base = f"https://api.github.com/repos/{repo}/releases"
    try:
        if tag and tag != "latest":
            return api_request(f"{base}/tags/{tag}")
        releases = api_request(f"{base}?per_page=20")
        if not isinstance(releases, list) or not releases:
            raise SystemExit(f"E: {repo} has no published release yet")
        published = [release for release in releases if not release.get("draft")]
        if not published:
            raise SystemExit(f"E: {repo} has no published release yet")
        # Prefer the newest release that actually carries the ESP32 zip. This
        # also works when the newest release is a docs-only tag.
        for release in published:
            if any(
                asset.get("name", "").startswith("civ-autoloader-esp32-")
                and asset.get("name", "").endswith(".zip")
                for asset in release.get("assets", [])
            ):
                return release
        return published[0]
    except urllib.error.HTTPError as error:
        if error.code == 404:
            if tag and tag != "latest":
                raise SystemExit(f"E: release {tag} not found in {repo}") from None
            raise SystemExit(f"E: {repo} has no published release yet") from None
        if error.code == 403:
            raise SystemExit(
                "E: GitHub API rate limit hit. Try again later, set GITHUB_TOKEN, "
                "or use --local/--package."
            ) from None
        raise SystemExit(f"E: GitHub API error {error.code}: {error.reason}") from None
    except urllib.error.URLError as error:
        raise SystemExit(f"E: cannot reach GitHub: {error.reason}") from None


def pick_asset(release: dict) -> dict:
    assets = [
        asset for asset in release.get("assets", [])
        if asset.get("name", "").startswith("civ-autoloader-esp32-")
        and asset.get("name", "").endswith(".zip")
    ]
    if not assets:
        tag = release.get("tag_name", "?")
        raise SystemExit(
            f"E: release {tag} has no civ-autoloader-esp32-*.zip asset.\n"
            "   Publish the package first (python3 tools/make_package.py), "
            "or use --local/--package."
        )
    # Prefer the asset whose name contains the tag (1.0-beta -> 1.0-beta).
    tag = release.get("tag_name", "").lstrip("v")
    for asset in assets:
        if tag and tag in asset["name"]:
            return asset
    return assets[0]


def download(url: str, path: str, expected_size: int | None) -> None:
    os.makedirs(os.path.dirname(path), exist_ok=True)
    partial = path + ".part"
    print(f"downloading {os.path.basename(path)} ...", flush=True)
    with urllib.request.urlopen(url, timeout=60) as response, open(partial, "wb") as fh:
        total = 0
        while True:
            block = response.read(256 * 1024)
            if not block:
                break
            fh.write(block)
            total += len(block)
            if expected_size:
                print(f"\r  {total * 100 // expected_size:3d}%", end="", flush=True)
        print()
    if expected_size and total != expected_size:
        os.unlink(partial)
        raise SystemExit(f"E: download is {total} bytes, expected {expected_size}")
    os.replace(partial, path)


def sha256(path: str) -> str:
    digest = hashlib.sha256()
    with open(path, "rb") as fh:
        for block in iter(lambda: fh.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def verify_checksums(package: str) -> None:
    sums = os.path.join(package, "SHA256SUMS")
    if not os.path.exists(sums):
        raise SystemExit(f"E: {sums} is missing; refusing to flash an unverified package")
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


def find_package_root(destination: str) -> str:
    for name in os.listdir(destination):
        path = os.path.join(destination, name)
        if os.path.isdir(path) and os.path.exists(
            os.path.join(path, "flash_prebuilt.py")
        ):
            return path
    return destination


def safe_extract(archive: str, destination: str) -> str:
    with zipfile.ZipFile(archive) as zf:
        for member in zf.infolist():
            target = os.path.realpath(os.path.join(destination, member.filename))
            root = os.path.realpath(destination)
            if not (target == root or target.startswith(root + os.sep)):
                raise SystemExit(f"E: unsafe path in package: {member.filename}")
            zf.extract(member, destination)
    return find_package_root(destination)


def package_from_release(repo: str, tag: str | None, keep: bool) -> str:
    release = find_release(repo, tag)
    asset = pick_asset(release)
    tag_name = release.get("tag_name", "latest")
    print(f"latest release: {tag_name}")
    print(f"asset: {asset['name']} ({asset.get('size', 0) / (1024 * 1024):.1f} MiB)")

    root = os.path.join(cache_root(), tag_name)
    archive = os.path.join(root, asset["name"])
    expected = asset.get("size")
    if os.path.exists(archive) and (not expected or os.path.getsize(archive) == expected):
        print("using cached package")
    else:
        download(asset["browser_download_url"], archive, expected)

    digest = asset.get("digest")
    if digest and digest.startswith("sha256:"):
        actual = "sha256:" + sha256(archive)
        if actual.lower() != digest.lower():
            print("cached package digest mismatch; re-downloading")
            os.unlink(archive)
            download(asset["browser_download_url"], archive, expected)
            actual = "sha256:" + sha256(archive)
            if actual.lower() != digest.lower():
                raise SystemExit("E: GitHub asset digest mismatch")
        print("asset digest: OK")

    extracted = os.path.join(root, "extracted")
    marker = os.path.join(extracted, ".complete")
    if os.path.exists(marker):
        package = find_package_root(extracted)
    else:
        shutil.rmtree(extracted, ignore_errors=True)
        os.makedirs(extracted, exist_ok=True)
        package = safe_extract(archive, extracted)
        open(marker, "w", encoding="utf-8").close()
    verify_checksums(package)

    if keep:
        print("package kept at: " + package)
    return package


def package_from_path(path: str) -> str:
    path = os.path.abspath(path)
    if os.path.isdir(path):
        verify_checksums(path)
        return path
    if not os.path.exists(path):
        raise SystemExit(f"E: package not found: {path}")
    destination = tempfile.mkdtemp(prefix="civ-autoloader-package-")
    atexit.register(shutil.rmtree, destination, True)
    package = safe_extract(path, destination)
    verify_checksums(package)
    return package


# ---------------------------------------------------------------------------
# esptool
# ---------------------------------------------------------------------------

def find_esptool() -> list[str] | None:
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
            return command
    return None


def connection_hint() -> None:
    print(
        "   If esptool cannot connect, hold BOOT, tap RESET, release BOOT, "
        "then retry.",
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
        description="Flash the latest prebuilt civ-autoloader ESP32 release."
    )
    ap.add_argument("--keys", required=True, help="path to your prod.keys")
    ap.add_argument(
        "--port",
        default=os.environ.get("ESPPORT", ""),
        help="serial port (default: let esptool auto-detect)",
    )
    ap.add_argument("--baud", type=int, default=460800, help="flash baud rate")
    ap.add_argument(
        "--repo",
        default=DEFAULT_REPO,
        help=f"GitHub repository (default: {DEFAULT_REPO})",
    )
    ap.add_argument(
        "--tag",
        default="latest",
        help="release tag to fetch (default: latest)",
    )
    ap.add_argument(
        "--package",
        default="",
        help="use a local package directory or zip instead of downloading",
    )
    ap.add_argument(
        "--local",
        nargs="?",
        const=HERE,
        default=None,
        help="use images next to this script, or a given directory, instead of downloading",
    )
    ap.add_argument(
        "--no-erase",
        action="store_true",
        help="skip the full chip erase (advanced: only for an already-erased board)",
    )
    ap.add_argument(
        "--keep-package",
        action="store_true",
        help="keep the downloaded/extracted package and print its path",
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
    args = ap.parse_args()

    if args.package:
        package = package_from_path(args.package)
    elif args.local is not None:
        package = package_from_path(args.local)
    else:
        package = package_from_release(args.repo, args.tag, args.keep_package)

    images = package_images(package)

    try:
        keys = load_keys(args.keys)
        blob = build_key_blob(keys)
    except (OSError, ValueError) as error:
        print(f"E: {error}", file=sys.stderr)
        return 1

    esptool = find_esptool()
    if not esptool:
        print(
            "E: esptool was not found.\n"
            "   Install it with:  python3 -m pip install esptool\n"
            "   Then run this script again.",
            file=sys.stderr,
        )
        return 1

    temp_dir = tempfile.mkdtemp(prefix="civ-autoloader-keys-")
    keys_path = os.path.join(temp_dir, "keys.bin")
    with open(keys_path, "wb") as fh:
        fh.write(blob)

    base = esptool + [
        "--chip",
        "esp32s3",
        "-b",
        str(args.baud),
        "--before",
        "default-reset",
        "--after",
        "hard-reset",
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
        "16MB",
    ]
    for address, path in images:
        write += [address, path]
    write += [KEYS_OFFSET, keys_path]

    if args.check:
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
