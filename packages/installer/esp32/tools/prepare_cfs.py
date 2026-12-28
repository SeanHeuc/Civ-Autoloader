#!/usr/bin/env python3
"""Wire the autoloader hook into a CivSwitchFS checkout.

The overlay files (autoloader.mjs, autoloader-fs.mjs, autoloader-kaihen.mjs,
autoloader-endpoint.mjs, autoloader-settle.mjs) live in the checkout's
src/core/ directory. This script only patches src/core.js so the attempt loop
runs the follow-up kaiHEN stage after a clean retained promotion.
"""
from __future__ import annotations

import argparse
import os
import sys

IMPORT_ADD = 'import {run as runAutoloaderStage} from "./core/autoloader.mjs";'
IMPORT_ANCHOR = 'import coreRuntime, {waitMs} from "./core/runtime.mjs";'
CALL_ANCHOR = '        await cleanupRegimeDrain();'
MARKER = '        // autoloader-followup'
CALL_BLOCK = (
    MARKER + '\n'
    '        if (runControl.lastAttemptResult?.permissionProven === true &&\n'
    '            runControl.lastAttemptResult?.cleanSessionComplete === true &&\n'
    '            runControl.lastAttemptResult?.stoppedByUser !== true &&\n'
    '            runControl.stopRequested !== true &&\n'
    '            globalThis.__CIV_UNSAFE_STATE__ !== true &&\n'
    '            globalThis.fsKaihen?.domainSession) {\n'
    '            try {\n'
    '                await runAutoloaderStage();\n'
    '            } catch (error) {\n'
    '                await log("AUTOLOADER: ERROR: " +\n'
    '                    String(error && error.message ? error.message : error));\n'
    '            }\n'
    '        }'
)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--dir", required=True, help="CivSwitchFS checkout")
    args = ap.parse_args()
    root = os.path.abspath(args.dir)
    core = os.path.join(root, "src", "core.js")
    if not os.path.isfile(core):
        print(f"E: {core} is not a CivSwitchFS checkout", file=sys.stderr)
        return 1
    for name in ("autoloader.mjs", "autoloader-fs.mjs", "autoloader-kaihen.mjs",
                 "autoloader-endpoint.mjs", "autoloader-settle.mjs"):
        if not os.path.isfile(os.path.join(root, "src", "core", name)):
            print(f"E: missing src/core/{name}; copy the overlay into the checkout first",
                  file=sys.stderr)
            return 4
    text = open(core, encoding="utf-8").read()
    if 'from "./core/autoloader.mjs"' not in text:
        if IMPORT_ANCHOR not in text:
            print("E: runtime import anchor missing", file=sys.stderr)
            return 2
        text = text.replace(IMPORT_ANCHOR, IMPORT_ANCHOR + "\n" + IMPORT_ADD, 1)
    if MARKER not in text:
        if CALL_ANCHOR not in text:
            print("E: cleanup anchor missing", file=sys.stderr)
            return 3
        text = text.replace(CALL_ANCHOR, CALL_ANCHOR + "\n\n" + CALL_BLOCK, 1)
    open(core, "w", encoding="utf-8").write(text)
    print(f"patched {root}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
