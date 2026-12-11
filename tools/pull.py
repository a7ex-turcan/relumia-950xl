#!/usr/bin/env python3
"""Copy files from the Lumia 950 XL while it runs RAM-only Linux (USB RNDIS shell at 172.16.43.1:23).

The phone's busybox tars the paths into nc listening on port 25; this reads the stream into a .tar.

Usage:
    .venv/Scripts/python tools/pull.py <output .tar> <path on the phone> [<path> ...]

Paths are taken relative to /, so they come out of the tar with their full path. Run with
MSYS_NO_PATHCONV=1 from Git Bash, so phone paths stay as they are.
"""
import os
import socket
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from shell import HOST, run_command  # noqa: E402

PORT = 25


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    out, paths = sys.argv[1], [p.lstrip("/") for p in sys.argv[2:]]
    listen = f"(tar -cf - -C / {' '.join(paths)} | nc -l -p {PORT}) >/dev/null 2>&1 &"
    run_command(listen)
    time.sleep(1)
    total = 0
    with socket.create_connection((HOST, PORT), timeout=30) as s, open(out, "wb") as f:
        s.settimeout(15)
        while True:
            try:
                chunk = s.recv(1 << 16)
            except socket.timeout:
                break
            if not chunk:
                break
            f.write(chunk)
            total += len(chunk)
    print(f"{out}: {total} bytes")
    return 0 if total else 1


if __name__ == "__main__":
    sys.exit(main())
