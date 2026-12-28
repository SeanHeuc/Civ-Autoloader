#!/usr/bin/env node
/**
 * Verifies every binding the autoloader overlay pulls from `coreRuntime` is
 * actually provided by the built payload.
 *
 * Why this exists: upstream regularly deletes "dead code", and the overlay is
 * not upstream. When a function the overlay calls is deleted, nothing fails at
 * build time -- the destructuring simply yields `undefined`, and the failure
 * appears at runtime, on the console, in the middle of an install. That
 * happened three times after the last merge:
 *
 *   ipcSimpleCmd    -> "AUTOLOADER: ERROR: ipcSimpleCmd is not a function"
 *   launchRawWorker -> "HEN: auto failed: launchRawWorker is not a function"
 *   sendDomainCmdB  -> (same class, caught by this check)
 *
 * The obvious check -- "is the name in the payload text?" -- is useless: the
 * overlay's own `const {name} = coreRuntime` puts the name there. This reads
 * the actual `__CIVSWITCH_CORE_API__` object out of the built payload instead.
 *
 * usage:
 *   node tools/check-core-api.mjs [payload.js]
 *
 * Default payload: third_party/CivSwitchFS/dist/persist/tcp-payload.js
 */
import {readFileSync, existsSync} from "node:fs";
import path from "node:path";
import {fileURLToPath} from "node:url";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const USERLAND = path.dirname(HERE);
const CFS = path.join(USERLAND, "..", "..", "third_party", "CivSwitchFS");
const PROJECT = path.join(USERLAND, "..", "..");
const DEFAULT_PAYLOAD = path.join(CFS, "dist", "persist", "tcp-payload.js");

// Every module that takes bindings from the shared runtime API.
const OVERLAY = [
    "src/core/autoloader-fs.mjs",
    "src/core/autoloader-kaihen.mjs",
    "src/core/autoloader.mjs",
    "src/core/autoloader-endpoint.mjs",
    "src/core/autoloader-settle.mjs",
    "src/core/timing-slot.mjs"
];

const payloadPath = process.argv[2] || DEFAULT_PAYLOAD;
if (!existsSync(payloadPath)) {
    console.error(`no payload at ${payloadPath}`);
    console.error("build it first: (cd third_party/CivSwitchFS && " +
        "node tools/persist-build.mjs --manual-payload)");
    process.exit(2);
}

const payload = readFileSync(payloadPath, "utf8");
const api = payload.match(/__CIVSWITCH_CORE_API__\s*=\s*\{([\s\S]*?)\};/);
if (!api) {
    console.error("the payload does not build a __CIVSWITCH_CORE_API__ object");
    process.exit(2);
}
// The payload may be minified, where {name: name} becomes {name}; accept both
// the quoted-key and shorthand forms.
const provided = new Set();
for (const part of api[1].split(",")) {
    const key = part.split(":")[0].trim().replace(/^["']|["']$/g, "");
    if (/^[A-Za-z_$][\w$]*$/.test(key)) provided.add(key);
}

console.log(`payload: ${path.relative(PROJECT, payloadPath)}`);
console.log(`core API entries: ${provided.size}\n`);

let failed = 0;
for (const file of OVERLAY) {
    const full = path.join(CFS, file);
    if (!existsSync(full)) continue;
    const source = readFileSync(full, "utf8");
    const match = source.match(/const\s*\{([^}]*)\}\s*=\s*coreRuntime;/);
    if (!match) {
        console.log(`${file}: no coreRuntime destructuring`);
        continue;
    }
    const names = match[1].split(",").map(n => n.trim()).filter(Boolean);
    const missing = names.filter(n => !provided.has(n));
    if (missing.length) {
        failed += missing.length;
        console.log(`  FAIL  ${file}`);
        for (const name of missing)
            console.log(`        ${name} -- not in the built core API`);
    } else {
        console.log(`  ok    ${file} (${names.length} bindings)`);
    }
}

console.log(failed
    ? `\n${failed} binding(s) missing: upstream deleted them, restore them in ` +
      "the ipc/threads module the overlay imports from"
    : "\nall overlay bindings are provided");
process.exitCode = failed ? 1 : 0;
