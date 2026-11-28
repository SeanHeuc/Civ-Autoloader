#!/usr/bin/env node
/**
 * Build the chat payload every transport delivers.
 *
 *   log-levels.mjs + log.mjs + ui.mjs   (the shared surface and its protocol)
 *   core.js                             (CivSwitch userland loader)
 *     + udp_loader.js                   (UDP :9027 receiver)
 *     -> terser -> deflateRaw -> base25 -> chat-safe <img/onerror> lines
 *
 * This is the *only* chat-payload assembler. The ESP32 build used to have a
 * second one in Python, and the two drifted: that one included log.mjs and
 * installLog(), this one did not, so a payload built here mounted a panel
 * whose addSink was undefined and which therefore never received a line.
 * make_chat_payload.py is now a wrapper that calls this file and only turns
 * its output into the C header the firmware embeds.
 *
 * The chat stage has no module loader, so the pieces are concatenated into one
 * flat script before minifying. The FS stage is bundled by esbuild instead.
 *
 * Usage:
 *   node build-payload.js [--core path] [--loader path] [--out lines.json]
 *                         [--plain] [--no-ui]
 *
 * Prints the line count. Without --out, writes the JSON array to stdout.
 */
const fs = require("fs");
const path = require("path");

const HERE = __dirname;
const PROJECT = path.resolve(HERE, "..", "..");
const USERLAND = path.join(PROJECT, "packages", "userland");
const DEFAULT_CORE = path.join(USERLAND, "civswitch", "core.js");
const DEFAULT_LOADER = path.join(PROJECT, "packages", "firmware", "esp32",
    "tools", "udp_loader.js");
const CODEC = path.join(USERLAND, "tools", "payload-codec.cjs");
const ENTRY = "        remote_js_loader();";

// lib/ modules are written as ES modules but must end up in the same scope as
// core.js here, so their import/export keywords are flattened out.
function flattenModule(file) {
    return fs.readFileSync(file, "utf8")
        .replace(/^import .*?;\s*$/gm, "")
        .replace(/export function/g, "function")
        .replace(/export const/g, "const")
        .replace(/export default/g, "const __default =");
}

/// The shared surface, in dependency order, for a scope with no module loader.
///
/// log-levels -> log -> ui, then installLog() to put the pipeline behind
/// window.log. log.mjs is not optional: ui.mjs imports addSink from it, the
/// flatten step drops the import, and a payload without it mounts a panel that
/// silently never receives a record.
/// The version and build stamp every stage reports.
///
/// version.json is the one source of truth: the chat payload, the persist
/// payload and the docs all read it from there. The build stamp comes from the
/// firmware build (CIV_BUILD_UTC), so both stages of one release say the same
/// thing.
function buildIdentity(debugUi) {
    const meta = JSON.parse(fs.readFileSync(
        path.join(USERLAND, "version.json"), "utf8"));
    const stamp = (process.env.CIV_BUILD_UTC || new Date().toISOString())
        .replace(/\.\d+Z$/, "Z");
    return "var __CIV_VERSION__ = " + JSON.stringify(meta.version) + ";\n" +
        "var __CIV_BUILD_UTC__ = " + JSON.stringify(stamp) + ";\n" +
        "var __CIV_DEBUG_UI__ = " + (debugUi === true) + ";\n";
}

function library({ui = true, debugUi = false} = {}) {
    const lib = path.join(USERLAND, "lib");
    const parts = [
        buildIdentity(debugUi),
        flattenModule(path.join(lib, "log-levels.mjs")),
        flattenModule(path.join(lib, "log.mjs")),
    ];
    if (ui) parts.push(flattenModule(path.join(lib, "ui.mjs")));
    parts.push(ui ? "installLog();" : "installLog(true);");
    return parts.join("\n");
}

function parseArgs(argv) {
    const opts = { core: DEFAULT_CORE, loader: DEFAULT_LOADER };
    const values = { "--core": "core", "--loader": "loader", "--out": "out" };
    for (let i = 0; i < argv.length; i++) {
        const arg = argv[i];
        if (values[arg]) {
            if (!argv[i + 1]) throw new Error(`Missing value for ${arg}`);
            opts[values[arg]] = argv[++i];
        } else if (arg === "--no-ui") {
            // Build without the surface at all, for isolating a hang: same
            // code, nothing touches the DOM.
            opts.ui = false;
        } else if (arg === "--plain") {
            // Leave remote_js_loader() in place: the loader opens TCP :9026.
            opts.plain = true;
        } else if (arg === "--debug-ui") {
            // Debug build: show debug lines on the panel and stop filtering
            // the overlay's address-level detail. Normal builds leave this off.
            opts.debugUi = true;
        } else if (arg === "--help" || arg === "-h") {
            opts.help = true;
        } else {
            throw new Error(`Unknown argument: ${arg}`);
        }
    }
    return opts;
}

async function build({ core, loader, plain, library: useLibrary = true, ui = true,
    debugUi = process.env.CIV_DEBUG_UI === "1" } = {}) {
    const corePath = core || DEFAULT_CORE;
    const source = fs.readFileSync(corePath, "utf8");
    let combined = source;
    if (!plain) {
        const loaderPath = loader || DEFAULT_LOADER;
        if (source.split(ENTRY).length !== 2)
            throw new Error(`Entry point ${JSON.stringify(ENTRY)} not found in ${corePath}`);
        combined = source.replace(ENTRY, fs.readFileSync(loaderPath, "utf8"));
    }
    if (useLibrary) combined = library({ui, debugUi}) + "\n" + combined;

    // The codec is shared with the ESP32 build: same lines, same decoder.
    const codec = require(CODEC);
    const { lines, stats } = await codec.compress(combined);
    for (const line of lines) {
        if (line.length + 1 > codec.MAX)
            throw new Error(`Chat line is ${line.length + 1} bytes (limit ${codec.MAX})`);
    }
    return { lines, stats };
}

async function main(argv = process.argv.slice(2)) {
    const opts = parseArgs(argv);
    if (opts.help) {
        console.log("Usage: node build-payload.js [--core path] [--loader path] " +
            "[--out lines.json] [--plain] [--no-ui] [--debug-ui]");
        return 0;
    }
    const { lines, stats } = await build(opts);
    const json = JSON.stringify(lines);
    if (opts.out) {
        fs.writeFileSync(opts.out, json);
        console.error(`chat payload: ${lines.length} lines (${stats.decoderChunks} decoder + ` +
            `${stats.dataChunks} payload + finale) -> ${opts.out}`);
    } else {
        process.stdout.write(json);
    }
    return 0;
}

if (require.main === module) {
    main().then(code => { process.exitCode = code; }).catch(error => {
        console.error(`Error: ${error.message || error}`);
        process.exitCode = 1;
    });
}

module.exports = { build, library, flattenModule };
