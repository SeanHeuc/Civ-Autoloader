#!/usr/bin/env python3
"""Record the USB serial console continuously, in the background.

The board keeps logging to USB-Serial/JTAG even when the console's UI is wedged,
so this file is the only complete record of a run that hangs. Polls without
blocking so the port also accepts typed commands.

usage:
    python3 tools/serial-record.py [seconds] [port] [outfile]
    python3 tools/serial-record.py 600            # 10 minutes, default file
"""
import os
import sys
import termios
import time
import tty

from logdir import log_path

SECONDS = float(sys.argv[1]) if len(sys.argv) > 1 else 600.0
PORT = sys.argv[2] if len(sys.argv) > 2 else "/dev/cu.usbmodem2101"
OUT = sys.argv[3] if len(sys.argv) > 3 else log_path("serial-run.log")

deadline = time.time() + SECONDS
fd = None
started = time.time()

with open(OUT, "wb") as sink:
    sink.write(b"")
    while time.time() < deadline:
        if fd is None:
            try:
                fd = os.open(PORT, os.O_RDWR | os.O_NONBLOCK)
                attrs = termios.tcgetattr(fd)
                tty.setraw(fd)
                attrs[4] = attrs[5] = 115200
                termios.tcsetattr(fd, termios.TCSANOW, attrs)
            except OSError:
                fd = None
                time.sleep(0.3)
                continue
        try:
            chunk = os.read(fd, 8192)
        except BlockingIOError:
            chunk = b""
        except OSError:
            try:
                os.close(fd)
            except OSError:
                pass
            fd = None
            time.sleep(0.2)
            continue
        if chunk:
            sink.write(chunk)
            sink.flush()
            sys.stdout.buffer.write(chunk)
            sys.stdout.buffer.flush()
        else:
            time.sleep(0.02)

if fd is not None:
    try:
        os.close(fd)
    except OSError:
        pass
print(f"\n[serial-record] wrote {OUT} ({time.time() - started:.0f}s)")
