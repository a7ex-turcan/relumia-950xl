#!/usr/bin/env python3
"""Copy files to the Lumia 950 XL while it runs RAM-only Linux (USB RNDIS shell at 172.16.43.1:23).

The phone's busybox has nc: a listener on port 24 writes one file, then the checksum is compared.

Usage:
    .venv/Scripts/python tools/push.py <local file> [<local file> ...] <remote dir>
"""
import hashlib
import os
import socket
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from shell import HOST, run_command  # noqa: E402

PORT = 24


def push(local: str, remote: str) -> None:
    data = open(local, "rb").read()
    run_command(f"rm -f {remote}.part; (nc -l -p {PORT} > {remote}.part) </dev/null >/dev/null 2>&1 &")
    for _ in range(20):
        try:
            s = socket.create_connection((HOST, PORT), timeout=5)
            break
        except OSError:
            time.sleep(0.25)
    else:
        raise SystemExit(f"push: nothing listening on {HOST}:{PORT}")
    s.sendall(data)
    s.shutdown(socket.SHUT_WR)
    s.close()
    want = hashlib.md5(data).hexdigest()
    got = ""
    for _ in range(20):
        got = run_command(f"md5sum {remote}.part 2>/dev/null").split(" ")[0].strip()
        if got == want:
            run_command(f"mv {remote}.part {remote}; chmod 755 {remote}")
            print(f"{local} -> {remote} ({len(data)} bytes, md5 ok)")
            return
        time.sleep(0.25)
    raise SystemExit(f"push: {remote} md5 {got!r} != {want}")


if __name__ == "__main__":
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    remote_dir = sys.argv[-1].rstrip("/")
    run_command(f"mkdir -p {remote_dir}")
    for f in sys.argv[1:-1]:
        push(f, f"{remote_dir}/{os.path.basename(f)}")
