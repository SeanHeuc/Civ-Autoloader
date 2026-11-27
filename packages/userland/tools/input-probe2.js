// Second input probe: inspect the game's Input API directly.
//
// The first probe showed navigator.getGamepads() returns 0 pads, so the
// Gamepad API is a dead end in this payload. The game exposes a global
// `Input` plus InputActionStatuses/InputKeys/InputDeviceLayout/InputContext.
// This probe dumps that API and listens for every event on window/document.
(async function () {
    const log = globalThis.log || function () {};
    function out(text) {
        try { log("\u000f:" + text); } catch (ignored) {}
    }
    function safe(value) {
        try { return JSON.stringify(value); } catch (ignored) { return String(value); }
    }
    function names(object) {
        try { return Object.getOwnPropertyNames(object).join(","); }
        catch (error) { return "error: " + (error && error.message || error); }
    }

    out("INPUT PROBE 2 start");
    const Input = globalThis.Input;
    out("Input type=" + typeof Input);
    if (Input) {
        out("Input own=" + names(Input));
        try { out("Input proto=" + names(Object.getPrototypeOf(Input))); }
        catch (error) { out("Input proto error: " + (error && error.message || error)); }
        for (const key of Object.getOwnPropertyNames(Input)) {
            let value;
            try { value = Input[key]; } catch (error) { value = "throws: " + (error && error.message || error); }
            out("Input." + key + " type=" + typeof value +
                " value=" + (typeof value === "function" ? "function" : safe(value)));
        }
    }
    for (const key of ["InputActionStatuses", "InputKeys", "InputDeviceLayout",
                       "InputDeviceType", "InputContext", "InputNavigationAction",
                       "InputLayoutTypes"]) {
        try {
            const value = globalThis[key];
            out(key + " type=" + typeof value + " value=" + safe(value));
            if (value && typeof value === "object")
                out(key + " keys=" + Object.keys(value).join(","));
        } catch (error) {
            out(key + " error: " + (error && error.message || error));
        }
    }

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
    for (const target of [globalThis, globalThis.document,
                          globalThis.document && globalThis.document.body]) {
        if (!target || typeof target.addEventListener !== "function") continue;
        target.addEventListener("engine-input", onEvent, true);
        target.addEventListener("navigate-input", onEvent, true);
    }
    out("listeners attached; press R1 / Y / B / X / L / ZR now");

    // Call only obvious no-argument getters. Unknown methods are listed above,
    // not invoked.
    if (Input) {
        for (const key of Object.getOwnPropertyNames(Input)) {
            if (!/^(get|is|has|read|state|value|button|key|action|device|layout)/i.test(key))
                continue;
            let value;
            try { value = Input[key]; } catch (ignored) { continue; }
            if (typeof value !== "function") continue;
            try {
                const result = value.call(Input);
                out("CALL Input." + key + "() = " + safe(result));
            } catch (error) {
                out("CALL Input." + key + "() throws: " + (error && error.message || error));
            }
        }
    }

    const end = Date.now() + 30000;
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
            if (state) out("PAD " + state);
        } catch (ignored) {}
        await new Promise(resolve => setTimeout(resolve, 200));
    }
    out("INPUT PROBE 2 end");
})();
