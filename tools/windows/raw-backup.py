#!/usr/bin/env python3
"""Raw-copy a whole disk (the phone's eMMC in USB Mass Storage Mode) to an image file, then verify.

    python -I tools/windows/raw-backup.py <disk-number> <expected-bytes> <out.img> <status.txt>

Must run elevated (opens \\\\.\\PhysicalDriveN). Pass 1 copies the device into <out.img> while hashing the
stream; then <out.img> is re-hashed from the PC disk; pass 2 re-reads the whole device and hashes it again.
All three SHA-256 must match. Progress and results are appended to <status.txt>.
"""
import hashlib
import os
import sys
import time

CHUNK = 1 << 20  # 1 MiB, a multiple of the 512-byte sector


def log(status, msg):
    with open(status, "a", encoding="utf-8") as f:
        f.write(f"[{time.strftime('%H:%M:%S')}] {msg}\n")


def read_device(dev, size, status, label, sink=None):
    h = hashlib.sha256()
    done, t0, next_report = 0, time.time(), 1 << 30
    with open(dev, "rb", buffering=0) as src:
        while done < size:
            buf = src.read(min(CHUNK, size - done))
            if not buf:
                raise IOError(f"short read at {done}")
            h.update(buf)
            if sink:
                sink.write(buf)
            done += len(buf)
            if done >= next_report or done == size:
                rate = done / max(time.time() - t0, 0.001) / 1e6
                log(status, f"{label}: {done / 1e9:6.2f} / {size / 1e9:.2f} GB  {rate:5.1f} MB/s")
                next_report += 1 << 30
    return h.hexdigest()


def main():
    disk, size, out, status = int(sys.argv[1]), int(sys.argv[2]), sys.argv[3], sys.argv[4]
    dev = rf"\\.\PhysicalDrive{disk}"
    if os.path.exists(out):
        log(status, f"ABORT: {out} already exists")
        sys.exit(2)
    log(status, f"pass 1: {dev} -> {out} ({size} bytes)")
    with open(out, "wb") as sink:
        h1 = read_device(dev, size, status, "pass 1", sink)
    log(status, f"pass 1 sha256 {h1}")
    h = hashlib.sha256()
    with open(out, "rb") as f:
        while buf := f.read(8 * CHUNK):
            h.update(buf)
    hf = h.hexdigest()
    log(status, f"file   sha256 {hf}  size {os.path.getsize(out)}")
    h2 = read_device(dev, size, status, "pass 2")
    log(status, f"pass 2 sha256 {h2}")
    ok = h1 == hf == h2 and os.path.getsize(out) == size
    log(status, "VERIFIED OK" if ok else "MISMATCH")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
