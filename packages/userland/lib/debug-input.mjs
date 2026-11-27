// R1 debug input, shared by both stages.
//
// The game's WebKit has no usable Gamepad API: navigator.getGamepads() returns
// zero pads. The shell reports R1 as navigate-input "nav-shell-next"
// (InputNavigationAction.SHELL_NEXT = 64, InputKeys.PAD_RSHOULDER = 134).
// L1 is "nav-shell-previous" (SHELL_PREVIOUS = 128); it is not used here.
//
// The probe that established this lives in tools/input-probe2.js; see
// docs/divergence.md. No action name is guessed.

const DEBUG_INPUT = "nav-shell-next";

export function isDebugInputEvent(event) {
    const detail = event && event.detail;
    if (!detail || detail.name !== DEBUG_INPUT) return false;
    const status = detail.status;
    return status === 0 || status === 3 ||
        String(status).toLowerCase() === "start" ||
        String(status).toLowerCase() === "hold";
}

/// Attach the R1 listener. The first START/HOLD sets __AUTOLOADER_DEBUG__ and
/// calls onDebug. Returns a detach function.
export function installDebugInput(onDebug) {
    const window = globalThis.window;
    if (!window || typeof window.addEventListener !== "function")
        return function () {};
    let latched = globalThis.__AUTOLOADER_DEBUG__ === true;
    function handle(event) {
        if (latched || !isDebugInputEvent(event)) return;
        latched = true;
        globalThis.__AUTOLOADER_DEBUG__ = true;
        // Print once, before the debug lines start. The flag is set first so
        // the panel's shouldShow() already accepts debug records.
        try {
            if (typeof globalThis.log === "function")
                globalThis.log("\u000f:Debug mode: R1 (nav-shell-next) " +
                    "pressed; overlay detail is shown.");
        } catch (ignored) {}
        // R1 is ours in debug mode; do not also let the shell switch tabs.
        try {
            event.preventDefault();
            event.stopImmediatePropagation();
        } catch (ignored) {}
        if (typeof onDebug === "function") onDebug();
    }
    // The event can be dispatched on window, document, or a shell element;
    // the probe attached to all three and caught it. Cover the whole path.
    const targets = [];
    function listen(target) {
        if (!target || typeof target.addEventListener !== "function") return;
        target.addEventListener("navigate-input", handle, true);
        targets.push(target);
    }
    listen(window);
    listen(globalThis.document);
    listen(globalThis.document && globalThis.document.body);
    listen(globalThis.document && globalThis.document.documentElement);
    return function detach() {
        for (const target of targets)
            target.removeEventListener("navigate-input", handle, true);
    };
}
