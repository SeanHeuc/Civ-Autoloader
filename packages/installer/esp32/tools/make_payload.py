#!/usr/bin/env python3
"""Build main/chat_payload.h (delegates to packages/userland).

Kept as the firmware-side entry point so the build script and docs do not have
to know where the userland assembler lives.
"""
from __future__ import annotations

import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)                    # packages/installer/esp32
PROJECT = os.path.dirname(os.path.dirname(os.path.dirname(ROOT)))
ASSEMBLER = os.path.join(PROJECT, "packages", "userland", "tools",
                         "make_chat_payload.py")
OUT = os.path.join(ROOT, "main", "chat_payload.h")


def main() -> int:
    """Delegates to packages/userland/tools/make_chat_payload.py.

    The assembly moved there when CivSwitch became vendored source in this
    repository: the chat script is userland code (loader + UI + installer
    channel), not firmware code. Kept as a thin wrapper so build_and_flash.py
    and the docs keep working.
    """
    if not os.path.exists(ASSEMBLER):
        print(f"E: {ASSEMBLER} is missing", file=sys.stderr)
        return 1
    command = [sys.executable, ASSEMBLER, "--out", OUT]
    argv = sys.argv[1:]
    if "--core" in argv:
        at = argv.index("--core")
        if at + 1 >= len(argv):
            print("E: --core needs a path", file=sys.stderr)
            return 1
        command += ["--core", argv[at + 1]]
    if "--no-ui" in argv:
        command.append("--no-ui")
    if "--debug-ui" in argv:
        command.append("--debug-ui")
    rc = subprocess.run(command).returncode
    return rc


if __name__ == "__main__":
    sys.exit(main())
