#!/usr/bin/env node
// CLI wrapper around payload-codec.cjs.
//
// usage: node compress.cjs <input.js> [output.txt] [--max=N] [--no-minify]
//
// The codec itself lives in payload-codec.cjs so the ESP32, Linux and NRO
// entries all ship byte-identical lines. This file only reads a file, calls
// it, and writes the payload out.

const fs = require("fs");
const codec = require("./payload-codec.cjs");

const args = process.argv.slice(2).filter(a => !a.startsWith("--"));
const INPUT = args[0];
const OUTPUT = args[1] || "payload.txt";
const NO_MINIFY = process.argv.includes("--no-minify");

(async () => {
    if (!INPUT) {
        console.error("usage: node compress.cjs <input.js> [output.txt] [--no-minify]");
        process.exit(2);
    }
    const source = fs.readFileSync(INPUT, "utf8");
    const { lines, stats } = await codec.compress(source, { minify: !NO_MINIFY });

    fs.writeFileSync(OUTPUT, lines.map(line => line + "\n").join(""), "ascii");

    console.log(`minify ${stats.source} -> deflate ${stats.deflate} -> b25 ${stats.data} | armor ${stats.armor}`);
    console.log(`${OUTPUT}: ${lines.length} lines, longest ${stats.longest}`);
})().catch(error => {
    console.error(error.message || error);
    process.exit(1);
});
