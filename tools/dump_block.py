#!/usr/bin/env python3
"""Stream a whole block device off the Lumia 950 XL (RAM-only Linux, RNDIS 172.16.43.1) into a file.

Read-only on the phone: the device is first set read-only with `blockdev --setro`, and the dump
is refused if any partition of it is mounted. The phone pipes `dd` through `tee` into a FIFO that
`sha256sum` reads, and `nc` serves the stream on port 26. This side hashes what it receives, so
the two SHA-256 values prove the copy matches what the phone read.

Usage:
    .venv/Scripts/python tools/dump_block.py [--ntfsclone] <device on the phone> <output file>
    e.g.  MSYS_NO_PATHCONV=1 .venv/Scripts/python tools/dump_block.py /dev/mmcblk1 backups/x/emmc.img

--ntfsclone streams `ntfsclone --save-image` of an NTFS partition instead of `dd`: only the clusters
in use, in ntfsclone's image format (restore with `ntfsclone --restore-image`). It runs in the Alpine
tools chroot (tools/phone/alt.sh, unpacked at /tmp/alt), and the size is not known in advance.

Writes <output file>.sha256 (sha256sum format) when both hashes agree, and exits 1 otherwise.
"""
import hashlib
import os
import socket
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from shell import HOST, run_command  # noqa: E402

PORT = 26
CHUNK = 1 << 20


def phone(cmd: str, timeout: float = 20.0) -> str:
    return run_command(cmd, timeout=timeout).strip()


def main() -> int:
    args = sys.argv[1:]
    clone = args[:1] == ["--ntfsclone"]
    if clone:
        args = args[1:]
    if len(args) != 2:
        print(__doc__)
        return 2
    dev, out = args
    name = os.path.basename(dev)
    if not dev.startswith("/dev/") or "/" in name:
        raise SystemExit(f"dump: {dev!r} is not a /dev node")
    if os.path.exists(out):
        raise SystemExit(f"dump: {out} already exists, not overwriting")

    sectors = phone(f"cat /sys/class/block/{name}/size")
    if not sectors.isdigit():
        raise SystemExit(f"dump: no size for {dev}: {sectors!r}")
    size = int(sectors) * 512
    mounted = phone(f"grep '^/dev/{name}' /proc/mounts || true")
    if mounted:
        raise SystemExit(f"dump: {dev} has mounted partitions, refusing:\n{mounted}")
    ro = phone(f"blockdev --setro {dev} 2>&1; blockdev --getro {dev}")
    if not ro.endswith("1"):
        raise SystemExit(f"dump: could not set {dev} read-only: {ro!r}")
    print(f"dump: {dev} {size} bytes ({size / 2**30:.2f} GiB), read-only={ro[-1]}", flush=True)

    if clone:
        if phone("test -x /tmp/alt/usr/sbin/ntfsclone -a -f /tmp/t/alt.sh && echo ok") != "ok":
            raise SystemExit("dump: no /tmp/alt/usr/sbin/ntfsclone or /tmp/t/alt.sh on the phone")
        reader = f"sh /tmp/t/alt.sh ntfsclone --save-image --output - {dev}"
        size = None
    else:
        reader = f"dd if={dev} bs=4M"

    tag = f"/tmp/dump-{name}"
    phone(f"killall nc 2>/dev/null; rm -f {tag}.fifo {tag}.sha {tag}.err {tag}.done; mkfifo {tag}.fifo")
    phone(f"(sha256sum < {tag}.fifo > {tag}.sha) </dev/null >/dev/null 2>&1 &")
    phone(f"((({reader}; echo $? > {tag}.rc) 2>{tag}.err | tee {tag}.fifo | nc -l -p {PORT}); touch {tag}.done)"
          f" </dev/null >/dev/null 2>&1 &")

    s = None
    for _ in range(40):
        try:
            s = socket.create_connection((HOST, PORT), timeout=5)
            break
        except OSError:
            time.sleep(0.25)
    if s is None:
        raise SystemExit(f"dump: nothing listening on {HOST}:{PORT}")
    s.settimeout(60)

    h = hashlib.sha256()
    got = 0
    t0 = last = time.time()
    with s, open(out + ".part", "wb") as f:
        while size is None or got < size:
            try:
                chunk = s.recv(CHUNK)
            except socket.timeout:
                print("dump: no data for 60 s, giving up", flush=True)
                break
            if not chunk:
                break
            f.write(chunk)
            h.update(chunk)
            got += len(chunk)
            now = time.time()
            if now - last >= 10 and size is None:
                print(f"dump: {got / 2**30:6.2f} GiB  {got / (now - t0) / 1e6:5.1f} MB/s", flush=True)
                last = now
            elif now - last >= 10:
                rate = got / (now - t0) / 1e6
                eta = (size - got) / (got / (now - t0)) if got else 0
                print(f"dump: {got / 2**30:6.2f} / {size / 2**30:.2f} GiB  {rate:5.1f} MB/s  eta {eta:4.0f} s",
                      flush=True)
                last = now
    dt = time.time() - t0
    local = h.hexdigest()
    print(f"dump: received {got} bytes in {dt:.0f} s ({got / dt / 1e6:.1f} MB/s)", flush=True)

    remote = ""
    for _ in range(120):
        remote = phone(f"test -e {tag}.done && cat {tag}.sha").split(" ")[0]
        if len(remote) == 64:
            break
        time.sleep(1)
    err = phone(f"tr '\\r' '\\n' < {tag}.err | grep -v 'percent completed' | tail -3")
    rc = phone(f"cat {tag}.rc 2>/dev/null")
    print(f"dump: phone reader exit {rc or '?'}: {' / '.join(err.splitlines()[-3:])}", flush=True)
    phone(f"rm -f {tag}.fifo {tag}.sha {tag}.err {tag}.done {tag}.rc")
    if clone:
        size = got if rc == "0" else -1

    print(f"dump: sha256 phone {remote or '(none)'}", flush=True)
    print(f"dump: sha256 pc    {local}", flush=True)
    if got != size or remote != local:
        print(f"dump: FAILED (size {got}/{size}, hashes {'match' if remote == local else 'differ'});"
              f" partial data left in {out}.part", flush=True)
        return 1
    os.replace(out + ".part", out)
    with open(out + ".sha256", "w", newline="\n") as f:
        f.write(f"{local}  {os.path.basename(out)}\n")
    print(f"dump: OK -> {out}", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
