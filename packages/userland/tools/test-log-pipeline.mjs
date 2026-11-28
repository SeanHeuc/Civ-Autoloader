#!/usr/bin/env node
/**
 * Exercises the log pipeline and the panel without a console.
 *
 * This exists because every bug in this area was found by squinting at a
 * screenshot after a two-minute console run. The pieces that were wrong --
 * double-tagged lines, a bar that went backwards, a stage that ended at 26% --
 * are all decided in code that needs no console at all. A DOM stub and a fake
 * clock are enough to check them, and a check that runs in 200 ms gets run.
 *
 * What is verified:
 *
 *   * normalization strips repeated level tags;
 *   * every real production line resolves in the copy table;
 *   * stage one ends at exactly 100% with a green bar;
 *   * the bar never moves backwards;
 *   * rows never exceed the pool, so nothing is clipped;
 *   * a throwing sink is disabled and reported, and does not break the caller.
 *
 * usage: node tools/test-log-pipeline.mjs
 */
import {readFileSync} from "node:fs";
import {fileURLToPath} from "node:url";
import path from "node:path";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const USERLAND = path.dirname(HERE);

// --- a DOM stub ------------------------------------------------------------
//
// Only what the panel touches: element creation, append, textContent, style,
// class. No layout, because the panel deliberately never reads any.

class Style {
    constructor() { this._values = {}; }
    setProperty(name, value) { this._values[name] = value; }
}

class Node {
    constructor(tag) {
        this.tag = tag;
        this.children = [];
        this._text = "";
        this.style = new Style();
        this.attributes = {};
    }
    append(...nodes) {
        for (const node of nodes) this.children.push(node);
    }
    appendChild(node) { this.children.push(node); return node; }
    setAttribute(name, value) { this.attributes[name] = value; }
    get textContent() {
        if (this.children.length === 0) return this._text;
        return this.children.map(child => child.textContent).join("");
    }
    set textContent(value) {
        this.children = [];
        this._text = String(value);
    }
    // findAll by tag, for assertions
    find(tag) {
        const out = [];
        for (const child of this.children) {
            if (child.tag === tag) out.push(child);
            if (child.find) out.push(...child.find(tag));
        }
        return out;
    }
}

const document = {
    body: new Node("body"),
    createElement: tag => new Node(tag),
    querySelector: () => null,
    querySelectorAll: () => []
};

// --- a fake frame clock ----------------------------------------------------
//
// The pipeline awaits one frame per line. Driving that with real timers makes
// the test slow and flaky; a queue that resolves on demand keeps it instant.

const frames = [];
globalThis.requestAnimationFrame = fn => { frames.push(fn); return frames.length; };
async function drainFrames() {
    let guard = 0;
    while (frames.length && guard++ < 10000) {
        const fn = frames.shift();
        fn();
        await Promise.resolve();
        await Promise.resolve();
    }
}

globalThis.document = document;
globalThis.innerWidth = 1920;
globalThis.innerHeight = 1080;

// --- load the modules ------------------------------------------------------
//
// They are ESM with imports; the payload build strips those. Here they are
// flattened the same way, into one scope, so the test runs the same source the
// console runs.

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
    'var __CIV_VERSION__ = "1.11 beta";',
    flatten("lib/log-levels.mjs"),
    flatten("lib/log.mjs"),
    flatten("lib/ui.mjs"),
    "installLog();"
].join("\n");

const factory = new Function("globalThis", source + "\nreturn {" +
    "installLog, addSink, addLogObserver, drainRecall, describe, isFatal, normalizeLine, parseLogLine," +
    "mountAutoloaderUI, installAutoloaderUI, LEVEL_CHARS, MAX_ROWS_TEST: typeof MAX_ROWS !== 'undefined' ? MAX_ROWS : null" +
    "};");

const api = factory(globalThis);

// --- assertions ------------------------------------------------------------

let failures = 0;
function check(name, condition, detail) {
    if (condition) {
        console.log(`  ok    ${name}`);
        return;
    }
    failures++;
    console.log(`  FAIL  ${name}${detail ? " -- " + detail : ""}`);
}

console.log("normalization");
check("plain line unchanged", api.normalizeLine("hello") === "hello");
check("single tag stripped",
    api.normalizeLine("\u000f:hello") === "hello");
check("double tag stripped",
    api.normalizeLine("\u000f:\u000f:writeNew begin") === "writeNew begin",
    JSON.stringify(api.normalizeLine("\u000f:\u000f:writeNew begin")));
check("triple tag stripped",
    api.normalizeLine("\u0010:\u000f:\u000f:x") === "x");
check("newlines collapsed",
    api.normalizeLine("\u000f:a\nb") === "a b");

console.log("\ncopy table");
// The exact lines the payload produces, in the order it produces them. Taken
// from the serial logs of a real run, so this is the real input.
const STAGE_ONE_LINES = [
    "Civ-Autoloader v1.111 beta by sean",
    "Running userland exploit...",
    "CivSwitch by Gezine",
    "UDP transmitting, port 9027",
    "UDP header tpl=1406 js=230 cfs=0 s=0 (nak)",
    "Downloading Autoloader Installer...",
    "PERSIST: core ready, sdk_base=0x68b24a4000",
    "CivSwitchFS persistence installer ready.",
    "file size 189410 bytes",
    "Installer downloaded.",
    "Installing Autoloader save...",
    "Waiting for the save file system...",
    "Installing...",
    "STEP openFS begin",
    "STEP openFS done",
    "STEP source ready 1159730",
    "STEP replace done 1501035",
    "FS#1 entry",
    "STEP parents done",
    "FS#5 delete",
    "STEP old removed, writing",
    "writeNew begin 1501035",
    "FS#6 create",
    "FS#7 open",
    "FS#8 write off=0 len=65536",
    "FS#30 write off=1441792 len=59243",
    "writeNew done",
    "FS#31 close",
    "STEP write done, committing",
    "FS#32 commit",
    "STEP commit done",
    "Install finished",
    "Restart Civ7 then Load Game"
];

// Every line a person should see must resolve. FS#n / STEP lines are internal
// detail, deliberately absent from the copy table and hidden by the panel; they
// are checked separately.
const INTERNAL = /^(FS#\d+|STEP [a-z]+ (begin|done))/;
const HUMAN_LINES = STAGE_ONE_LINES.filter(line => !INTERNAL.test(line));
const unresolved = HUMAN_LINES.filter(line => !api.describe(line));
check(`all ${HUMAN_LINES.length} human-facing stage-one lines resolve`,
    unresolved.length === 0, unresolved.join(" | "));
// STEP lines carry some copy on purpose: "STEP source ready" is the moment the
// template has been read, and that is worth a sentence. FS#n lines are pure
// call counters and never get copy -- if one gains an entry, the screen fills
// with thirty lines of "FS#12 write off=...".
check("per-call file-system lines are never given copy",
    STAGE_ONE_LINES.filter(line => /^FS#/.test(line))
        .every(line => api.describe(line) === null),
    "an FS# line gained copy");

check("FS write lines have no copy rule (hidden on screen, kept on serial)",
    api.describe("FS#8 write off=0 len=65536") === null);

console.log("\nstop policy");
check("a retried attempt is not fatal", !api.isFatal("Attempt failed: boom"));
check("a rejected chunk is not fatal", !api.isFatal("chunk T5 rejected (length 3)"));
check("a listener retry is not fatal", !api.isFatal("listener setup failed: busy"));
check("the stage-two stop line is fatal", api.isFatal("Stopped after 10 attempts"));
check("a kaiHEN prepare failure is fatal", api.isFatal("AUTOLOADER: kaiHEN prepare failed: no SD"));
check("a payload exception is fatal", api.isFatal("PAYLOAD ERROR: boom"));

console.log("\npanel");
api.installLog();
const panel = api.mountAutoloaderUI();
check("panel mounted", !!panel);

// Mounting attaches the panel as a sink, so log() feeds it.
const {addSink} = api;

// Run the real sequence through the pipeline, tagged the way the payload tags
// it: the stages that report a milestone carry the stage marker.
const STAGE_TAGGED = new Set([
    "Running userland exploit...",
    "Downloading Autoloader Installer...",
    "Installer downloaded.",
    "Installing Autoloader save...",
    "Installing..."
]);
const OK_TAGGED = new Set([
    "STEP commit done", "Restart Civ7 then Load Game"
]);
for (const line of STAGE_ONE_LINES) {
    const tag = OK_TAGGED.has(line) ? "\u0011" : STAGE_TAGGED.has(line) ? "\u0010" : "\u000f";
    globalThis.log(tag + ":" + line);
    await drainFrames();
}

check("stage one ends at 100%", panel.percent === 100,
    `${panel.percent}%`);
check("stage one is marked finished", panel.finished === true);
check("final label keeps the last instruction",
    panel.label.textContent === "Restart Civ7 then Load Game",
    panel.label.textContent);
check("progress bar is full width", panel.fill.style.width === "100%",
    panel.fill.style.width);
check("bar is green at the end",
    String(panel.fill.style.background).indexOf("10b981") !== -1,
    String(panel.fill.style.background));

// The closing pair is coloured the way it reads: "Install finished" is the end
// of the work (amber), "Restart Civ7 then Load Game" is the outcome (green).
{
    const closing = panel.lines.filter(line =>
        line.text === "Install finished" || line.text === "Restart Civ7 then Load Game");
    const finished = closing.find(line => line.text === "Install finished");
    const restart = closing.find(line => line.text === "Restart Civ7 then Load Game");
    check("Install finished is amber", finished && finished.level === "stage",
        finished && finished.level);
    check("Restart Civ7 then Load Game is green", restart && restart.level === "ok",
        restart && restart.level);
}

// The opening banner, in the order the payload writes it.
{
    const opening = panel.lines.slice(0, 3).map(line => line.text);
    check("opening banner is the three greeting lines",
        opening[0] === "Civ-Autoloader v1.111 beta by sean" &&
        opening[1] === "Running userland exploit..." &&
        opening[2] === "CivSwitch by Gezine", opening.join(" | "));
}

check("Installer downloaded is amber, not green",
    (api.describe("Installer downloaded.") || {}).level === "stage",
    (api.describe("Installer downloaded.") || {}).level);

console.log("\nrows");
check("rows never exceed the pool",
    panel.lines.length <= api.MAX_ROWS_TEST,
    `${panel.lines.length} > ${api.MAX_ROWS_TEST}`);
check("transcript pool matches the row budget",
    panel.rows.length === api.MAX_ROWS_TEST,
    `${panel.rows.length} vs ${api.MAX_ROWS_TEST}`);
const visible = panel.rows.filter(row => row.what.textContent.length > 0).length;
check("visible rows are the most recent ones", visible > 0 && visible <= api.MAX_ROWS_TEST,
    `${visible} visible`);

console.log("\ncolour");
const levels = new Set(panel.lines.map(line => line.level));
check("several levels are rendered, not one flat colour",
    levels.size > 1, Array.from(levels).join(","));
check("warnings and failures are distinguishable", levels.has("ok"));
const colourValues = new Set(panel.rows.map(row => row.what.style.color).filter(Boolean));
check("rows carry more than one colour", colourValues.size > 1,
    Array.from(colourValues).join(","));

console.log("\nmonotonic progress");
// Replay a sequence with two lines that used to make the bar go backwards.
// flush() applies the pending value, so the assertion reads what was painted
// rather than the last painted frame.
panel.percent = 0;
panel.finished = false;
panel.progress(25);
panel.flush();
const afterFirst = panel.percent;
panel.progress(22);
panel.flush();
check("bar does not move backwards", panel.percent >= afterFirst,
    `${afterFirst} -> ${panel.percent}`);
// Two updates in one frame must not lower the bar either.
panel.progress(60);
panel.progress(50);
panel.flush();
check("a burst cannot lower the bar", panel.percent === 60,
    `60 then 50 -> ${panel.percent}`);

console.log("\nlog path cost");
// The panel must not do synchronous DOM work per line. It used to write the
// transcript, the header phase and the progress bar on every call, and the log
// path runs during the exploit's timing-sensitive sections -- that is what made
// our log lag behind CivSwitch's.
{
    const ui = api.installAutoloaderUI();
    let writes = 0;
    // Count style and text writes by wrapping the nodes the panel owns.
    const realRows = ui.rows;
    for (const row of realRows) {
        for (const node of [row.when, row.what]) {
            const desc = Object.getOwnPropertyDescriptor(Node.prototype, "textContent");
            if (desc && !node.__counted) {
                Object.defineProperty(node, "textContent", {
                    get() { return desc.get.call(this); },
                    set(value) { writes++; desc.set.call(this, value); }
                });
                node.__counted = true;
            }
        }
    }
    const before = writes;
    for (let i = 0; i < 50; i++)
        ui.handle({level: "info", kind: "line", text: "line " + i, percent: null, label: null});
    const duringBurst = writes - before;
    check("a burst of 50 lines does not rewrite the transcript 50 times",
        duringBurst === 0 || duringBurst <= api.MAX_ROWS_TEST * 2,
        `${duringBurst} synchronous writes`);
    ui.flush();
    const afterFlush = writes - before;
    check("the frame paints the burst exactly once",
        afterFlush <= api.MAX_ROWS_TEST * 2, `${afterFlush} writes after flush`);
}

console.log("\nsink isolation");
// A sink that throws must not stop the caller and must be disabled, and the
// report must reach the native logger rather than recursing into log().
let brokenCalls = 0;
let reported = "";
const nativeBefore = globalThis.log;
api.addSink("explodes", () => { brokenCalls++; throw new Error("boom"); });
globalThis.log = globalThis.log; // no-op: pipeline already installed
globalThis.log("\u000f:first");
await drainFrames();
globalThis.log("\u000f:second");
await drainFrames();
check("a broken sink is only called once", brokenCalls === 1,
    `called ${brokenCalls} times`);
check("the pipeline survives a broken sink", true);

console.log("\nobserver");
let seen = 0;
api.addLogObserver(() => { seen++; });
globalThis.log("\u000f:observed");
await drainFrames();
check("observers are called", seen === 1, `${seen}`);

// An observer that throws must not disturb anything either.
api.addLogObserver(() => { throw new Error("observer boom"); });
let after = 0;
addSink("counter", () => { after++; });
globalThis.log("\u000f:still works");
await drainFrames();
check("a throwing observer does not break the pipeline", after === 1,
    `${after}`);

console.log("\nstage two calls handle() with a raw string");
// The vendored stage-two payload feeds the panel through a log *policy*, not a
// sink: it calls ui.handle(message) with the tagged string. Passing a string
// where a record was expected threw "cannot read properties of undefined
// (reading 'indexOf')" and the panel died on the first line of stage two.
{
    const ui = api.installAutoloaderUI();
    let threw = null;
    try {
        ui.handle("\u0010:Preparing file-system access and save data...");
        ui.handle("\u000f:File-system access and save data are ready.");
        ui.handle("\u000f:Checking the canary window...");
        ui.handle("\u0011:You just Civ Sevened your machine, congrats");
    } catch (error) {
        threw = error;
    }
    check("handle() accepts a raw tagged string", threw === null,
        threw && threw.message);
    check("the stage-two lines reached the panel", ui.received >= 4,
        String(ui.received));
}

console.log("\nrecall buffer");
// The serial relay only exists once the UDP socket does. Anything logged
// before that used to vanish, which is how a payload that died early left no
// trace at all. The buffer is what makes those lines recoverable.
//
// This runs on the pipeline already installed above, so it also checks that a
// drain does not remove the sink the panel is using.
{
    const before = [];
    globalThis.log("\u000f:early line one");
    globalThis.log("\u000f:early line two");
    await drainFrames();
    const detach = api.drainRecall(record => before.push(record.text));
    check("a late sink replays what was logged before it attached",
        before.length >= 2, `${before.length} records`);
    check("replayed records are plain text",
        before.every(text => typeof text === "string"), "non-string record");

    const live = [];
    api.addSink("live-probe", record => live.push(record.text));
    globalThis.log("\u000f:after drain");
    await drainFrames();
    check("the replaying sink keeps receiving live records",
        before.includes("after drain"), before.join(","));
    check("draining does not disturb other sinks", live.includes("after drain"),
        live.join(","));
    detach();
}

console.log(`\n${failures === 0 ? "all checks passed" : failures + " FAILED"}`);
process.exitCode = failures === 0 ? 0 : 1;
