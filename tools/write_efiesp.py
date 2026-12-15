#!/usr/bin/env python3
"""Write an EFIESP image to the Lumia 950 XL's eMMC from its RAM-only Linux shell (172.16.43.1).

This route replaces the W10M -> WPinternals flash-mode round trip for the 16 MiB EFIESP only.
The image must come from tools/linux/repack-efiesp.sh, which keeps the Windows Loader path,
its BCD and SbcpFlightPolicy.p7b byte-identical, so W10M stays bootable.

Guards, in order (any failure stops before the write):
  1. the image is exactly the partition size, and its SHA-256 is printed;
  2. it is pushed to /tmp and its SHA-256 is checked on the phone;
  3. exactly one partition has PARTNAME=EFIESP; its start sector and size match the GPT
     recorded in the Step 4 backup (286720, 32768 sectors); it is not mounted;
  4. the partition's current SHA-256 equals --expect-current (the image believed live);
  5. dd with conv=fsync, then drop caches and re-read the partition: SHA-256 must equal the image.
It never reboots the phone.

Usage:
    MSYS_NO_PATHCONV=1 .venv/Scripts/python tools/write_efiesp.py <image> --expect-current <sha256>
"""
import argparse
import hashlib
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from shell import run_command  # noqa: E402
from push import push  # noqa: E402

START, SECTORS = 286720, 32768  # EFIESP in this unit's GPT (backups/950xl-2026-12-15-linux)
REMOTE = "/tmp/efiesp-new.img"


def sh(cmd: str, timeout: float = 60) -> str:
    out = run_command(cmd, timeout=timeout)
    return out.replace("__RELUMIA950XL_END__", "").strip()


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("image")
    ap.add_argument("--expect-current", required=True, help="SHA-256 the live EFIESP must have now")
    a = ap.parse_args()

    data = open(a.image, "rb").read()
    want = hashlib.sha256(data).hexdigest()
    print(f"image  {a.image}  {len(data)} bytes  sha256={want}")
    if len(data) != SECTORS * 512:
        print(f"REFUSE: image is {len(data)} bytes, EFIESP is {SECTORS * 512}")
        return 2

    dev = sh("for p in /sys/class/block/mmcblk1p*; do grep -qx 'PARTNAME=EFIESP' $p/uevent && basename $p; done")
    parts = dev.split()
    if len(parts) != 1:
        print(f"REFUSE: PARTNAME=EFIESP matched {parts!r}")
        return 2
    part = parts[0]
    geo = sh(f"cat /sys/class/block/{part}/start /sys/class/block/{part}/size").split()
    print(f"target /dev/{part}  start={geo[0]} sectors={geo[1]}")
    if geo != [str(START), str(SECTORS)]:
        print(f"REFUSE: geometry {geo} != [{START}, {SECTORS}]")
        return 2
    if sh(f"grep -c '^/dev/{part} ' /proc/mounts") != "0":
        print("REFUSE: partition is mounted")
        return 2

    cur = sh(f"sha256sum /dev/{part} | cut -d' ' -f1")
    print(f"live   sha256={cur}")
    if cur != a.expect_current:
        print(f"REFUSE: live EFIESP is not the expected {a.expect_current}")
        return 2
    if cur == want:
        print("already live: nothing to write")
        return 0

    push(a.image, REMOTE)
    got = sh(f"sha256sum {REMOTE} | cut -d' ' -f1")
    if got != want:
        print(f"REFUSE: pushed copy sha256={got}")
        return 2

    print(f"writing /dev/{part} ...")
    # busybox blockdev takes one device per call; dump_block.py leaves what it read set ro
    ro = sh(f"blockdev --setrw /dev/mmcblk1; blockdev --setrw /dev/{part}; blockdev --getro /dev/mmcblk1; blockdev --getro /dev/{part}").split()
    if ro != ["0", "0"]:
        print(f"REFUSE: could not make the device writable (getro: {ro})")
        return 2
    print(sh(f"dd if={REMOTE} of=/dev/{part} bs=1048576 conv=fsync 2>&1; sync", timeout=120))
    back = sh(f"blockdev --flushbufs /dev/{part}; echo 3 > /proc/sys/vm/drop_caches; sha256sum /dev/{part} | cut -d' ' -f1", timeout=60)
    print(f"read back sha256={back}")
    if back != want:
        print("MISMATCH after write: EFIESP is not the intended image. Do NOT reboot; re-run or restore.")
        return 1
    sh(f"rm -f {REMOTE}")
    print("OK: EFIESP written and verified")
    return 0


if __name__ == "__main__":
    sys.exit(main())
