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

// The one family the console actually ships. Consolas, Liberation Mono,
// ui-monospace and -apple-system are all absent there, so they only ever fell
// back to the WebKit default; one name keeps it predictable and saves the
// fallback walk.
const UI_FONT = '"nintendo_udsg-r_std", "nintendo_udsg-db_std", sans-serif';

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
const MILESTONE_PERCENT = {
    "UDP transmitting, port 9027": 20,
    "Installer downloaded.": 60,
    "Installing Autoloader save...": 76,
    "Install finished": 96,
    "Restart Civ7 then Load Game": 100,
    "AUTOLOADER: BUILD:": 4,
    "Preparing file-system access and save data...": 10,
    "File-system access and save data are ready.": 18,
    "Checking the canary window...": 26,
    "Installing the memory alias...": 38,
    "MEMORY ALIAS INSTALLED": 48,
    "Preparing memory search...": 56,
    "Verifying the memory address...": 66,
    "MEMORY ADDRESS VERIFIED": 72,
    "Checking access to user storage...": 84,
    "USER STORAGE ACCESS VERIFIED": 88,
    "You just Civ Sevened your machine, congrats": 90,
    "HEN: boot sequence complete": 98,
    "AUTOLOADER: kaiHEN installation complete. You can close Civ7 now.": 100
};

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
    const bar = el(document, "div", {
        position: "absolute", top: "0", left: "0", width: "100%",
        height: HDR + "px", padding: "13px 20px",
        boxSizing: "border-box", borderBottom: "1px solid " + COLORS.line,
        background: "rgba(0,0,0,.32)", color: COLORS.txt,
        font: "600 14px/1.2 " + UI_FONT, letterSpacing: ".2px"
    }, "Civ-Autoloader v1.0");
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
    const label = el(document, "strong", {
        position: "absolute", top: "0", left: "0"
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
    card.append(term);
    wrap.append(card, prog);
    root.append(wrap);
    document.body.appendChild(root);

    const state = {
        root, term, fill, label, pct,
        percent: 0,
        finished: false,
        lines: 0
    };

    function trim() {
        while (state.term.childElementCount > 40)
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
        const row = el(document, "div", {
            marginBottom: "3px", wordBreak: "break-all"
        });
        row.append(el(document, "span", {
            display: "inline-block", width: "76px",
            color: COLORS.dim, userSelect: "none"
        }, new Date().toTimeString().slice(0, 8)));
        row.append(el(document, "span", {
            display: "inline-block", verticalAlign: "top",
            maxWidth: "1580px",
            color: COLORS[level] || COLORS.info,
            fontWeight: level === "stage" || level === "ok" || level === "err"
                ? "500" : "400"
        }, text));
        state.term.append(row);
        trim();
        state.term.scrollTop = state.term.scrollHeight;
        state.lines++;
    };

    state.finish = function (ok, text) {
        if (state.finished) return;
        state.finished = true;
        state.fill.style.width = "100%";
        state.pct.textContent = "100%";
        state.fill.style.background = ok
            ? "linear-gradient(90deg, #10b981, #2dd4bf)"
            : "linear-gradient(90deg, #e11d48, #fb7185)";
        state.progress(100, ok ? "Finished" : "Failed");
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
        // Consume debug lines: returning false would hand them to the native
        // logger, which renders the raw control character as a box.
        if (parsed.level === "debug") return true;

        state.line(parsed.level, parsed.text);
        const milestone = MILESTONE_PERCENT[parsed.text];
        if (typeof milestone === "number") state.progress(milestone, parsed.text);
        if (parsed.level === "err") state.finish(false, null);
        if (milestone === 100) state.finish(true, null);
        return true;
    };

    globalThis[UI_KEY] = state;
    return state;
}
