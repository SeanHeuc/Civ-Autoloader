#!/usr/bin/env python3
"""One-click build (and optional flash) for the civ-autoloader ESP32 firmware.

  python3 tools/build_and_flash.py --keys prod.keys --port /dev/cu.usbmodemXXXX --flash

Steps:
  1. main/chat_payload.h from packages/userland (make_payload.py, which
     delegates to packages/installer/build-payload.js)
  2. blobs/*.bin        from persist/ (make_persist_blobs.py)
  3. blobs/keys.bin     from prod.keys (make_keys_bin.py); this is a separate
     flash partition, so the app image itself stays keyless
  4. idf.py build
  5. esptool write-flash (bootloader, partition table, app, template, apply JS,
     keys)

Requires the ESP-IDF environment to be sourced (idf.py on PATH) and node.
"""
from __future__ import annotations

import argparse
import os
import subprocess
import sys
from datetime import datetime, timezone

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)
import esp_chips

ROOT = os.path.dirname(HERE)                       # packages/installer/esp32
PROJECT = os.path.dirname(os.path.dirname(os.path.dirname(ROOT)))
CIV = os.path.join(PROJECT, "packages", "userland", "civswitch")
CFS = os.path.join(PROJECT, "third_party", "CivSwitchFS")
BLOBS = os.path.join(ROOT, "blobs")

APP_OFF = 0x10000
TPL_OFF = 0x110000
APPLY_OFF = 0x290000
KEYS_OFF = 0x390000


def run(cmd, **kw):
    print("+", " ".join(cmd), flush=True)
    return subprocess.run(cmd, check=True, **kw)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--keys", default=os.path.join(ROOT, "prod.keys"),
                    help="path to prod.keys (required with --flash)")
    ap.add_argument("--core", default=os.path.join(CIV, "core.js"),
                    help="shared CivSwitch core.js")
    ap.add_argument("--cfs", default=CFS,
                    help="CivSwitchFS checkout; builds blobs/blob_cfs.bin")
    ap.add_argument("--port", default=os.environ.get("ESPPORT", ""),
                    help="serial port for flashing (default: let esptool auto-detect)")
    ap.add_argument("--flash", action="store_true", help="flash after building")
    ap.add_argument("--erase", action="store_true",
                    help="full chip erase (default with --flash; kept for compatibility)")
    ap.add_argument("--no-erase", action="store_true",
                    help="skip the full chip erase (development only)")
    ap.add_argument("--no-build", action="store_true", help="skip idf.py build")
    ap.add_argument("--no-ui", action="store_true",
                    help="build the chat payload without the log surface")
    ap.add_argument("--debug-ui", action="store_true",
                    help="debug build: show debug lines and overlay detail")
    ap.add_argument("--debug", action="store_true",
                    help="debug build: stay in the lobby after an install so "
                         "the console's log lines keep arriving (BOOT leaves)")
    ap.add_argument("--manual-payload", action="store_true",
                    help="install the manual-payload save: Load Game mounts the "
                         "panel and listens on TCP :9026 for tcp-payload.py")
    ap.add_argument("--chip", default=esp_chips.DEFAULT_CHIP,
                    choices=esp_chips.SUPPORTED_CHIPS,
                    help="target chip (default: esp32s3)")
    args = ap.parse_args()

    py = sys.executable
    stamp = datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
    print(f"build time (UTC): {stamp}", flush=True)
    print(f"target chip: {args.chip} ({esp_chips.label(args.chip)})", flush=True)
    # Every payload reports this stamp: the chat payload and the persist
    # payload both read CIV_BUILD_UTC at assembly time.
    os.environ["CIV_BUILD_UTC"] = stamp
    build_h = os.path.join(ROOT, "main", "build_time.h")
    with open(build_h, "w", encoding="utf-8") as fh:
        fh.write('#pragma once\n#define BUILD_UTC "' + stamp + '"\n')
    # The app is keyless. The keys live in the `keys` partition and are written
    # by the same script that flashes; a prebuilt package can therefore be
    # shared without prod.keys.
    keys_bin = os.path.join(BLOBS, "keys.bin")
    if os.path.exists(args.keys):
        run([py, os.path.join(HERE, "make_keys_bin.py"), args.keys,
             "--out", keys_bin])
    elif args.flash:
        print("E: no prod.keys found (pass --keys)", file=sys.stderr)
        return 1
    else:
        print("no prod.keys: build-only, keys.bin not generated")

    # --no-ui builds the payload the pre-UI way, for isolating a hang: same FS
    # code, but nothing touches the DOM. Passed through to the assembler.
    payload_args = [py, os.path.join(HERE, "make_payload.py")]
    if args.core:
        # A bare path used to be appended as a positional argument, which
        # make_payload.py ignored: --core silently built the default payload.
        payload_args += ["--core", args.core]
    if getattr(args, "no_ui", False):
        payload_args.append("--no-ui")
    if getattr(args, "debug_ui", False):
        payload_args.append("--debug-ui")
        # The persist build reads this env; the flag covers both stages.
        os.environ["CIV_DEBUG_UI"] = "1"
    else:
        # A normal build must not inherit CIV_DEBUG_UI=1 from the shell.
        os.environ.pop("CIV_DEBUG_UI", None)
    run(payload_args)
    # Default install: the persistent autoloader save. The save runs the persist
    # standalone on the next Load Game; the same-session CFS stage is not used.
    # --manual-payload keeps that save but leaves the stage-two payload out, so
    # the standalone mounts the panel and waits on TCP :9026 for tcp-payload.py.
    persist_args = [py, os.path.join(HERE, "make_persist_blobs.py"),
                    "--cfs", args.cfs]
    if args.manual_payload:
        persist_args.append("--manual-payload")
    run(persist_args)

    build_dir = os.path.join(ROOT, esp_chips.build_dir_for(args.chip))
    if not args.no_build:
        # Non-default chips get their own build directory and sdkconfig so an
        # existing S3 build/ and root sdkconfig are never clobbered or mixed.
        # Shared options come from sdkconfig.defaults; per-chip console and
        # memory overrides come from sdkconfig.defaults.<chip>.
        # --debug turns the lobby hold on at compile time: the board then stays
        # in the lobby after an install instead of dropping the LDN link, so
        # the console's log lines keep arriving. A normal build compiles it out.
        build = ["idf.py"]
        if args.chip != esp_chips.DEFAULT_CHIP:
            os.makedirs(build_dir, exist_ok=True)
            defaults = [os.path.join(ROOT, "sdkconfig.defaults")]
            chip_defaults = os.path.join(ROOT, "sdkconfig.defaults." + args.chip)
            if os.path.exists(chip_defaults):
                defaults.append(chip_defaults)
            build += ["-B", build_dir, "-DIDF_TARGET=" + args.chip,
                      "-DSDKCONFIG=" + os.path.join(build_dir, "sdkconfig"),
                      "-DSDKCONFIG_DEFAULTS=" + ";".join(defaults)]
        # Always set the option explicitly. CMake caches it, so a normal build
        # after a --debug build would otherwise keep HOLD_LOBBY=ON and the
        # board would stay in the lobby instead of returning to N-Hole.
        if getattr(args, "debug", False):
            build += ["-DCIV7_HOLD_LOBBY=ON"]
            print("debug build: HOLD_LOBBY on (BOOT leaves the lobby)")
        else:
            build += ["-DCIV7_HOLD_LOBBY=OFF"]
        build.append("build")
        run(build, cwd=ROOT)

    if not args.flash:
        print("build only; pass --flash to flash after building")
        return 0

    flash_cfg = esp_chips.flash_config_for_build(build_dir, args.chip)
    esptool = [py, "-m", "esptool", "--chip", args.chip, "-b", "460800",
               "--before", "default-reset",
               "--after", "watchdog-reset" if esp_chips.has_usb_serial_jtag(args.chip)
               else "hard-reset"]
    if args.port:
        esptool += ["-p", args.port]
    images = [
        os.path.join(build_dir, "bootloader", "bootloader.bin"),
        os.path.join(build_dir, "partition_table", "partition-table.bin"),
        os.path.join(build_dir, "esp32-ldn-civ7.bin"),
        os.path.join(BLOBS, "blob_tpl.bin"),
        os.path.join(BLOBS, "blob_apply.bin"),
        keys_bin,
    ]
    missing = [path for path in images if not os.path.exists(path)]
    if missing:
        print("E: missing images; refusing to erase the board:", file=sys.stderr)
        for path in missing:
            print("     " + path, file=sys.stderr)
        return 1

    # Full erase is the default: a partial flash can leave stale blobs or a
    # stale partition table behind, and the UDP installer then stalls in a
    # repair loop. --no-erase is only for development iterations.
    if not args.no_erase:
        print("full chip erase (use --no-erase to skip)")
        run(esptool + ["erase-flash"])
    run(esptool + ["write-flash",
                   "--flash-mode", flash_cfg["mode"],
                   "--flash-freq", flash_cfg["freq"],
                   "--flash-size", flash_cfg["size"],
                   hex(flash_cfg["bootloader_offset"]), images[0],
                   "0x8000", images[1],
                   hex(APP_OFF), images[2],
                   hex(TPL_OFF), images[3],
                   hex(APPLY_OFF), images[4],
                   hex(KEYS_OFF), images[5]])
    print("flashed. Press RESET on the board if needed, then create the wireless lobby.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
