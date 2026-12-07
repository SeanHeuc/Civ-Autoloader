#!/usr/bin/env node
// Build the autoloader save for Civ-Autoloader-S2.nro.
//
// The NRO only copies this file into Civ VII's save data. Building it here
// keeps the save codec in one place: the pristine template plus the same
// standalone stage the ESP32 installer writes, run through save-codec.js with
// the same flags (hideTriggerText: true, triggerTiming: false).
//
//   node packages/installer/tools/make_save.mjs \
//     --cfs third_party/CivSwitchFS \
//     --out packages/installer/switch2/data/autoloader-save.bin
//
//   --stage <file>   override the standalone stage (the S2 manual-payload save
//                    uses packages/installer/switch2/stage/manual-stage.js)
//
// Do not pass persist-bootstrap.js here. That file is the installer the ESP32
// and S1 stream into a running game; it only defines the installer and never
// executes the stage. The save itself must contain standalone.js, which is what
// the installer writes into the save after replacing the trigger.
import fs from "node:fs";
import path from "node:path";

function arg(name, fallback) {
    const at = process.argv.indexOf("--" + name);
    return at >= 0 && process.argv[at + 1] ? process.argv[at + 1] : fallback;
}

const root = path.resolve(path.dirname(new URL(import.meta.url).pathname), "../../..");
const cfs = path.resolve(arg("cfs", path.join(root, "third_party/CivSwitchFS")));
const out = path.resolve(arg("out", path.join(root, "packages/installer/switch2/data/autoloader-save.bin")));

globalThis.window = globalThis;
const codecSource = fs.readFileSync(path.join(cfs, "persist/save-codec.js"), "utf8");
// The codec is a plain IIFE assigning window.__cfsSaveCodec; no DOM needed.
new Function(codecSource)();

const codec = globalThis.__cfsSaveCodec;
if (!codec || typeof codec.replace !== "function") {
    throw new Error("save-codec.js did not install window.__cfsSaveCodec");
}

const template = fs.readFileSync(path.join(cfs, "dist/persist/save-template.bin"));
const stagePath = path.resolve(arg("stage", path.join(cfs, "dist/persist/standalone.js")));
const stage = fs.readFileSync(stagePath, "utf8");
const save = codec.replace(template, stage, false, true);

fs.mkdirSync(path.dirname(out), { recursive: true });
fs.writeFileSync(out, save);

const header = Buffer.from(save.subarray(0, 4)).toString("ascii");
console.log("wrote " + out + " (" + save.length + " bytes, header " + header + ")");
