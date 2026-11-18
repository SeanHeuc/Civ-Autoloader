// Civ-Autoloader log surface.
//
// Replaces CivSwitchFS's own panel. Nothing here maps or rewrites text: the
// payload emits a level with each line and this module only picks a colour and
// a position. What you read is exactly what was logged.
//
// The line format comes from ./log-levels.mjs; this module only renders it.
//
// Colour: info grey, stage amber, ok green, err red. Debug lines are filtered
// out before they reach the DOM unless the debug switch is on.
//
// The game runs this inside its own WebKit view: inline styles only.

import {parseLogLine} from "./log-levels.mjs";

const UI_KEY = "__CIV_AUTOLOADER_UI__";

// The console ships two faces of one family: -r_std is regular, -db_std is
// bold. Nothing else exists there (Consolas, Liberation Mono, ui-monospace and
// -apple-system all fall through to the WebKit default).
//
// Only 400 and 700 may be requested. An intermediate weight like 500 or 600
// made WebKit reach for a synthetic or missing face, and the whole line then
// rendered as empty boxes -- that is the row of tofu in the last screenshot.
const UI_FONT = '"nintendo_udsg-r_std", "nintendo_udsg-db_std", sans-serif';
const REGULAR = "400";
const BOLD = "700";

// Kept in sync with packages/firmware/esp32/ui/index.html.
const COLORS = {
    bg: "#09090b",
    card: "rgba(24,24,27,.8)",
    line: "rgba(255,255,255,.1)",
    txt: "#f4f4f5",
    muted: "#a1a1aa",
    dim: "#52525b",
    debug: "#71717a",
    info: "#d4d4d8",
    stage: "#fbbf24",
    ok: "#34d399",
    err: "#fb7185"
};

// A few milestones move the bar even though the payload does not compute a
// percentage. Everything else leaves the bar where it is; a step without a
// number simply does not advance it.
//
// Two stages share this surface and the bar runs straight through from one to
// the other: install ends at 28, autoload starts at 32 and finishes at 100.
// Stage one used to end at 100 itself, which made the second stage look like a
// regression instead of a continuation.
// The last line of stage one. It is green (the install worked) but the run is
// not over: the user must restart the game and load the save. Treating it as a
// finish would paint a green 100% bar for 28% of the job, and treating it as a
// normal line leaves the panel reading "working" while it waits.
const STAGE_ONE_DONE = "Restart Civ7 then Load Game";

const MILESTONE_PERCENT = {
    "UDP transmitting, port 9027": 8,
    "Installer downloaded.": 20,
    "Opening the save file system...": 21,
    "Waiting for the save file system...": 22,
    "Verifying save template...": 22,
    "Writing the autoloader save...": 23,
    "Committing the save...": 24,
    "Installing Autoloader save...": 25,
    "Install finished": 26,
    "Restart Civ7 then Load Game": 28,
    "AUTOLOADER: starting the FS bridge": 32,
    "AUTOLOADER: BUILD:": 34,
    "Preparing file-system access and save data...": 38,
    "File-system access and save data are ready.": 44,
    "Checking the canary window...": 50,
    "Installing the memory alias...": 58,
    "MEMORY ALIAS INSTALLED": 64,
    "Preparing memory search...": 68,
    "Verifying the memory address...": 74,
    "MEMORY ADDRESS VERIFIED": 78,
    "Checking access to user storage...": 82,
    "USER STORAGE ACCESS VERIFIED": 85,
    "You just Civ Sevened your machine, congrats": 88,
    "HEN: boot sequence complete": 96,
    "AUTOLOADER: kaiHEN installation complete. You can close Civ7 now.": 100
};

// The console's clock is UTC; the user's is not. udp_loader.js asks the game's
// time service for the offset, which has to happen there because it needs a ROP
// call. The sign convention of that reply is not documented, so it is resolved
// here once: a plausible zone is a whole number of quarter hours within +/-14 h.
// Anything else is ignored and the clock stays UTC, labelled as such, rather
// than showing a time that is confidently wrong.
let clockOffsetMinutes = null;

function resolveClockOffset() {
    if (clockOffsetMinutes !== null) return clockOffsetMinutes;
    clockOffsetMinutes = 0;
    const raw = Number(globalThis.__AUTOLOADER_TZ_OFFSET);
    if (Number.isFinite(raw) && raw !== 0) {
        const minutes = raw;                       // seconds/minutes already
        const quarters = minutes / 15;
        if (Math.abs(minutes) <= 14 * 60 &&
            Math.abs(quarters - Math.round(quarters)) < 0.01)
            clockOffsetMinutes = Math.round(minutes);
    }
    return clockOffsetMinutes;
}

function localClock() {
    const offset = resolveClockOffset();
    const now = new Date(Date.now() + offset * 60000);
    const pad = value => (value < 10 ? "0" : "") + value;
    return pad(now.getUTCHours()) + ":" +
           pad(now.getUTCMinutes()) + ":" +
           pad(now.getUTCSeconds()) +
           (offset === 0 ? "Z" : "");
}

function el(document, tag, style, text) {
    const node = document.createElement(tag);
    if (style) Object.assign(node.style, style);
    if (text != null) node.textContent = text;
    return node;
}

export function installAutoloaderUI() {
    const document = globalThis.document;
    if (!document || !document.body) return null;
    const existing = globalThis[UI_KEY];
    if (existing) return existing;

    // Drop whatever the game had on screen so only this surface shows.
    for (const selector of ['[aria-label="CivSwitchFS logs"]',
                             '[aria-label="CivSwitchFS status"]']) {
        document.querySelectorAll(selector).forEach(node => node.remove());
    }
    const nativePre = document.querySelector("pre");
    if (nativePre) nativePre.style.display = "none";

    const root = el(document, "div", {
        position: "fixed", top: "0", left: "0", right: "0", bottom: "0",
        zIndex: "2147483647",
        background: COLORS.bg, color: COLORS.txt,
        boxSizing: "border-box", overflow: "hidden",
        // The console ships a single font family (see Font.Nin_Ounce_NVN2 in
        // the system romfs); there is no Consolas or Liberation Mono.
        font: "15px/1.5 " + UI_FONT
    });

    // Absolute positioning and explicit pixel sizes. This WebKit predates
    // dependable flexbox gap / grid / min() / vw / vh, and the first attempt
    // collapsed into a corner box because of exactly those. The viewport is a
    // fixed 1920x1080.
    const W = 1700, H = 980, HDR = 52, PROG = 96, GAP = 16;
    // Centre by arithmetic from the known viewport: no flex, no grid.
    const viewW = Number(globalThis.innerWidth) || 1920;
    const viewH = Number(globalThis.innerHeight) || 1080;
    const wrap = el(document, "div", {
        position: "absolute",
        left: Math.max(0, Math.round((viewW - W) / 2)) + "px",
        top: Math.max(0, Math.round((viewH - H) / 2)) + "px",
        width: W + "px", height: H + "px",
        boxSizing: "border-box"
    });

    const card = el(document, "section", {
        position: "absolute", top: "0", left: "0",
        width: W + "px", height: (H - PROG - GAP) + "px",
        background: COLORS.card, border: "1px solid " + COLORS.line,
        borderRadius: "16px", boxSizing: "border-box", overflow: "hidden"
    });
    // Title on the left, current phase on the right, one rule between them.
    // The phase used to sit at a fixed 240px, so it collided with the title as
    // soon as the title changed length, and the two read as one run-on string.
    // Anchoring the phase to the right edge keeps them apart at any length.
    const bar = el(document, "div", {
        position: "absolute", top: "0", left: "0", width: "100%",
        height: HDR + "px", boxSizing: "border-box",
        borderBottom: "1px solid " + COLORS.line,
        background: "rgba(0,0,0,.32)", color: COLORS.txt,
        font: "13px/1.2 " + UI_FONT
    });
    const title = el(document, "span", {
        position: "absolute", top: "0", left: "20px", height: HDR + "px",
        lineHeight: HDR + "px", fontWeight: BOLD,
        letterSpacing: ".2px", color: COLORS.txt
    }, "Civ-Autoloader");
    const version = el(document, "span", {
        position: "absolute", top: "0", left: "152px", height: HDR + "px",
        lineHeight: HDR + "px", fontWeight: REGULAR, color: COLORS.dim
    }, "v1.0");
    // What the console is doing right now. Painted before the exploit runs, so
    // the screen is never a dark rectangle waiting for the first log line.
    const phase = el(document, "span", {
        position: "absolute", top: "0", right: "20px", height: HDR + "px",
        lineHeight: HDR + "px", maxWidth: (W - 320) + "px",
        overflow: "hidden", whiteSpace: "nowrap", textOverflow: "ellipsis",
        textAlign: "right", color: COLORS.muted, fontWeight: REGULAR
    }, "starting");
    bar.append(title, version, phase);
    const term = el(document, "div", {
        position: "absolute", top: HDR + "px", left: "0",
        width: "100%", height: (H - PROG - GAP - HDR) + "px",
        overflowY: "auto", padding: "18px 20px", boxSizing: "border-box",
        background: "rgba(0,0,0,.72)", font: "14px/1.68 " + UI_FONT
    });

    const prog = el(document, "section", {
        position: "absolute", left: "0", bottom: "0", width: W + "px",
        height: PROG + "px", background: COLORS.card,
        border: "1px solid " + COLORS.line, borderRadius: "16px",
        padding: "18px 22px", boxSizing: "border-box"
    });
    const top = el(document, "div", {
        position: "relative", height: "26px", fontSize: "15px"
    });
    const label = el(document, "span", {
        position: "absolute", top: "0", left: "0", fontWeight: BOLD
    }, "Autoloader");
    const pct = el(document, "span", {
        position: "absolute", top: "0", right: "0",
        font: "13px/1 " + UI_FONT, color: COLORS.muted
    }, "0%");
    top.append(label, pct);
    const track = el(document, "div", {
        marginTop: "10px", height: "14px", borderRadius: "7px",
        background: "#27272a", overflow: "hidden"
    });
    const fill = el(document, "div", {
        height: "100%", width: "0%", borderRadius: "99px",
        background: "linear-gradient(90deg, #e11d48, #fbbf24)",
        transition: "width .3s ease"
    });
    track.append(fill);
    prog.append(top, track);
    card.append(bar, term);
    wrap.append(card, prog);
    root.append(wrap);
    document.body.appendChild(root);

    const state = {
        root, term, fill, label, pct,
        percent: 0,
        finished: false,
        lines: 0,
        // The header's status text: what is happening right now.
        setPhase(text) { if (text) phase.textContent = text; }
    };

    function trim() {
        while (state.term.childElementCount > 60)
            state.term.removeChild(state.term.firstElementChild);
    }

    state.progress = function (percent, text) {
        if (typeof percent === "number" && Number.isFinite(percent)) {
            state.percent = Math.max(0, Math.min(100, percent));
            state.fill.style.width = state.percent + "%";
            state.pct.textContent = Math.round(state.percent) + "%";
        }
        if (text) state.label.textContent = text;
    };

    state.line = function (level, text) {
        // inline-block + margin instead of flex+gap: this WebKit honours the
        // former everywhere and the latter unevenly.
        // Absolute offsets, not inline-block: with inline-block a too-wide
        // timestamp column pushes the text onto its own line, which is why
        // every log line came out as two rows.
        const row = el(document, "div", {
            position: "relative", minHeight: "24px",
            marginBottom: "2px", wordBreak: "break-all"
        });
        row.append(el(document, "span", {
            position: "absolute", top: "0", left: "0", width: "86px",
            color: COLORS.dim, userSelect: "none"
        }, localClock()));
        row.append(el(document, "span", {
            display: "block", marginLeft: "86px",
            color: COLORS[level] || COLORS.info,
            fontWeight: level === "stage" || level === "ok" || level === "err"
                ? BOLD : REGULAR
        }, text));
        state.term.append(row);
        trim();
        state.term.scrollTop = state.term.scrollHeight;
        state.lines++;
    };

    // Stage one is complete and the console is waiting for the user. Not a
    // success (the job is half done) and not a failure -- the bar stays at 28%
    // and the header says what to do.
    state.awaitRestart = function () {
        if (state.finished) return;
        state.label.textContent = "Installed - restart Civ7 and load the game";
        state.pct.style.color = COLORS.ok;
        state.setPhase("waiting for the game to restart");
    };

    state.finish = function (ok, text) {
        if (state.finished) return;
        state.finished = true;
        // A failure keeps the bar where it stopped. Snapping it to 100% told
        // the user the run had completed, which is the opposite of what a
        // failed attempt means.
        if (ok) {
            state.percent = 100;
            state.fill.style.width = "100%";
            state.pct.textContent = "100%";
        }
        state.fill.style.background = ok
            ? "linear-gradient(90deg, #10b981, #2dd4bf)"
            : "linear-gradient(90deg, #e11d48, #fb7185)";
        state.label.textContent = ok ? "Finished" : "Failed";
        state.pct.style.color = ok ? COLORS.ok : COLORS.err;
        if (text) state.line(ok ? "ok" : "err", text);
    };

    // One raw message in; true when it was consumed.
    state.handle = function (message) {
        const parsed = parseLogLine(message);
        if (!parsed) return false;
        if (parsed.kind === "progress") {
            state.progress(parsed.percent, parsed.label);
            return true;
        }
        // Consumed, not passed back: an unhandled line goes to the native
        // renderer, which draws the control character as a box.
        if (parsed.level === "debug") return true;

        state.line(parsed.level, parsed.text);
        // "stage" is by definition a step the user is waiting for, so it is
        // also the right thing to show in the header.
        if (parsed.level === "stage") state.setPhase(parsed.text);
        const milestone = MILESTONE_PERCENT[parsed.text];
        if (typeof milestone === "number") state.progress(milestone, parsed.text);
        if (parsed.level === "err") state.finish(false, null);
        else if (parsed.text === STAGE_ONE_DONE) state.awaitRestart();
        else if (milestone === 100) state.finish(true, null);
        return true;
    };

    // The exploit runs for a couple of seconds before its first log line. Say
    // so immediately rather than leaving an empty surface.
    state.setPhase("starting");

    globalThis[UI_KEY] = state;
    return state;
}
