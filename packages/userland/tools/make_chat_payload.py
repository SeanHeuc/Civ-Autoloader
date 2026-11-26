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

# core.js prints its own program name as its first action, before the exploit
# runs, so the panel is never empty. This banner is only the upstream credit,
# and it keeps its place in the original log order.

INFO = "\u000f"

def flatten_module(path: str) -> str:
    """One .mjs -> statements that can live in an enclosing scope.

    Imports are dropped: the dependency order is fixed by main() below, and
    every module is concatenated into a single scope. Exports become plain
    declarations so a later module can call an earlier one.
    """
    text = open(path, encoding="utf-8").read()
    text = re.sub(r"^import\s+.*?;\s*$", "", text, flags=re.M)
    # `export {a, b} from "./x.mjs";` is a re-export; nothing to emit.
    text = re.sub(r"^export\s*\{[^}]*\}\s*from\s*.*?;\s*$", "", text, flags=re.M)
    text = re.sub(r"^export\s*\{[^}]*\}\s*;?\s*$", "", text, flags=re.M)
    text = re.sub(r"^export\s+default\s+", "const __default = ", text, flags=re.M)
    text = re.sub(r"^export\s+(async\s+function|function|const|let|var|class)\b",
                  r"\1", text, flags=re.M)
    return text


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default="")
    # Build without the log surface at all, so the payload behaves exactly like
    # the pre-UI version: the native logger renders its own <pre> and nothing
    # here touches the DOM. This exists to tell a UI bug apart from a FS bug by
    # building the same code both ways.
    ap.add_argument("--no-ui", action="store_true",
                    help="omit lib/ui.mjs; the native logger draws instead")
    # Mount the surface but draw nothing: isolates the DOM work from simply
    # having the module present.
    ap.add_argument("--no-render", action="store_true",
                    help="mount the UI but skip all DOM writes")
    # Between the full surface and no surface at all: one text node for the
    # whole transcript. No per-line elements, no layout reads.
    ap.add_argument("--simple-render", action="store_true",
                    help="mount the UI and draw into a single text node")
    # Smallest possible surface: one <pre>, one text node. Tests whether the
    # amount of DOM created before the exploit is what breaks call_rop.
    ap.add_argument("--minimal-ui", action="store_true",
                    help="mount a single <pre> instead of the full panel")
    args = ap.parse_args()

    core = open(CORE, encoding="utf-8").read()
    if ENTRY not in core:
        print(f"E: entry point {ENTRY!r} not found in {CORE}", file=sys.stderr)
        return 1

    original_banner = 'await log("' + INFO + ':CivSwitch by Gezine");'
    if original_banner not in core:
        print("W: upstream credit line not found", file=sys.stderr)

    channel = open(UDP_CHANNEL, encoding="utf-8").read()
    # The relay is a sink now, so the channel body is unchanged; it simply
    # registers rather than wrapping the logger.
    combined = core.replace(ENTRY, channel)

    # Order matters: the protocol first, the pipeline second (it imports the
    # normalizer), the panel next (it imports the protocol), the loader last.
    parts = [flatten_module(os.path.join(LIB, "log-levels.mjs")),
             flatten_module(os.path.join(LIB, "log.mjs"))]
    if not args.no_ui:
        parts.append(flatten_module(os.path.join(LIB, "ui.mjs")))
    parts.append("installLog();")
    if args.no_ui:
        parts.append("globalThis.__CIV_NATIVE_LOG__ = true;")
    if args.no_render:
        parts.append("globalThis.__CIV_NO_RENDER__ = true;")
    if args.simple_render:
        parts.append("globalThis.__CIV_SIMPLE_RENDER__ = true;")
    if args.minimal_ui:
        parts.append("globalThis.__CIV_MINIMAL_UI__ = true;")
    parts.append(combined)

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
