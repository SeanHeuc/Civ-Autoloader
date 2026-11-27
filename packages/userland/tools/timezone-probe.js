// Timezone probe for the debug chat path.
//
// Run through make_payload.py --plain + tcp-raw-payload.py. It reports the
// WebKit/JS timezone and the game's own time:u service, including the raw
// ToCalendarTime offset, so we can see which one is the console's timezone.
(async function () {
    const log = globalThis.log || function () {};
    function out(text) {
        try { log("\u000f:" + text); } catch (ignored) {}
    }

    out("TZ PROBE start");
    try {
        out("Intl zone=" +
            Intl.DateTimeFormat().resolvedOptions().timeZone);
    } catch (error) {
        out("Intl error: " + (error && error.message || error));
    }
    out("Date offset=" + new Date().getTimezoneOffset() +
        " minutes (JS: positive = behind UTC)");
    out("Date string=" + new Date().toString());
    try {
        const keys = Object.keys(globalThis)
            .filter(k => /time|date|zone|locale|clock|calendar/i.test(k));
        out("window keys: " + keys.join(","));
    } catch (ignored) {}

    try {
        call_rop(sdk_base + 0x14c960n);              // SM Initialize
        const outBuf = malloc(8), name = malloc(16);
        write32(outBuf, 0n);
        write32(name, 0x656d6974n);                  // "time"
        write32(name + 4n, 0x0000753an);             // ":u\0"
        call_rop(sdk_base + 0x14cab0n, outBuf, name); // SM GetService
        const timeHandle = Number(read32(outBuf)) >>> 0;
        out("time:u handle=0x" + timeHandle.toString(16));
        if (!timeHandle) {
            out("TZ PROBE end (no time:u)");
            return;
        }

        function reply(p) {
            const t0 = Number(read32(p)) >>> 0;
            const t1 = Number(read32(p + 4n)) >>> 0;
            let at = 8;
            const copies = [], moves = [];
            if (t1 >>> 31) {
                const sp = Number(read32(p + 8n)) >>> 0;
                at = 12;
                if (sp & 1) at += 8;
                let n = (sp >>> 1) & 15;
                for (let i = 0; i < n; i++) {
                    copies.push(Number(read32(p + BigInt(at))) >>> 0);
                    at += 4;
                }
                n = (sp >>> 5) & 15;
                for (let i = 0; i < n; i++) {
                    moves.push(Number(read32(p + BigInt(at))) >>> 0);
                    at += 4;
                }
            }
            at += (t0 >>> 16 & 15) * 8;
            at += ((t0 >>> 20 & 15) + (t0 >>> 24 & 15) +
                (t0 >>> 28 & 15)) * 12;
            at = (at + 15) & ~15;
            return {
                p,
                result: Number(read32(p + BigInt(at + 8))) >>> 0,
                data: at + 16,
                copies, moves
            };
        }

        function sendCmd(handle, command, posix) {
            const p = malloc(0x1000);
            for (let i = 0; i < 0x40; i += 4) write32(p + BigInt(i), 0n);
            write32(p, 4n);
            write32(p + 4n, posix === undefined ? 8n : 10n);
            write32(p + 0x10n, 0x49434653n);
            write32(p + 0x18n, BigInt(command));
            if (posix !== undefined) {
                write32(p + 0x20n, BigInt(posix % 4294967296));
                write32(p + 0x24n, BigInt(Math.floor(posix / 4294967296)));
            }
            call_rop(sdk_base + 0x14ba90n, BigInt(handle), p, 0x1000n);
            return reply(p);
        }

        const clockReply = sendCmd(timeHandle, 0);
        const tzReply = sendCmd(timeHandle, 3);
        out("clock reply result=0x" + clockReply.result.toString(16) +
            " copies=" + clockReply.copies.join(",") +
            " moves=" + clockReply.moves.join(","));
        out("tz reply result=0x" + tzReply.result.toString(16) +
            " copies=" + tzReply.copies.join(",") +
            " moves=" + tzReply.moves.join(","));
        const clock = clockReply.moves[0] || clockReply.copies[0];
        const tz = tzReply.moves[0] || tzReply.copies[0];
        out("clock handle=0x" + (clock || 0).toString(16) +
            " tz handle=0x" + (tz || 0).toString(16));
        if (!clock || !tz) {
            out("TZ PROBE end (no clock/timezone handle)");
            return;
        }

        const now = sendCmd(clock, 0);
        const posix = Number(read32(now.p + BigInt(now.data))) +
            Number(read32(now.p + BigInt(now.data + 4))) * 4294967296;
        out("posix=" + posix + " utc=" +
            new Date(posix * 1000).toISOString());

        const cal = sendCmd(tz, 101, posix);
        const offset = Number(read32(cal.p + BigInt(cal.data + 0x1C))) | 0;
        out("calendar result=0x" + cal.result.toString(16) +
            " offsetSeconds=" + offset +
            " offsetMinutes=" + (offset / 60));
    } catch (error) {
        out("time:u error: " + (error && error.message || error));
        try { out(String(error && error.stack || "")); } catch (ignored) {}
    }
    out("TZ PROBE end");
})();
