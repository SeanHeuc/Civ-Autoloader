// Input probe for the manual-payload save.
//
// The manual listener evaluates this and keeps the TCP log open. Press R1, Y,
// B, X, L, ZR during the 20 s window; every engine event and every gamepad
// button change is logged. This is how we learn the real action names instead
// of guessing them.
(async function () {
    const log = globalThis.log || function () {};
    function out(text) {
        try { log("\u000f:" + text); } catch (ignored) {}
    }
    function safe(value) {
        try { return JSON.stringify(value); } catch (ignored) { return String(value); }
    }

    out("INPUT PROBE start");
    out("getGamepads=" + typeof globalThis.navigator?.getGamepads);
    try {
        const pads = globalThis.navigator?.getGamepads
            ? globalThis.navigator.getGamepads() : null;
        out("pads=" + (pads ? pads.length : "null"));
        if (pads) {
            for (const pad of pads) {
                if (!pad) continue;
                out("pad " + pad.index + " mapping=" + pad.mapping +
                    " id=" + pad.id + " buttons=" + pad.buttons.length);
                const pressed = [];
                for (let i = 0; i < pad.buttons.length; i++)
                    if (pad.buttons[i] && pad.buttons[i].pressed) pressed.push(i);
                out("pad " + pad.index + " pressed=" + pressed.join(","));
            }
        }
    } catch (error) {
        out("getGamepads error: " + (error && error.message || error));
    }
    out("InputActionStatuses=" + safe(globalThis.InputActionStatuses));
    const keys = Object.keys(globalThis)
        .filter(k => /input|action|pad|key|control/i.test(k));
    out("window keys: " + keys.join(","));

    function onEvent(event) {
        try {
            const detail = event.detail || {};
            out("EVENT " + event.type + " name=" + detail.name +
                " status=" + detail.status +
                " keys=" + Object.keys(detail).join(",") +
                " detail=" + safe(detail));
        } catch (error) {
            out("EVENT " + event.type + " error " + (error && error.message || error));
        }
    }
    globalThis.addEventListener("engine-input", onEvent, true);
    globalThis.addEventListener("navigate-input", onEvent, true);
    out("listeners attached; press R1 / Y / B / X / L / ZR now");

    let last = "";
    const end = Date.now() + 20000;
    while (Date.now() < end) {
        try {
            const pads = globalThis.navigator?.getGamepads
                ? globalThis.navigator.getGamepads() : [];
            let state = "";
            for (const pad of pads) {
                if (!pad) continue;
                state += pad.index + ":" + pad.mapping + ":";
                for (let i = 0; i < pad.buttons.length; i++)
                    state += pad.buttons[i] && pad.buttons[i].pressed ? i : ".";
                state += ";";
            }
            if (state !== last) {
                last = state;
                out("PAD " + state);
            }
        } catch (error) {
            out("poll error: " + (error && error.message || error));
            break;
        }
        await new Promise(resolve => setTimeout(resolve, 100));
    }
    out("INPUT PROBE end");
})();
