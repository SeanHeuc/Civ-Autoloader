#!/usr/bin/env python3
"""Build the portable Linux LDN transport tarball.

The tarball carries the driver, the LDN client, the prebuilt chat payload and
the two installer blobs. It does not carry a Python venv or a Node runtime:
the first run creates the venv on the target machine. This keeps one tarball
usable on both x86_64 and aarch64 Linux.

  python3 packages/transport/linux/tools/make_package.py
  # or: make linux-package
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
LINUX = HERE.parent
PROJECT = LINUX.parents[2]
VERSION_JSON = PROJECT / "packages" / "userland" / "version.json"
BLOBS = PROJECT / "packages" / "firmware" / "esp32" / "blobs"
DIST = PROJECT / "dist"


def version() -> str:
    with open(VERSION_JSON, encoding="utf-8") as fh:
        return str(json.load(fh)["version"])


def slug(text: str) -> str:
    clean = re.sub(r"[^A-Za-z0-9._-]+", "-", text).strip("-")
    return clean or "0"


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with open(path, "rb") as fh:
        for block in iter(lambda: fh.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def copy_file(src: Path, dst: Path, mode: int | None = None) -> None:
    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src, dst)
    if mode is not None:
        os.chmod(dst, mode)


def copy_tree(src: Path, dst: Path, ignore: set[str]) -> None:
    shutil.copytree(
        src, dst,
        ignore=shutil.ignore_patterns(*ignore),
    )


def build_chat_payload(out: Path) -> None:
    stamp = time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())
    env = os.environ.copy()
    env["CIV_BUILD_UTC"] = stamp
    subprocess.run(
        ["node", str(PROJECT / "packages" / "transport" / "build-payload.js"),
         "--out", str(out)],
        check=True, env=env,
    )


def ensure_blobs() -> None:
    missing = [name for name in ("blob_tpl.bin", "blob_apply.bin")
               if not (BLOBS / name).is_file()]
    if not missing:
        return
    print("building the installer blobs (first package build) ...", flush=True)
    subprocess.run(
        [sys.executable,
         str(PROJECT / "packages" / "firmware" / "esp32" / "tools" / "make_persist_blobs.py")],
        check=True,
    )
    missing = [name for name in ("blob_tpl.bin", "blob_apply.bin")
               if not (BLOBS / name).is_file()]
    if missing:
        raise SystemExit("E: installer blobs are still missing: " + ", ".join(missing))


def write_scripts(folder: Path) -> None:
    run = folder / "run.sh"
    run.write_text(
        "#!/bin/sh\n"
        "set -eu\n"
        "cd \"$(dirname \"$0\")\"\n"
        "exec node index.js \"$@\"\n",
        encoding="utf-8",
    )
    os.chmod(run, 0o755)

    setup = folder / "setup.sh"
    setup.write_text(
        "#!/bin/sh\n"
        "set -eu\n"
        "cd \"$(dirname \"$0\")\"\n"
        "exec bash bash/setup.sh \"$@\"\n",
        encoding="utf-8",
    )
    os.chmod(setup, 0o755)


def write_readme(folder: Path, release: str) -> None:
    text = f"""civ-autoloader Linux LDN transport — {release}

Delivers the persistent autoloader save to a Switch 2 over local wireless.

Requirements
  - Linux (not WSL) with NetworkManager and one nl80211 Wi-Fi radio
  - Node.js 20+
  - Python 3.12+ with venv
  - libcap2-bin (getcap/setcap)

First run
  1. Put prod.keys next to this README.
  2. Run ./setup.sh once. It creates ldn/.venv, installs the Python
     dependencies and grants cap_net_admin/cap_net_raw to the dedicated
     interpreter (it asks for sudo).
  3. Keep the Civ VII wireless lobby open on the Switch 2:
     MULTIPLAYER -> WIRELESS -> CREATE GAME -> HOST LOBBY.
  4. Run ./run.sh --verbose.

The package includes the chat payload and both installer blobs, so no
repository checkout, npm install or ESP-IDF build is needed. setup.sh only
creates the Python venv on this machine.

Options
  --keys <file>      prod.keys (default ./prod.keys)
  --phy <radio>      Wi-Fi radio (auto-detected when there is one)
  --host <mac>       LDN host MAC (auto-selected when there is one network)
  --ifname <name>    Temporary LDN interface (default civ7-autoloader-ldn)
  --verbose          Packet and diagnostic logs

After the save is installed, close Civ VII completely, reopen it and choose
Load Game to run CivSwitchFS and kaiHEN.
"""
    (folder / "README.md").write_text(text, encoding="utf-8")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--out", default=str(DIST), help="output directory")
    args = ap.parse_args()

    release = version()
    release_slug = slug(release)
    package_name = "civ-autoloader-linux-" + release_slug
    out_dir = Path(args.out)
    out_dir.mkdir(parents=True, exist_ok=True)

    ensure_blobs()

    staging = Path(tempfile.mkdtemp(prefix="civ-autoloader-linux-"))
    folder = staging / package_name
    try:
        folder.mkdir()
        copy_file(LINUX / "index.js", folder / "index.js")
        copy_file(PROJECT / "LICENSE", folder / "LICENSE")
        copy_file(LINUX / "LICENSE-CivSwitchLDN-GPL-3.0.txt",
                  folder / "LICENSE-CivSwitchLDN-GPL-3.0.txt")
        copy_file(PROJECT / "THIRD_PARTY_NOTICES.md",
                  folder / "THIRD_PARTY_NOTICES.md")

        build_chat_payload(folder / "chat-lines.json")
        copy_file(BLOBS / "blob_tpl.bin", folder / "blobs" / "blob_tpl.bin")
        copy_file(BLOBS / "blob_apply.bin", folder / "blobs" / "blob_apply.bin")

        copy_tree(LINUX / "bash", folder / "bash",
                  {".venv", "__pycache__", "*.pyc"})
        copy_tree(LINUX / "ldn", folder / "ldn",
                  {".venv", "__pycache__", "*.pyc"})
        for script in (folder / "bash").glob("*.sh"):
            os.chmod(script, 0o755)

        write_scripts(folder)
        write_readme(folder, release)

        archive = out_dir / (package_name + ".tar.gz")
        with tarfile.open(archive, "w:gz") as tar:
            tar.add(folder, arcname=package_name)
    finally:
        shutil.rmtree(staging, ignore_errors=True)

    size = archive.stat().st_size
    print(f"wrote {archive} ({size / (1024 * 1024):.1f} MiB)")
    print(f"sha256: {sha256(archive)}")
    print("contents: driver, LDN client, chat payload, installer blobs, setup/run scripts")
    return 0


if __name__ == "__main__":
    sys.exit(main())
