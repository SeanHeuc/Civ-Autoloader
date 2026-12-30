"""Supported ESP32-family targets for the Civ-Autoloader LDN firmware.

This module is self-contained (standard library only) because it is also
shipped inside the prebuilt package zip next to flash_prebuilt.py.

Target facts that differ across chips:
  * bootloader offset: ESP32 and ESP32-S2 load the second-stage bootloader at
    0x1000; ESP32-S3/C3/C6/C2 load it at 0x0. The partition table is at 0x8000
    on all of them and this project uses one 4 MB partition layout everywhere.
  * console / USB: S3, C3 and C6 use the built-in USB-Serial/JTAG controller
    for the console and native USB flashing. ESP32, ESP32-S2 and ESP32-C2 have
    no USB-Serial/JTAG controller and use the UART0 console / a USB-UART bridge.
  * flash frequency: matches each target's ESP-IDF default unless overridden
    by the local package manifest (flash_config.json).
"""
from __future__ import annotations

import json
import os
import sys

DEFAULT_CHIP = "esp32s3"

CHIPS = {
    "esp32s3": {
        "label": "ESP32-S3",
        "package_tag": "esp32",
        "bootloader_offset": 0x0,
        "usb_serial_jtag": True,
        "flash_freq": "80m",
    },
    "esp32c3": {
        "label": "ESP32-C3",
        "package_tag": "esp32c3",
        "bootloader_offset": 0x0,
        "usb_serial_jtag": True,
        "flash_freq": "80m",
    },
    "esp32c6": {
        "label": "ESP32-C6",
        "package_tag": "esp32c6",
        "bootloader_offset": 0x0,
        "usb_serial_jtag": True,
        "flash_freq": "80m",
    },
    "esp32c2": {
        "label": "ESP32-C2",
        "package_tag": "esp32c2",
        "bootloader_offset": 0x0,
        "usb_serial_jtag": False,
        "flash_freq": "60m",
    },
    "esp32s2": {
        "label": "ESP32-S2",
        "package_tag": "esp32s2",
        "bootloader_offset": 0x1000,
        "usb_serial_jtag": False,
        "flash_freq": "80m",
    },
    "esp32": {
        "label": "ESP32",
        "package_tag": "esp32-classic",
        "bootloader_offset": 0x1000,
        "usb_serial_jtag": False,
        "flash_freq": "40m",
    },
}
SUPPORTED_CHIPS = tuple(CHIPS)
FLASH_SIZE = "4MB"
FLASH_MODE = "dio"


def chip_info(chip: str) -> dict:
    if chip not in CHIPS:
        raise ValueError("unsupported ESP32 chip: " + str(chip))
    return CHIPS[chip]


def bootloader_offset(chip: str) -> int:
    return int(chip_info(chip)["bootloader_offset"])


def has_usb_serial_jtag(chip: str) -> bool:
    return bool(chip_info(chip)["usb_serial_jtag"])


def console_kind(chip: str) -> str:
    return "USB-Serial/JTAG" if has_usb_serial_jtag(chip) else "UART0"


def label(chip: str) -> str:
    return chip_info(chip)["label"]


def build_dir_for(chip: str) -> str:
    return "build" if chip == DEFAULT_CHIP else "build-" + chip


def app_filename(chip: str) -> str:
    # The S3 package kept the historic "Civ-Autoloader-esp32.bin" name.
    return f"Civ-Autoloader-{chip_info(chip)['package_tag']}.bin"


def package_name(chip: str, version: str) -> str:
    return f"Civ-Autoloader-{chip_info(chip)['package_tag']}-{version}"


def default_flash_settings(chip: str) -> dict:
    info = chip_info(chip)
    return {
        "mode": FLASH_MODE,
        "freq": info["flash_freq"],
        "size": FLASH_SIZE,
    }


def flash_config_for_build(build_dir: str, chip: str) -> dict:
    """Read the IDF-generated flasher_args.json, falling back to chip defaults."""
    settings = default_flash_settings(chip)
    boot_offset = bootloader_offset(chip)
    path = os.path.join(build_dir, "flasher_args.json")
    try:
        with open(path, encoding="utf-8") as fh:
            data = json.load(fh)
        flash = data.get("flash_settings") or {}
        if flash.get("flash_mode"):
            settings["mode"] = flash["flash_mode"]
        if flash.get("flash_freq"):
            settings["freq"] = flash["flash_freq"]
        if flash.get("flash_size"):
            settings["size"] = flash["flash_size"]
        boot = (data.get("bootloader") or {}).get("offset")
        if boot is not None:
            boot_offset = int(str(boot), 0)
    except (OSError, ValueError, TypeError):
        pass
    return {
        "mode": settings["mode"],
        "freq": settings["freq"],
        "size": settings["size"],
        "bootloader_offset": boot_offset,
    }


def detect_chip_from_package(name: str) -> str:
    """Map a prebuilt package folder name to its chip.

    Only used for older packages without flash_config.json. The S3 package
    uses the generic historic "esp32" token, so specific tokens are checked
    first and S3 is the fallback.
    """
    low = str(name).lower()
    for chip in SUPPORTED_CHIPS:
        if chip == DEFAULT_CHIP:
            continue
        tag = CHIPS[chip]["package_tag"]
        if tag in low:
            return chip
    return DEFAULT_CHIP


def _main(argv: list[str]) -> int:
    if len(argv) >= 2 and argv[1] == "--list":
        print(" ".join(SUPPORTED_CHIPS))
        return 0
    if len(argv) >= 2 and argv[1] == "--validate":
        if len(argv) != 3 or argv[2] not in CHIPS:
            bad = argv[2] if len(argv) >= 3 else ""
            print(
                f"unsupported ESP32 chip: {bad} (expected one of: "
                + ", ".join(SUPPORTED_CHIPS) + ")",
                file=sys.stderr,
            )
            return 1
        return 0
    if len(argv) >= 2 and argv[1] == "--info":
        if len(argv) != 3:
            return 1
        try:
            info = chip_info(argv[2])
        except ValueError as error:
            print(error, file=sys.stderr)
            return 1
        print(json.dumps({"chip": argv[2], **info}, indent=2, sort_keys=True))
        return 0
    print(
        "usage: esp_chips.py --list | --validate CHIP | --info CHIP\n"
        "supported chips: " + ", ".join(SUPPORTED_CHIPS)
    )
    return 0


if __name__ == "__main__":
    sys.exit(_main(sys.argv))
