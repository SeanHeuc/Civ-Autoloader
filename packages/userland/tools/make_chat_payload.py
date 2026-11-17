#!/usr/bin/env python3
"""Assemble the chat payload source from the in-tree pieces.

chat evaluation has no module loader: whatever we send has to be one flat
script. So the pieces are concatenated here, in dependency order, rather than
linked at runtime:

    lib/log-levels.mjs   the \u0001level: protocol
    lib/ui.mjs           the log surface
    civswitch/core.js    the loader (its entry point is replaced)
    firmware .../udp_loader.js   the UDP installer channel

The result is fed to tools/compress.cjs, which minifies and chunks it.

usage: python3 tools/make_chat_payload.py [--out FILE]
"""
from __future__ import annotations

import argparse
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
USERLAND = os.path.dirname(HERE)
PROJECT = os.path.dirname(os.path.dirname(USERLAND))

CORE = os.path.join(USERLAND, "civswitch", "core.js")
LIB = os.path.join(USERLAND, "lib")
UDP_CHANNEL = os.path.join(
    PROJECT, "packages", "firmware", "esp32", "tools", "udp_loader.js")
COMPRESS = os.path.join(USERLAND, "tools", "compress.cjs")

# core.js calls this once the TCP loader is up; the ESP32 entry replaces the
# call with the UDP channel.
ENTRY = "        remote_js_loader();"

# The stage titles the user see. "\u000f" below is a single control
# character (info level), the same encoding log-levels.mjs defines.
INFO = "\u000f"


def banner() -> str:
    return ('await log("' + INFO + ':Civ-Autoloader v1.0 by sean");\n'
            '        await log("' + INFO + ':CivSwitch by Gezine");')


def flatten_module(path: str) -> str:
    """One .mjs -> statements that can live in an enclosing scope."""
    text = open(path, encoding="utf-8").read()
    # Drop the import block; the dependencies are concatenated before us.
    text = re.sub(r"^import .*?;\s*$", "", text, flags=re.M)
    text = text.replace("export function", "function")
    text = text.replace("export const", "const")
    text = text.replace("export default", "const __default =")
    return text


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default="")
    args = ap.parse_args()

    core = open(CORE, encoding="utf-8").read()
    if ENTRY not in core:
        print(f"E: entry point {ENTRY!r} not found in {CORE}", file=sys.stderr)
        return 1

    original_banner = 'await log("' + INFO + ':CivSwitch by Gezine");'
    if original_banner in core:
        core = core.replace(original_banner, banner(), 1)
    else:
        print("W: banner line not found; leaving it", file=sys.stderr)

    channel = open(UDP_CHANNEL, encoding="utf-8").read()
    combined = core.replace(ENTRY, channel)

    parts = [flatten_module(os.path.join(LIB, "log-levels.mjs")),
             flatten_module(os.path.join(LIB, "ui.mjs")),
             combined]

    tmp = tempfile.mkdtemp(prefix="civ7payload_")
    try:
        source = os.path.join(tmp, "chat.js")
        output = os.path.join(tmp, "payload.txt")
        with open(source, "w", encoding="utf-8") as fh:
            fh.write("\n".join(parts))

        env = dict(os.environ)
        modules = os.path.join(USERLAND, "node_modules")
        if os.path.isdir(modules):
            env["NODE_PATH"] = modules
        run = subprocess.run(["node", COMPRESS, source, output, "--max=1000"],
                             capture_output=True, text=True, env=env)
        print(run.stdout.strip())
        if run.returncode != 0:
            print(run.stderr, file=sys.stderr)
            return 2

        lines = [l for l in open(output, encoding="utf-8").read().splitlines()
                 if l.strip()]
    finally:
        import shutil
        shutil.rmtree(tmp, ignore_errors=True)

    dest = args.out or os.path.join(
        PROJECT, "packages", "firmware", "esp32", "main", "chat_payload.h")
    with open(dest, "w", encoding="utf-8") as fh:
        fh.write("/* Generated from packages/userland - DO NOT COMMIT. */\n")
        fh.write("#ifndef CHAT_PAYLOAD_H\n#define CHAT_PAYLOAD_H\n\n")
        fh.write("#define CHAT_LINE_COUNT %d\n\n" % len(lines))
        fh.write("static const char *const CHAT_LINES[CHAT_LINE_COUNT] = {\n")
        for line in lines:
            fh.write('    "%s",\n' % escape(line))
        fh.write("};\n\n#endif\n")

    print("wrote %s (%d chat lines, max %d chars)" %
          (dest, len(lines), max(len(l) for l in lines)))
    return 0


def escape(text: str) -> str:
    out = []
    for ch in text:
        if ch == "\\":
            out.append("\\\\")
        elif ch == '"':
            out.append('\\"')
        elif ch == "?":
            out.append("\\?")
        else:
            out.append(ch)
    return "".join(out)


if __name__ == "__main__":
    sys.exit(main())
