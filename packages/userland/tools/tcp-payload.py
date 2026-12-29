#!/usr/bin/env python3
"""Send the autoloader payload to the console's TCP listener and follow its log.

The console's second stage (the persist payload in the save) runs a TCP listener
on :9026: it prints "Awaiting payload at <ip>:9026" on screen and waits. This
connects, sends the payload, and then follows the log stream the console sends
back over the same socket. When the console dies mid-stage -- which is exactly
what happened with the embedded payload -- the last lines still reach here,
because they were already sent.

usage:
    python3 tools/tcp-payload.py <console-ip> [payload.js]
    python3 tools/tcp-payload.py <console-ip> payload.js --out run.log
    python3 tools/tcp-payload.py <console-ip> --watch

The default payload is the one the persist build wrote to
third_party/CivSwitchFS/dist/persist/tcp-payload.js.
"""
from __future__ import annotations

import argparse
import os
import socket
import struct
import sys
import zlib
import time
from datetime import datetime

PORT = 9026
DEFAULT_PAYLOAD = os.path.join(
    os.path.dirname(os.path.abspath(__file__)), "..", "..", "..",
    "third_party", "CivSwitchFS", "dist", "persist", "tcp-payload.js")

# The console sends "<level>:<text>\n". The level is a word, not a control
# character: this channel is read by a person and saved to a file, and a word
# survives both.
LEVELS = ("debug", "info", "stage", "ok", "err")
COLOURS = {
    "debug": "\033[90m",
    "info": "\033[37m",
    "stage": "\033[33m",
    "ok": "\033[32m",
    "err": "\033[31m",
}
RESET = "\033[0m"


def encode_body(data: bytes, compress: bool) -> bytes:
    """One format byte, then the payload.

    0 is plain JS text, 1 is raw deflate. Compression is the reason the payload
    can grow without the console's receive buffer growing: that buffer is
    allocated before the exploit and its size is part of the heap the race is
    calibrated against. 358 KiB of JS goes to 117 KiB.
    """
    if not compress:
        return b"\x00" + data
    deflater = zlib.compressobj(9, zlib.DEFLATED, -15)
    return b"\x01" + deflater.compress(data) + deflater.flush()


def send_payload(connection: socket.socket, data: bytes,
                 compress: bool = True) -> None:
    """Send one framed payload.

    The console reads a 4-byte little-endian length and then exactly that many
    bytes, so the end of the payload is explicit and needs no FIN. That matters
    here: an earlier version ended the message by shutting down the write side,
    and on this stack a half-close also stopped the console's send() -- the log
    went silent at the moment the payload began, which is the one thing this
    channel must never do. No shutdown now: the connection stays open in both
    directions for as long as the payload runs.
    """
    body = encode_body(data, compress)
    frame = struct.pack("<I", len(body)) + body
    total = len(frame)
    sent = 0
    while sent < total:
        sent += connection.send(frame[sent:])
    print(f"payload sent: {len(data)} bytes -> {len(body)} on the wire "
          f"({'deflate' if compress else 'raw'})", file=sys.stderr, flush=True)


def clock_stamp() -> str:
    return datetime.now().strftime("%H:%M:%S.%f")[:-3]


def follow(connection: socket.socket, sink, quiet: bool) -> None:
    buffer = b""
    connection.settimeout(1.0)
    try:
        while True:
            try:
                chunk = connection.recv(4096)
            except socket.timeout:
                continue
            except OSError as error:
                print(f"\n--- connection lost: {error} ---",
                      file=sys.stderr, flush=True)
                return
            if not chunk:
                print("\n--- console closed the channel ---",
                      file=sys.stderr, flush=True)
                return
            buffer += chunk
            while b"\n" in buffer:
                raw, buffer = buffer.split(b"\n", 1)
                line = raw.decode("utf-8", "replace")
                if not line:
                    continue
                head, sep, rest = line.partition(":")
                if sep and head in LEVELS:
                    name, text = head, rest
                else:
                    name, text = "info", line
                if sink:
                    # Timestamp in the file too. Without it a log that spans two
                    # console sessions reads as one continuous run, and the
                    # restart -- the thing that explains the discontinuity -- is
                    # invisible.
                    sink.write(f"{clock_stamp()} {line}\n")
                    sink.flush()
                if quiet and name not in ("stage", "ok", "err"):
                    continue
                colour = COLOURS.get(name, "")
                stamp = clock_stamp()
                print(f"{stamp} {colour}{name:5s}{RESET} {text}", flush=True)
    finally:
        connection.close()


def main() -> int:
    ap = argparse.ArgumentParser(
        description="Send the autoloader payload and follow its log.")
    ap.add_argument("host", help="the console's address, for example <console-ip>")
    ap.add_argument("payload", nargs="?", default=DEFAULT_PAYLOAD,
                    help="the payload file to send (default: the persist build output)")
    ap.add_argument("--out", default="", help="append raw lines to this file")
    ap.add_argument("--watch", action="store_true",
                    help="keep retrying until the console is listening")
    ap.add_argument("--raw", action="store_true",
                    help="send the payload uncompressed (the console still "
                         "accepts it; useful when the decoder is suspect)")
    ap.add_argument("--resend", action="store_true",
                    help="send the payload again after each run (default: once)")
    ap.add_argument("--quiet", action="store_true",
                    help="only print stage, ok and err")
    args = ap.parse_args()

    try:
        with open(args.payload, "rb") as fh:
            data = fh.read()
    except OSError as error:
        print(f"cannot read payload {args.payload}: {error}", file=sys.stderr)
        return 1
    print(f"payload: {args.payload} ({len(data)} bytes)", file=sys.stderr)

    sink = open(args.out, "a", encoding="utf-8") if args.out else None

    while True:
        try:
            connection = socket.create_connection((args.host, PORT), timeout=5.0)
        except OSError as error:
            print(f"cannot reach {args.host}:{PORT} -- {error}",
                  file=sys.stderr, flush=True)
            if not args.watch:
                print("\nThe listener runs while the console waits for the\n"
                      "payload. Start this before it times out, or use\n"
                      "--watch.", file=sys.stderr)
                break
            time.sleep(2)
            continue

        print(f"--- connected to {args.host}:{PORT} ---",
              file=sys.stderr, flush=True)
        if sink:
            sink.write(f"--- {time.strftime('%Y-%m-%d %H:%M:%S')} "
                       f"connected to {args.host}:{PORT} ---\n")
            sink.flush()
        send_payload(connection, data, compress=not args.raw)
        follow(connection, sink, args.quiet)
        # One payload per connection by default. The console's loader loops
        # back to accept() when the payload returns, so a --watch that resends
        # turns a finished run into an endless series of runs -- each one
        # re-running the exploit and leaving its own /hole behind. --watch is
        # for waiting for the listener to appear, not for repeating the work.
        if not args.resend:
            break
        print("waiting for the console to come back...",
              file=sys.stderr, flush=True)
        time.sleep(2)

    if sink:
        sink.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
