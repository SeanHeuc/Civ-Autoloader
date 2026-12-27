#!/usr/bin/env node
/**
 * Verifies the assembled persist payload in the ways a console cannot tell us.
 *
 * Two failures in this area produced a black screen with no error at all, which
 * is the most expensive kind: nothing on screen, nothing over serial, nothing in
 * any log. Both are structural, so they can be checked here in a second instead
 * of costing a flash cycle each.
 *
 *   1. The panel bundle must be *defined* before persist/core.js *calls*
 *      installLog() or mountAutoloaderUI(). When it was spliced in below those
 *      calls, installLog was undefined, the payload threw immediately, and the
 *      screen stayed black.
 *
 *   2. The upstream surface must not be present at all. CivSwitchFS's own
 *      console (visuals.mjs, its <pre> fallback) used to be bundled alongside
 *      ours; two UIs, one product. It must never come back.
 *
 * usage: node tools/check-persist-payload.mjs
 */
import {readFileSync} from "node:fs";
import {inflateRawSync} from "node:zlib";
import path from "node:path";
import {fileURLToPath} from "node:url";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const USERLAND = path.dirname(HERE);
const CFS = path.join(USERLAND, "..", "..", "third_party", "CivSwitchFS");

let failures = 0;
function check(name, condition, detail) {
    if (condition) { console.log(`  ok    ${name}`); return; }
    failures++;
    console.log(`  FAIL  ${name}${detail ? " -- " + detail : ""}`);
}

// The stage is base64(deflate(script)) (older builds) or Z85(deflate(script))
// (current builds) inside an eval; decode it the same way the console does
// rather than searching the compressed bytes.
const stagePath = path.join(CFS, "dist", "persist", "standalone.js");
const stage = readFileSync(stagePath, "utf8");
const z85Literal = stage.match(/Z85\(("(?:[^"\\]|\\.)*")\)/);
const b64Literal = stage.match(/B64\(("(?:[^"\\]|\\.)*")\)/);
const literal = z85Literal || b64Literal;
if (!literal) {
    console.log("E: no payload literal in standalone.js -- run the persist build");
    process.exit(1);
}
let compressed;
if (z85Literal) {
    const Z85_ALPHABET = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ.-:+=^!/*?_,>()[]{}@%$#";
    const map = {};
    for (let i = 0; i < 85; i++) map[Z85_ALPHABET[i]] = i;
    const encoded = JSON.parse(z85Literal[1]);
    const bytes = [];
    for (let i = 0; i < encoded.length; i += 5) {
        let value = (((map[encoded[i]] * 85 + map[encoded[i + 1]]) * 85 +
            map[encoded[i + 2]]) * 85 + map[encoded[i + 3]]) * 85 +
            map[encoded[i + 4]];
        bytes.push(value >>> 24 & 255, value >>> 16 & 255,
            value >>> 8 & 255, value & 255);
    }
    compressed = Buffer.from(bytes);
} else {
    compressed = Buffer.from(JSON.parse(b64Literal[1]), "base64");
}
const script = inflateRawSync(compressed).toString("ascii");

console.log(`payload: ${script.length} bytes\n`);

console.log("definition order");
{
    const defined = script.indexOf("var __CIV_AUTOLOADER_PANEL__=");
    const callLog = script.indexOf("installLog();");
    const callMount = script.indexOf("var __panel=mountAutoloaderUI()");
    check("the panel bundle is present", defined >= 0, `at ${defined}`);
    check("installLog() is called", callLog >= 0, `at ${callLog}`);
    check("the panel is mounted", callMount >= 0, `at ${callMount}`);
    check("the bundle is defined before installLog() is called",
        defined >= 0 && callLog > defined, `def ${defined} vs call ${callLog}`);
    check("the bundle is defined before mountAutoloaderUI() is called",
        defined >= 0 && callMount > defined, `def ${defined} vs mount ${callMount}`);
}

console.log("\nupstream surface removed");
// The label "CivSwitchFS logs" is allowed to appear: our own panel removes any
// element carrying it, so a leftover from an earlier stage cannot sit behind the
// new surface. What must not appear is the *implementation* of that surface --
// its module, its installer, and its global name.
for (const probe of ["CIVSWITCHFS_PERSIST_VISUALS__",
                     "installEarlyVisualLogPatch",
                     "installVisualLogPatch",
                     "applyLegacyConsoleStyle",
                     "BETTER_CONSOLE_FORWARDER"]) {
    check(`${probe} is gone`, !script.includes(probe),
        "the old surface is still bundled");
}

console.log("\nour surface present");
for (const probe of ["nintendo_udsg", "mountAutoloaderUI", "installLog"]) {
    check(`${probe} present`, script.includes(probe));
}

console.log("\nlog channel");
{
    // Stage two's log leaves the console over the same socket the payload
    // arrived on: remote_js_loader() points the sink at the client before it
    // evals anything. That is the channel now. The separate debugger did the
    // same job twice, needed its own port, and could fail without saying so --
    // it is not part of the build, and a build that quietly brings it back is a
    // regression, not a spare tyre.
    check("the TCP loader is present", script.includes("remote_js_loader"));
    check("it announces the listener", script.includes("Awaiting payload at"));
    check("the socket log sink is wired", script.includes("_log_socket_fd"));
    // Publishing addSink is what makes the sink register at all. It was missing
    // once: the payload installed and every log line was dropped, which looked
    // exactly like a crash before the first line.
    check("the pipeline publishes addSink",
        script.includes("__CIV_AUTOLOADER_PANEL__.addSink"),
        "the socket sink would be skipped at runtime");
    check("no second debug channel", !script.includes("waitForDebugger"),
        "a separate listener came back; stage two logs over the loader socket");
}

console.log(`\n${failures === 0 ? "all checks passed" : failures + " FAILED"}`);
process.exitCode = failures === 0 ? 0 : 1;
