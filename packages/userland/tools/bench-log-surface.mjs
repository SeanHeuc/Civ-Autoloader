#!/usr/bin/env node
/**
 * Measures how long the panel takes to show a line, against the two reference
 * renderers it is compared with.
 *
 * The complaint was concrete: the autoloader panel lags behind the install
 * while CivSwitch's own logger keeps up. "Lag" needs a number, or the fix is a
 * guess. This runs the same transcript through three renderers and reports the
 * time each takes per line:
 *
 *   pre      upstream's single <pre>, textContent replaced wholesale
 *   pool     this panel: a fixed row pool, batched per frame
 *   perline  a row element created per line (the version that froze)
 *
 * The DOM is a stub, so this measures the JavaScript and the style writes, not
 * the console's own rasteriser. That is the part that differs between the
 * three and the part a fix can change.
 *
 * usage: node tools/bench-log-surface.mjs [lines]
 */
import {readFileSync} from "node:fs";
import path from "node:path";
import {fileURLToPath} from "node:url";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const USERLAND = path.dirname(HERE);
const LINES = Number(process.argv[2]) || 200;

// --- a DOM stub that counts the work -------------------------------------
//
// Every property write is counted, because on this console the cost of a log
// line is dominated by how many times the renderer touches the DOM.

const counts = {text: 0, style: 0, create: 0, append: 0};

class Style {
    set color(value) { counts.style++; this._color = value; }
    get color() { return this._color; }
    set fontWeight(value) { counts.style++; this._fontWeight = value; }
    get fontWeight() { return this._fontWeight; }
}

class Node {
    constructor(tag) {
        this.tag = tag;
        this.children = [];
        this._text = "";
        this.style = new Style();
        this.attributes = {};
        counts.create++;
    }
    append(...nodes) { for (const node of nodes) { this.children.push(node); counts.append++; } }
    appendChild(node) { this.children.push(node); counts.append++; return node; }
    setAttribute(name, value) { this.attributes[name] = value; }
    get textContent() {
        if (this.children.length === 0) return this._text;
        return this.children.map(child => child.textContent).join("");
    }
    set textContent(value) {
        counts.text++;
        this.children = [];
        this._text = String(value);
    }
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

const frames = [];
globalThis.requestAnimationFrame = fn => { frames.push(fn); return frames.length; };
function drain() {
    let guard = 0;
    while (frames.length && guard++ < 100000) frames.shift()();
}

// --- the transcript -------------------------------------------------------

const TRANSCRIPT = [];
for (let i = 0; i < LINES; i++) {
    if (i % 17 === 0) TRANSCRIPT.push({level: "stage", text: "STEP something " + i});
    else if (i % 23 === 0) TRANSCRIPT.push({level: "ok", text: "done " + i});
    else TRANSCRIPT.push({level: "info", text: "FS#" + i + " write off=" + (i * 65536) + " len=65536"});
}

// --- renderer 1: upstream's single <pre> ---------------------------------

function benchPre() {
    counts.text = counts.style = counts.create = counts.append = 0;
    const pre = new Node("pre");
    const rows = [];
    const started = process.hrtime.bigint();
    for (const entry of TRANSCRIPT) {
        rows.push(entry.text);
        while (rows.length > 34) rows.shift();
        pre.textContent = rows.join("\n");
    }
    const us = Number(process.hrtime.bigint() - started) / 1000;
    return {us, counts: {...counts}};
}

// --- renderer 2: the panel's row pool ------------------------------------
//
// This deliberately loads the real module so the measurement tracks the code
// that ships, not a copy of it.

function flatten(file) {
    let text = readFileSync(path.join(USERLAND, file), "utf8");
    text = text.replace(/^import\s+.*?;\s*$/gm, "");
    text = text.replace(/^export\s*\{[^}]*\}\s*from\s*.*?;\s*$/gm, "");
    text = text.replace(/^export\s*\{[^}]*\}\s*;?\s*$/gm, "");
    text = text.replace(/^export\s+default\s+/gm, "const __default = ");
    text = text.replace(/^export\s+(async\s+function|function|const|let|var|class)\b/gm, "$1");
    return text;
}

const source = [
    flatten("lib/log-levels.mjs"),
    flatten("lib/log.mjs"),
    flatten("lib/ui.mjs"),
    "installLog();"
].join("\n");
const api = new Function("globalThis", source +
    "\nreturn {installLog, addSink, installAutoloaderUI};")(globalThis);

async function benchPool() {
    counts.text = counts.style = counts.create = counts.append = 0;
    const ui = api.installAutoloaderUI();
    const started = process.hrtime.bigint();
    for (const entry of TRANSCRIPT) {
        ui.handle({level: entry.level, kind: "line", text: entry.text, percent: null, label: null});
    }
    // The panel paints once per frame; draining is part of its cost.
    drain();
    ui.flush();
    const us = Number(process.hrtime.bigint() - started) / 1000;
    return {us, counts: {...counts}};
}

// --- renderer 3: a row element per line ----------------------------------

function benchPerLine() {
    counts.text = counts.style = counts.create = counts.append = 0;
    const root = new Node("div");
    const started = process.hrtime.bigint();
    for (const entry of TRANSCRIPT) {
        const row = new Node("div");
        const when = new Node("span");
        when.textContent = "00:00:00";
        const what = new Node("span");
        what.textContent = entry.text;
        what.style.color = "#d4d4d8";
        row.append(when, what);
        root.appendChild(row);
        if (root.children.length > 34) root.children.shift();
    }
    const us = Number(process.hrtime.bigint() - started) / 1000;
    return {us, counts: {...counts}};
}

// --- report ---------------------------------------------------------------

const results = [
    ["pre (upstream)", benchPre()],
    ["pool (this panel)", await benchPool()],
    ["row per line", benchPerLine()]
];

console.log(`${LINES} lines\n`);
console.log("renderer             total ms   us/line   dom writes   created");
for (const [name, result] of results) {
    const writes = result.counts.text + result.counts.style;
    console.log(
        name.padEnd(20) +
        (result.us / 1000).toFixed(2).padStart(9) +
        (result.us / LINES).toFixed(1).padStart(10) +
        String(writes).padStart(13) +
        String(result.counts.create).padStart(10)
    );
}

const pre = results[0][1].us;
const pool = results[1][1].us;
console.log();
console.log(`pool vs pre: ${(pool / pre).toFixed(2)}x`);
if (pool / pre > 3) {
    console.log("FAIL: the panel costs more than 3x the reference renderer");
    process.exitCode = 1;
} else {
    console.log("ok: within 3x of the reference renderer");
}
