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
    "Installing…": 76,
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
        position: "fixed", inset: "0", zIndex: "2147483647",
        display: "grid", placeItems: "center",
        background: "radial-gradient(760px 360px at 50% -8%, " +
            "rgba(225,29,72,.18), transparent 70%), " + COLORS.bg,
        color: COLORS.txt, boxSizing: "border-box", padding: "16px",
        // The console ships a single font family (see Font.Nin_Ounce_NVN2 in
        // the system romfs); there is no Consolas or Liberation Mono.
        font: "15px/1.5 " + UI_FONT
    });

    const wrap = el(document, "div", {
        width: "min(94vw, 1100px)", height: "88vh",
        display: "grid", gridTemplateRows: "1fr auto", gap: "16px",
        boxSizing: "border-box"
    });

    const card = el(document, "section", {
        background: COLORS.card, border: "1px solid " + COLORS.line,
        borderRadius: "16px", boxSizing: "border-box",
        display: "flex", flexDirection: "column",
        minHeight: "0", overflow: "hidden"
    });
    const term = el(document, "div", {
        flex: "1", minHeight: "0", overflowY: "auto",
        padding: "18px 20px", background: "rgba(0,0,0,.72)",
        font: "14px/1.68 " + UI_FONT
    });

    const prog = el(document, "section", {
        background: COLORS.card, border: "1px solid " + COLORS.line,
        borderRadius: "16px", padding: "18px 22px", boxSizing: "border-box",
        display: "grid", gap: "12px"
    });
    const top = el(document, "div", {
        display: "flex", justifyContent: "space-between", alignItems: "center",
        fontSize: "15px"
    });
    const label = el(document, "strong", null, "Autoloader");
    const pct = el(document, "span", {
        font: "13px/1 " + UI_FONT, color: COLORS.muted
    }, "0%");
    top.append(label, pct);
    const track = el(document, "div", {
        height: "14px", borderRadius: "99px", background: "#27272a",
        overflow: "hidden"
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
        const row = el(document, "div", {
            display: "flex", gap: "12px", wordBreak: "break-all"
        });
        row.append(el(document, "span", {
            color: COLORS.dim, userSelect: "none", flexShrink: "0"
        }, new Date().toTimeString().slice(0, 8)));
        row.append(el(document, "span", {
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
        if (parsed.level === "debug") return false;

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
