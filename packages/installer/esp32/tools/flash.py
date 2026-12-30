#!/usr/bin/env python3
"""Flash the firmware, refusing to run while the serial port is busy.

Two processes cannot share a serial port on macOS. When a log reader held the
port, esptool failed with "No more data to read from the serial port" and
"Device not configured", and each failure took minutes to surface because
esptool retries internally. Worse, a reader that reconnects on reset competes
with the flasher for the re-enumerated device node and can cut the write short.

So this checks first and says exactly what to stop. Run it instead of a bare
esptool command:

    python3 tools/flash.py                 # app + persist bootstrap (default chip: esp32s3)
    python3 tools/flash.py --chip esp32c3  # flash from build-esp32c3/ for a C3 board
    python3 tools/flash.py --chip esp32s2  # flash from build-esp32s2/ for an S2 board
    python3 tools/flash.py --all           # full erase + bootloader/table/app/blobs/keys
    python3 tools/flash.py --all --no-erase # full set, no chip erase
    python3 tools/flash.py --check         # only check the port, do not flash
"""
from __future__ import annotations

import argparse
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)
import esp_chips

ROOT = os.path.dirname(HERE)
# Everything machine-specific comes from the environment. The defaults work
# for a normal macOS USB-Serial/JTAG port and an ESP-IDF on PATH.
PORT = os.environ.get("ESPPORT", "/dev/cu.usbmodem2101")
IDF_TOOLS = os.environ.get("IDF_TOOLS_PATH", "")
IDF_EXPORT = os.environ.get("IDF_EXPORT", "")
if not IDF_EXPORT and os.environ.get("IDF_PATH"):
    candidate = os.path.join(os.environ["IDF_PATH"], "export.sh")
    if os.path.exists(candidate):
        IDF_EXPORT = candidate

APP_OFF = "0x10000"
TPL_OFF = "0x110000"
APPLY_OFF = "0x290000"
KEYS_OFF = "0x390000"


def targets_for(chip: str, bdir: str, boot_offset: int) -> tuple[list, list]:
    # address, file. The save template only changes when the vendored template
    # does, so it is behind --all: rewriting 1.5 MB for an unchanged file is
    # minutes of flash wear and a chance to fail for nothing.
    def files(pattern: str) -> str:
        return pattern.replace("build/", bdir + "/", 1)

    base = [
        (APP_OFF, files("build/esp32-ldn-civ7.bin")),
        (APPLY_OFF, "blobs/blob_apply.bin"),
    ]
    full = [
        (hex(boot_offset), files("build/bootloader/bootloader.bin")),
        ("0x8000", files("build/partition_table/partition-table.bin")),
        (TPL_OFF, "blobs/blob_tpl.bin"),
        (KEYS_OFF, "blobs/keys.bin"),
    ]
    return base, full


def port_holders() -> list[str]:
    """PIDs holding the port, via lsof. Empty when it is free."""
    try:
        result = subprocess.run(["lsof", PORT], capture_output=True, text=True)
    except OSError:
        return []
    holders = []
    for line in result.stdout.splitlines()[1:]:
        fields = line.split()
        if len(fields) >= 2:
            holders.append(f"{fields[0]} (pid {fields[1]})")
    return holders


def check_port() -> bool:
    if not os.path.exists(PORT):
        print(f"E: {PORT} does not exist. Is the board connected?", file=sys.stderr)
        return False
    holders = port_holders()
    if holders:
        print(f"E: {PORT} is in use by:", file=sys.stderr)
        for holder in holders:
            print(f"     {holder}", file=sys.stderr)
        print("\nStop it first -- a log reader and the flasher cannot share the "
              "port,\nand the reader's reconnect on reset competes with the "
              "write.\n\n    Ctrl-C in the terminal running "
              "tools/read-serial.py\n\n"
              "Then run this again.", file=sys.stderr)
        return False
    return True


def esptool_command() -> list[str]:
    """The interpreter and module invocation that can actually reach esptool.

    The IDF toolchain lives in its own virtualenv; the system python3 does not
    have esptool installed. Running the export script prints the environment,
    which is the only reliable way to find that interpreter without hard-coding
    a path that breaks on the next IDF update.
    """
    if os.path.exists(IDF_EXPORT):
        script = (
            f"source {IDF_EXPORT} >/dev/null 2>&1 && "
            "command -v python3 && python3 -c 'import esptool' 2>/dev/null && echo ESPTOOL_OK"
        )
        result = subprocess.run(["bash", "-lc", script], capture_output=True,
                                text=True, env=dict(os.environ, IDF_TOOLS_PATH=IDF_TOOLS))
        lines = [line.strip() for line in result.stdout.splitlines() if line.strip()]
        if "ESPTOOL_OK" in lines:
            for line in lines:
                if line != "ESPTOOL_OK" and os.path.isabs(line):
                    return [line, "-m", "esptool"]
    # Fall back to whatever is on PATH.
    return ["python3", "-m", "esptool"]


def flash(address: str, path: str, chip: str, flash_cfg: dict,
          attempts: int = 4) -> bool:
    full = os.path.join(ROOT, path)
    if not os.path.exists(full):
        print(f"E: {full} is missing (run the build first)", file=sys.stderr)
        return False
    command = esptool_command() + [
        "--chip", chip, "-p", PORT,
        "-b", "115200", "--before", "default-reset",
        "--after", "watchdog-reset" if esp_chips.has_usb_serial_jtag(chip)
        else "hard-reset",
        "--connect-attempts", "3", "write-flash",
        "--flash-mode", flash_cfg["mode"],
        "--flash-freq", flash_cfg["freq"],
        "--flash-size", flash_cfg["size"],
        address, full,
    ]
    for attempt in range(1, attempts + 1):
        # Re-check every attempt: something may have grabbed the port after a
        # reset re-enumerated it.
        if not check_port():
            return False
        result = subprocess.run(command, capture_output=True, text=True)
        if "Hash of data verified" in result.stdout:
            print(f"  ok  {path} -> {address}")
            return True
        detail = ""
        for line in (result.stdout + result.stderr).splitlines():
            if "ERROR" in line or "error" in line:
                detail = line.strip()
                break
        if not detail:
            detail = (result.stderr or result.stdout).strip().splitlines()[-1:] or [""]
            detail = detail[0] if isinstance(detail, list) else detail
        print(f"  retry {attempt}/{attempts}: {path} ({str(detail)[:110]})")
        time.sleep(5)
    print(f"  FAILED {path}", file=sys.stderr)
    return False


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--all", action="store_true",
                    help="also write bootloader, partition table, save template and keys")
    ap.add_argument("--no-erase", action="store_true",
                    help="skip the full chip erase that --all normally does")
    ap.add_argument("--check", action="store_true",
                    help="only check whether the port is free")
    ap.add_argument("--chip", default=esp_chips.DEFAULT_CHIP,
                    choices=esp_chips.SUPPORTED_CHIPS,
                    help="chip type (default: esp32s3)")
    args = ap.parse_args()

    if not check_port():
        return 1
    if args.check:
        print(f"{PORT} is free")
        return 0

    # The build needs the toolchain on PATH; importing it here keeps this script
    # self-contained.
    env = dict(os.environ, IDF_TOOLS_PATH=IDF_TOOLS)
    if os.path.exists(IDF_EXPORT):
        source = subprocess.run(
            ["bash", "-lc", f"source {IDF_EXPORT} >/dev/null 2>&1 && "
                            f"python3 -c 'import esptool; print(esptool.__file__)'"],
            capture_output=True, text=True, env=env)
        if source.returncode != 0 and "esptool" not in source.stdout:
            print("W: esptool not found through the IDF export; trying PATH",
                  file=sys.stderr)

    bdir = esp_chips.build_dir_for(args.chip)
    flash_cfg = esp_chips.flash_config_for_build(
        os.path.join(ROOT, bdir), args.chip)
    targets_base, targets_all = targets_for(
        args.chip, bdir, flash_cfg["bootloader_offset"])
    targets = list(targets_base)
    if args.all:
        targets = targets_all + targets

    # Validate every image before erasing anything. An interrupted or partial
    # set is the exact stale-flash case the UDP installer handles badly.
    missing = [path for _, path in targets
               if not os.path.exists(os.path.join(ROOT, path))]
    if missing:
        print("E: missing images (run the build first):", file=sys.stderr)
        for path in missing:
            print("     " + path, file=sys.stderr)
        return 1

    if args.all and not args.no_erase:
        print("full chip erase (use --no-erase to skip)")
        command = esptool_command() + [
            "--chip", args.chip, "-p", PORT,
            "-b", "115200", "--before", "default-reset",
            "--after", "hard-reset", "erase-flash",
        ]
        result = subprocess.run(command, capture_output=True, text=True)
        if result.returncode != 0:
            print("E: full chip erase failed", file=sys.stderr)
            print((result.stdout + result.stderr)[-800:], file=sys.stderr)
            return 1

    print(f"flashing {len(targets)} partition(s) to {PORT}")
    for address, path in targets:
        if not flash(address, path, args.chip, flash_cfg):
            return 1
    print("done")
    return 0


if __name__ == "__main__":
    sys.exit(main())
