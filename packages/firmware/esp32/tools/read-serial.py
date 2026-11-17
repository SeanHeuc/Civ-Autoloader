#!/usr/bin/env python3
"""Read the USB-Serial/JTAG console for N seconds and print it.

The port re-enumerates after a hard reset, so this retries the open instead of
failing once. Usage:
    python3 tools/read-serial.py [seconds] [port]
"""
import os
import sys
import termios
import time
import tty

SECONDS = float(sys.argv[1]) if len(sys.argv) > 1 else 20.0
PORT = sys.argv[2] if len(sys.argv) > 2 else "/dev/cu.usbmodem2101"

deadline = time.time() + SECONDS
out = bytearray()
fd = None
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
        chunk = os.read(fd, 4096)
        if chunk:
            out += chunk
    except BlockingIOError:
        pass
    except OSError:
        try:
            os.close(fd)
        except OSError:
            pass
        fd = None
        continue
    time.sleep(0.02)

if fd is not None:
    try:
        os.close(fd)
    except OSError:
        pass

sys.stdout.write(out.decode("utf-8", "replace"))
sys.stderr.write(f"\n[{len(out)} bytes]\n")
