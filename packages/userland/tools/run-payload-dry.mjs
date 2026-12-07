#!/usr/bin/env node
/**
 * Runs the assembled payload in Node with stubs for the console APIs.
 *
 * The point is to catch a throw or a hang in the log path before a flash cycle
 * lasts two minutes. This paid for itself: the payload stopped dead right after
 * mounting the panel, and the cause was visible here in one second.
 *
 * usage: node tools/run-payload-dry.mjs [--keep]
 */
import {readFileSync, writeFileSync} from "node:fs";
import {execFileSync} from "node:child_process";
import path from "node:path";
import {fileURLToPath} from "node:url";
import os from "node:os";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const USERLAND = path.dirname(HERE);
const PROJECT = path.dirname(path.dirname(USERLAND));

function flatten(file) {
    let text = readFileSync(file, "utf8");
    text = text.replace(/^import\s+.*?;\s*$/gm, "");
    text = text.replace(/^export\s*\{[^}]*\}\s*from\s*.*?;\s*$/gm, "");
    text = text.replace(/^export\s*\{[^}]*\}\s*;?\s*$/gm, "");
    text = text.replace(/^export\s+default\s+/gm, "const __default = ");
    text = text.replace(/^export\s+(async\s+function|function|const|let|var|class)\b/gm, "$1");
    return text;
}

const lib = name => path.join(USERLAND, "lib", name);
const core = path.join(USERLAND, "civswitch", "core.js");
const channel = path.join(PROJECT, "packages", "installer", "esp32", "tools",
                          "udp_loader.js");
const ENTRY = "        remote_js_loader();";

let coreText = readFileSync(core, "utf8");
if (!coreText.includes(ENTRY)) {
    console.error("run-payload-dry: entry point not found in core.js");
    process.exit(1);
}
coreText = coreText.replace(ENTRY, readFileSync(channel, "utf8"));

const version = JSON.parse(readFileSync(
    path.join(USERLAND, "version.json"), "utf8")).version;
const identity = "var __CIV_VERSION__ = " + JSON.stringify(version) + ";\n" +
    "var __CIV_BUILD_UTC__ = \"dry-run\";\n";

const source = [
    identity,
    flatten(lib("log-levels.mjs")),
    flatten(lib("log.mjs")),
    flatten(lib("ui.mjs")),
    "installLog();",
    coreText
].join("\n");

const file = path.join(os.tmpdir(), "civ7payload-dry.js");
writeFileSync(file, source);

// --- stubs -----------------------------------------------------------------
//
// Everything the payload touches before the exploit. The exploit itself is not
// run: this script stops at the first line logged after "ROP setup finished",
// which is the point where the panel mounts.

const frames = [];
const trace = [];
let mountedAt = -1;

class Node {
    constructor(tag) {
        this.tag = tag;
        this.children = [];
        this._text = "";
        this.style = {};
        this.attributes = {};
    }
    append(...nodes) { this.children.push(...nodes); }
    appendChild(node) { this.children.push(node); return node; }
    setAttribute(name, value) { this.attributes[name] = value; }
    get textContent() {
        return this.children.length ? this.children.map(c => c.textContent).join("") : this._text;
    }
    set textContent(value) { this.children = []; this._text = String(value); }
    querySelector() { return null; }
    querySelectorAll() { return []; }
    remove() {}
}

const document = {
    body: new Node("body"),
    createElement: tag => new Node(tag),
    querySelector: () => null,
    querySelectorAll: () => []
};

globalThis.document = document;
globalThis.innerWidth = 1920;
globalThis.innerHeight = 1080;
globalThis.window = globalThis;
globalThis.requestAnimationFrame = fn => { frames.push(fn); return frames.length; };
// navigator is read-only in Node and the payload does not need ours.
globalThis.location = {href: "app://civ7"};

// The console's globals the payload reaches for.
globalThis.Sound = {volumeSetMaster() {}};
globalThis.gc = () => {};
globalThis.__STOP_AFTER_MOUNT__ = true;

// Drain frames without running the exploit: the point is the log path.
async function pump() {
    let guard = 0;
    while (frames.length && guard++ < 200) {
        const fn = frames.shift();
        fn();
        await Promise.resolve();
        await Promise.resolve();
    }
}

// Run the payload. It is an async IIFE; a throw becomes a rejection.
let failure = null;
process.on("unhandledRejection", reason => { failure = reason; });

try {
    await import("file://" + file);
} catch (error) {
    failure = error;
}
await pump();

if (failure) {
    console.log("PAYLOAD THREW:", failure && failure.message);
    console.log((failure && failure.stack || "").split("\n").slice(0, 8).join("\n"));
    process.exitCode = 1;
} else {
    console.log("payload loaded without throwing");
}

const ui = globalThis.__CIV_UI_STATS__;
console.log("panel:", ui ? "mounted" : "not mounted");
if (!ui) {
    console.error("run-payload-dry: the panel did not mount");
    process.exitCode = 1;
}
if (ui) {
    console.log("  received:", ui.received ?? 0,
                " rows:", (ui.lines || []).length,
                " percent:", ui.percent,
                " painted:", ui.painted);
    console.log("  phase:", ui.phase && ui.phase.textContent);
    console.log("  label:", ui.label && ui.label.textContent);
}
console.log("source kept at", file);
