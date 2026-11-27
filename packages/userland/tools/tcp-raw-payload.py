#!/usr/bin/env python3
"""Send a raw JS payload to the stage-one (chat) TCP loader and follow its log.

The chat payload's `remote_js_loader()` reads until the peer's FIN, evaluates
the bytes, and then writes its log back over the same socket. That is the
stage-one protocol; it is not the length-prefixed stage-two protocol used by
`tcp-payload.py`.

usage:
    python3 tools/tcp-raw-payload.py <console-ip> tools/input-probe.js
    python3 tools/tcp-raw-payload.py <console-ip> probe.js --watch --out logs/probe.log

The console must be running the plain chat payload (the debug build), which
leaves `remote_js_loader()` in place and opens TCP :9026.
"""
from __future__ import annotations

import argparse
import socket
import sys
import time

PORT = 9026


def connect(host: str, watch: bool, timeout: float) -> socket.socket | None:
    deadline = time.time() + timeout
    while True:
        try:
            return socket.create_connection((host, PORT), timeout=5.0)
        except OSError as error:
            if not watch or time.time() >= deadline:
                print(f"cannot reach {host}:{PORT} -- {error}", file=sys.stderr)
                return None
            time.sleep(2.0)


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
                print(f"\n--- connection lost: {error} ---", file=sys.stderr)
                return
            if not chunk:
                print("\n--- console closed the channel ---", file=sys.stderr)
                return
            buffer += chunk
            while b"\n" in buffer:
                raw, buffer = buffer.split(b"\n", 1)
                line = raw.decode("utf-8", "replace")
                if not line:
                    continue
                if sink:
                    sink.write(f"{time.strftime('%H:%M:%S')} {line}\n")
                    sink.flush()
                if quiet:
                    head = line.split(":", 1)[0]
                    if head not in ("stage", "ok", "err"):
                        continue
                print(f"{time.strftime('%H:%M:%S')} {line}", flush=True)
    finally:
        connection.close()


def main() -> int:
    ap = argparse.ArgumentParser(
        description="Send a raw JS payload to the chat TCP loader.")
    ap.add_argument("host", help="the console's LDN address, e.g. <console-ip>")
    ap.add_argument("payload", help="the JS file to send")
    ap.add_argument("--out", default="", help="append raw lines to this file")
    ap.add_argument("--watch", action="store_true",
                    help="keep retrying until the listener is up")
    ap.add_argument("--timeout", type=float, default=120.0,
                    help="connect/payload timeout (default 120s)")
    ap.add_argument("--quiet", action="store_true",
                    help="only print stage, ok and err lines")
    args = ap.parse_args()

    try:
        with open(args.payload, "rb") as fh:
            data = fh.read()
    except OSError as error:
        print(f"cannot read payload {args.payload}: {error}", file=sys.stderr)
        return 1
    print(f"payload: {args.payload} ({len(data)} bytes)", file=sys.stderr)

    sink = open(args.out, "a", encoding="utf-8") if args.out else None
    connection = connect(args.host, args.watch, args.timeout)
    if connection is None:
        if sink:
            sink.close()
        return 1

    print(f"--- connected to {args.host}:{PORT} ---", file=sys.stderr)
    if sink:
        sink.write(f"--- {time.strftime('%Y-%m-%d %H:%M:%S')} "
                   f"connected to {args.host}:{PORT} ---\n")
        sink.flush()
    try:
        connection.sendall(data)
        connection.shutdown(socket.SHUT_WR)
        follow(connection, sink, args.quiet)
    finally:
        if sink:
            sink.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
