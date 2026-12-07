#!/usr/bin/env python3
"""Stream the USB-Serial/JTAG console, forever.

Two things this does that a plain `cat` does not:

  * it prints as bytes arrive, line-buffered, so output is live;
  * when the board resets, the port disappears and comes back. The reader
    closes, waits, reopens, and keeps going -- including when the device
    re-enumerates under a different name (it looks for any /dev/cu.usbmodem*).

usage:
    python3 tools/read-serial.py                 # forever, live
    python3 tools/read-serial.py -o logs/run.log # forever, also to a file
    python3 tools/read-serial.py 60              # for 60 seconds
    python3 tools/read-serial.py --port /dev/cu.usbmodem2101

Press Ctrl-C to stop.
"""
import argparse
import glob
import os
import sys
import termios
import time
import tty

from logdir import log_path

BAUD = 115200
RETRY_S = 0.25


def candidate_ports(preferred: str) -> list[str]:
    """The named port first, then anything that looks like the board.

    After a reset the device can come back with a different suffix (2101,
    2103, ...), so a single hard-coded path is not enough.
    """
    ports = []
    if preferred:
        ports.append(preferred)
    for path in sorted(glob.glob("/dev/cu.usbmodem*")):
        if path not in ports:
            ports.append(path)
    return ports


def open_port(path: str):
    fd = os.open(path, os.O_RDWR | os.O_NONBLOCK)
    attrs = termios.tcgetattr(fd)
    tty.setraw(fd)
    attrs[4] = attrs[5] = BAUD
    termios.tcsetattr(fd, termios.TCSANOW, attrs)
    return fd


def main() -> int:
    ap = argparse.ArgumentParser(add_help=True)
    ap.add_argument("seconds", nargs="?", type=float, default=0.0,
                    help="how long to read; 0 (default) means forever")
    ap.add_argument("--port", default="/dev/cu.usbmodem2101")
    ap.add_argument("-o", "--out", default=log_path("serial-live.log"),
                    help="also append everything to this file "
                         "(default logs/serial-live.log, empty disables)")
    args = ap.parse_args()

    deadline = time.time() + args.seconds if args.seconds > 0 else None
    sink = open(args.out, "ab", buffering=0) if args.out else None

    fd = None
    current = ""
    was_down = False
    total = 0

    sys.stderr.write("[read-serial] watching for the board; Ctrl-C to stop\n")
    sys.stderr.flush()

    try:
        while True:
            if deadline is not None and time.time() >= deadline:
                break

            if fd is None:
                opened = False
                for path in candidate_ports(args.port):
                    try:
                        fd = open_port(path)
                        current = path
                        opened = True
                        break
                    except OSError:
                        continue
                if not opened:
                    if not was_down:
                        sys.stderr.write(
                            "[read-serial] waiting for the port (board may be "
                            "resetting)\n")
                        sys.stderr.flush()
                        was_down = True
                    time.sleep(RETRY_S)
                    continue
                # Reopened: say so, because a gap in the log is easy to
                # misread as silence from the board.
                sys.stderr.write(f"[read-serial] connected to {current}\n")
                sys.stderr.flush()
                was_down = False

            try:
                chunk = os.read(fd, 4096)
            except BlockingIOError:
                time.sleep(0.01)
                continue
            except OSError:
                # Device went away (reset, unplug). Reopen rather than exit.
                try:
                    os.close(fd)
                except OSError:
                    pass
                fd = None
                time.sleep(RETRY_S)
                continue

            if not chunk:
                time.sleep(0.01)
                continue

            total += len(chunk)
            if sink:
                sink.write(chunk)
            # Write through unbuffered: this is a live tail, not a capture.
            sys.stdout.buffer.write(chunk)
            sys.stdout.buffer.flush()
    except KeyboardInterrupt:
        pass
    finally:
        if fd is not None:
            try:
                os.close(fd)
            except OSError:
                pass
        if sink:
            sink.close()
        sys.stderr.write(f"\n[read-serial] {total} bytes read\n")
        sys.stderr.flush()
    return 0


if __name__ == "__main__":
    sys.exit(main())
