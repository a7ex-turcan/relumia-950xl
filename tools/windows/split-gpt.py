#!/usr/bin/env python3
"""Read the GPT of a raw eMMC image (read-only) and copy partitions out of it as separate files.

    python -I tools/windows/split-gpt.py <image> <out dir> [--skip NAME ...]

The output folder gets:
  - partitions.txt: index, name, first/last LBA, size and SHA-256 of every partition
  - gpt-primary.bin (LBA 0-33) and gpt-backup.bin (the last 33 sectors)
  - <NAME>.bin for every partition not named with --skip (e.g. skip MainOS, Data, MMOS: the big ones
    stay inside the full image)
  - SHA256SUMS for all files written

Everything written here is unit-specific (GPT GUIDs, calibration, provisioning): keep it in
backups/ (gitignored) and never commit it.
"""
import argparse
import hashlib
import os
import struct
import zlib

SECTOR = 512
CHUNK = 1 << 20


def read_at(f, off, n):
    f.seek(off)
    b = f.read(n)
    if len(b) != n:
        raise IOError(f"short read at {off}")
    return b


def copy_range(f, off, size, dst):
    h = hashlib.sha256()
    out = open(dst, "wb") if dst else None
    try:
        f.seek(off)
        left = size
        while left:
            b = f.read(min(CHUNK, left))
            if not b:
                raise IOError(f"short read at {off + size - left}")
            h.update(b)
            if out:
                out.write(b)
            left -= len(b)
    finally:
        if out:
            out.close()
    return h.hexdigest()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("image")
    ap.add_argument("out")
    ap.add_argument("--skip", nargs="*", default=[])
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    total = os.path.getsize(a.image)
    sums = []
    with open(a.image, "rb") as f:
        hdr = read_at(f, SECTOR, 92)
        if hdr[:8] != b"EFI PART":
            raise SystemExit("no GPT header at LBA 1")
        hsize = struct.unpack_from("<I", hdr, 12)[0]
        hfull = bytearray(read_at(f, SECTOR, hsize))
        crc = struct.unpack_from("<I", hfull, 16)[0]
        hfull[16:20] = b"\0\0\0\0"
        if zlib.crc32(hfull) & 0xFFFFFFFF != crc:
            raise SystemExit("GPT header CRC mismatch")
        ent_lba, n_ent, ent_size, ent_crc = struct.unpack_from("<QIII", hdr, 72)
        table = read_at(f, ent_lba * SECTOR, n_ent * ent_size)
        if zlib.crc32(table) & 0xFFFFFFFF != ent_crc:
            raise SystemExit("GPT entry array CRC mismatch")

        for name, off, size in (("gpt-primary.bin", 0, 34 * SECTOR),
                                ("gpt-backup.bin", total - 33 * SECTOR, 33 * SECTOR)):
            sums.append((copy_range(f, off, size, os.path.join(a.out, name)), name))

        rows = []
        for i in range(n_ent):
            e = table[i * ent_size:(i + 1) * ent_size]
            if e[:16] == b"\0" * 16:
                continue
            first, last = struct.unpack_from("<QQ", e, 32)
            name = e[56:128].decode("utf-16-le").rstrip("\0")
            size = (last - first + 1) * SECTOR
            dst = None if name in a.skip else os.path.join(a.out, f"{name}.bin")
            digest = copy_range(f, first * SECTOR, size, dst)
            if dst:
                sums.append((digest, f"{name}.bin"))
            rows.append(f"{i + 1:3d} {name:18s} {first:10d} {last:10d} {size:13d} {digest}"
                        f"{'  (in full image only)' if not dst else ''}")
            print(rows[-1], flush=True)

    with open(os.path.join(a.out, "partitions.txt"), "w", newline="\n") as p:
        p.write(f"# {os.path.basename(a.image)}: {total} bytes, {len(rows)} partitions\n")
        p.write("#  n name               first_lba   last_lba         bytes sha256\n")
        p.write("\n".join(rows) + "\n")
    with open(os.path.join(a.out, "SHA256SUMS"), "w", newline="\n") as s:
        s.writelines(f"{d}  {n}\n" for d, n in sums)
    print(f"wrote {len(sums)} files to {a.out}")


if __name__ == "__main__":
    main()
