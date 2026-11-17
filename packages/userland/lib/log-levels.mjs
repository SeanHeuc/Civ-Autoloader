// The log-level protocol shared by every Civ-Autoloader stage.
//
// Two consumers:
//   * the Civ-Autoloader UI (packages/userland/lib/ui.mjs), which colours and
//     filters on the level;
//   * the untouched upstream panels, which must keep working unchanged.
//
// That second constraint decides the format. The level is encoded as a single
// C0 control character, never as visible text, so a plain <pre> or the
// upstream logger renders nothing where the tag is:
//
//   \u000e  debug     \u000f  info      \u0010  stage
//   \u0011  ok        \u0012  err       \u001f  progress
//
// Each line is "<control>:<text>"; the progress line is
// "<control>:<percent>:<label>".
//
// Editing a payload by hand? Every producer uses the helpers below, so the
// encoding lives in exactly one place.

export const LEVEL_CHARS = {
    debug: "\u000e",
    info: "\u000f",
    stage: "\u0010",
    ok: "\u0011",
    err: "\u0012"
};

export const PROGRESS_CHAR = "\u001f";

export const LEVELS = Object.keys(LEVEL_CHARS);

const CHAR_LEVELS = {};
for (const level of LEVELS) CHAR_LEVELS[LEVEL_CHARS[level]] = level;

export function logLine(level, text) {
    const char = LEVEL_CHARS[level];
    if (!char) throw new Error("unknown log level: " + level);
    return char + ":" + text;
}

export function progressLine(percent, label) {
    const clamped = Math.max(0, Math.min(100, percent));
    return PROGRESS_CHAR + ":" + clamped + ":" + (label || "");
}

/// Splits a tagged message. Returns null for anything untagged, which the UI
/// treats as developer detail and drops.
export function parseLogLine(message) {
    if (typeof message !== "string" || message.length < 2) return null;
    const level = CHAR_LEVELS[message[0]];
    if (level && message[1] === ":")
        return {kind: "line", level, text: message.slice(2)};
    if (message[0] === PROGRESS_CHAR && message[1] === ":") {
        const rest = message.slice(2);
        const colon = rest.indexOf(":");
        if (colon < 0) return null;
        const percent = Number(rest.slice(0, colon));
        if (!Number.isFinite(percent)) return null;
        return {kind: "progress", percent, label: rest.slice(colon + 1) || null};
    }
    return null;
}

/// Strips the tag, for a renderer that shows raw text.
export function stripLogTags(message) {
    const parsed = parseLogLine(message);
    if (!parsed) return message;
    return parsed.kind === "line" ? parsed.text
        : (parsed.label || String(parsed.percent) + "%");
}
