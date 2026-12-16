#!/usr/bin/env python3
"""Stream an image onto one of the Android partitions of the Lumia 950 XL (RAM-only Linux, RNDIS
172.16.43.1), or onto a /tmp file on the phone to test the path.

Guards: the target must be a partition named in ALLOWED that starts behind Windows 10 Mobile's Data
(sector 22,904,832 or later, docs/android-partitions.md) on the 950 XL's eMMC, nothing on the eMMC
may be mounted, and the image must fit. The phone listens with `nc` and pipes the stream through
`tee` into `dd` and into `sha256sum`; afterwards it reads the written bytes back and hashes them
again. This side hashes what it sends. All three hashes must agree.

Usage:
    .venv/Scripts/python tools/write_block.py <partition name | /tmp/file> <image file>
    e.g.  .venv/Scripts/python tools/write_block.py super out/android/super.img
"""
import hashlib
import os
import socket
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from shell import HOST, run_command  # noqa: E402

ALLOWED = {"xbootldr", "misc", "metadata", "super", "userdata"}
FIRST_ANDROID_SECTOR = 22904832
EMMC_SECTORS = "61071360"
PORT = 27
CHUNK = 1 << 20


def phone(cmd: str, timeout: float = 20.0) -> str:
    return run_command(cmd, timeout=timeout).strip()


def find_partition(name: str) -> str:
    out = phone(f"for p in /sys/class/block/mmcblk1p*; do grep -qx 'PARTNAME={name}' $p/uevent && "
                f"echo $(basename $p) $(cat $p/start) $(cat $p/size); done")
    lines = [ln for ln in out.splitlines() if ln.strip()]
    if len(lines) != 1:
        raise SystemExit(f"write: {len(lines)} partitions named {name!r}: {out!r}")
    dev, start, size = lines[0].split()
    if int(start) < FIRST_ANDROID_SECTOR:
        raise SystemExit(f"write: {name} starts at sector {start}, before the Android area; refusing")
    return f"/dev/{dev}", int(size) * 512


def main() -> int:
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    target, image = sys.argv[1], sys.argv[2]
    size = os.path.getsize(image)

    if target.startswith("/tmp/") and "/" not in target[5:] and ".." not in target:
        dev, room = target, None
    elif target in ALLOWED:
        if phone("cat /sys/class/block/mmcblk1/size") != EMMC_SECTORS:
            raise SystemExit("write: mmcblk1 is not the 950 XL's eMMC")
        mounted = phone("grep '^/dev/mmcblk1' /proc/mounts || true")
        if mounted:
            raise SystemExit(f"write: the eMMC has mounted partitions, refusing:\n{mounted}")
        dev, room = find_partition(target)
        if size > room:
            raise SystemExit(f"write: {image} is {size} bytes, {target} holds {room}")
        phone(f"blockdev --setrw {dev}")
    else:
        raise SystemExit(f"write: {target!r} is neither an allowed partition {sorted(ALLOWED)} nor /tmp/<file>")
    print(f"write: {image} ({size} bytes) -> {dev}" + (f" ({room} bytes)" if room else ""), flush=True)

    tag = "/tmp/write-blk"
    phone(f"killall nc 2>/dev/null; rm -f {tag}.fifo {tag}.sha {tag}.err {tag}.done {tag}.rc; mkfifo {tag}.fifo")
    phone(f"(sha256sum < {tag}.fifo > {tag}.sha) </dev/null >/dev/null 2>&1 &")
    phone(f"((nc -l -p {PORT} < /dev/null | tee {tag}.fifo | dd of={dev} bs=4M conv=fsync 2>{tag}.err;"
          f" echo $? > {tag}.rc); touch {tag}.done) </dev/null >/dev/null 2>&1 &")

    s = None
    for _ in range(40):
        try:
            s = socket.create_connection((HOST, PORT), timeout=5)
            break
        except OSError:
            time.sleep(0.25)
    if s is None:
        raise SystemExit(f"write: nothing listening on {HOST}:{PORT}")
    s.settimeout(120)

    h = hashlib.sha256()
    sent = 0
    t0 = last = time.time()
    with s, open(image, "rb") as f:
        while True:
            chunk = f.read(CHUNK)
            if not chunk:
                break
            s.sendall(chunk)
            h.update(chunk)
            sent += len(chunk)
            now = time.time()
            if now - last >= 10:
                print(f"write: {sent / 2**30:6.2f} / {size / 2**30:.2f} GiB  {sent / (now - t0) / 1e6:5.1f} MB/s",
                      flush=True)
                last = now
        s.shutdown(socket.SHUT_WR)
    local = h.hexdigest()
    print(f"write: sent {sent} bytes in {time.time() - t0:.0f} s", flush=True)

    for _ in range(600):
        if phone(f"test -e {tag}.done && echo y") == "y":
            break
        time.sleep(1)
    streamed = phone(f"cat {tag}.sha").split(" ")[0]
    rc = phone(f"cat {tag}.rc 2>/dev/null")
    err = phone(f"tail -2 {tag}.err")
    print(f"write: phone dd exit {rc or '?'}: {' / '.join(err.splitlines())}", flush=True)
    phone(f"rm -f {tag}.fifo {tag}.sha {tag}.err {tag}.done {tag}.rc")

    phone(f"(head -c {size} {dev} | sha256sum > {tag}.rb; touch {tag}.rbdone) </dev/null >/dev/null 2>&1 &")
    readback = ""
    for _ in range(1200):
        if phone(f"test -e {tag}.rbdone && echo y") == "y":
            readback = phone(f"cat {tag}.rb").split(" ")[0]
            break
        time.sleep(1)
    phone(f"rm -f {tag}.rb {tag}.rbdone")

    print(f"write: sha256 pc        {local}", flush=True)
    print(f"write: sha256 streamed  {streamed or '(none)'}", flush=True)
    print(f"write: sha256 read back {readback or '(none)'}", flush=True)
    ok = rc == "0" and sent == size and local == streamed == readback
    print("write: OK" if ok else "write: FAILED", flush=True)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
