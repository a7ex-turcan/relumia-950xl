"""Desk-camera frames at an interval, for watching a boot (17 Dec): each frame goes to
captures/<prefix>-NNN.jpg, with the frame's mean brightness printed, so a screen that goes dark or
lights up shows in the numbers. The C920 frames only the 950 XL (tools/cam-crop.py turns a frame
upright to read the console).

Usage: .venv/Scripts/python tools/cam-seq.py <prefix under captures/> <seconds> <interval s>
    e.g. tools/cam-seq.py boot1/f 300 3      (make captures/boot1/ first)
"""
import sys
import time

sys.path.insert(0, "tools")
from cam import Cam  # noqa: E402

prefix, total, step = sys.argv[1], float(sys.argv[2]), float(sys.argv[3])
cam = Cam(exposure=-6)
t0 = time.time()
n = 0
try:
    while time.time() - t0 < total:
        f = cam.frame()
        if f is not None:
            p = cam.snap(f"{prefix}-{n:03d}")
            print(f"{time.time() - t0:6.1f}s  lum={float(f.mean()):6.2f}  {p.name if p else '-'}", flush=True)
            n += 1
        time.sleep(step)
finally:
    cam.close()
