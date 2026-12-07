#!/usr/bin/env python3
"""Write the firmware's chat_payload.h from the shared chat-payload assembler.

The assembly itself lives in `packages/installer/build-payload.js`: it is the
one place that knows the module order, the flatten rules and the codec, and the
NRO and Linux transports call it as well. This file only runs it and turns its
JSON output into the C header the ESP32 firmware embeds.

It used to do its own flattening in Python. The two assemblers drifted: this one
included lib/log.mjs and installLog(), the Node one did not, so a payload built
by the Node path mounted a panel whose addSink was undefined and which never
received a line. One assembler, one answer.

usage: python3 tools/make_chat_payload.py [--out FILE] [--no-ui] [--debug-ui]
"""
from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
USERLAND = os.path.dirname(HERE)
PROJECT = os.path.dirname(os.path.dirname(USERLAND))

BUILD_PAYLOAD = os.path.join(
    PROJECT, "packages", "installer", "build-payload.js")
DEFAULT_OUT = os.path.join(
    PROJECT, "packages", "installer", "esp32", "main", "chat_payload.h")


def escape(text: str) -> str:
    out = []
    for ch in text:
        if ch == "\\":
            out.append("\\\\")
        elif ch == '"':
            out.append('\\"')
        elif ch == "?":
            # A literal "?" can form a trigraph when the header is pasted into
            # a translation unit; escaping it is free.
            out.append("\\?")
        else:
            out.append(ch)
    return "".join(out)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default="")
    ap.add_argument("--core", default="",
                    help="userland core.js to assemble (default: the vendored one)")
    # Build without the log surface at all, so the payload behaves like the
    # pre-UI version: nothing touches the DOM. This is how a UI bug is told
    # apart from a FS bug by building the same code both ways.
    ap.add_argument("--no-ui", action="store_true",
                    help="omit lib/ui.mjs; the native logger draws instead")
    ap.add_argument("--debug-ui", action="store_true",
                    help="debug build: show debug lines and overlay detail")
    args = ap.parse_args()

    if not os.path.exists(BUILD_PAYLOAD):
        print(f"E: assembler missing: {BUILD_PAYLOAD}", file=sys.stderr)
        return 1

    tmp = tempfile.mkdtemp(prefix="civ7chat_")
    try:
        lines_path = os.path.join(tmp, "lines.json")
        command = ["node", BUILD_PAYLOAD, "--out", lines_path]
        if args.core:
            command += ["--core", args.core]
        if args.no_ui:
            command.append("--no-ui")
        if args.debug_ui:
            command.append("--debug-ui")
        run = subprocess.run(command, capture_output=True, text=True)
        if run.stderr.strip():
            print(run.stderr.strip(), file=sys.stderr)
        if run.returncode != 0:
            return 2
        with open(lines_path, encoding="utf-8") as fh:
            lines = json.load(fh)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

    dest = args.out or DEFAULT_OUT
    with open(dest, "w", encoding="utf-8") as fh:
        fh.write("/* Generated from packages/userland - DO NOT COMMIT. */\n")
        fh.write("#ifndef CHAT_PAYLOAD_H\n#define CHAT_PAYLOAD_H\n\n")
        fh.write("#define CHAT_LINE_COUNT %d\n\n" % len(lines))
        fh.write("static const char *const CHAT_LINES[CHAT_LINE_COUNT] = {\n")
        for line in lines:
            fh.write('    "%s",\n' % escape(line))
        fh.write("};\n\n#endif\n")

    print("wrote %s (%d chat lines, max %d chars)" %
          (dest, len(lines), max(len(line) for line in lines)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
