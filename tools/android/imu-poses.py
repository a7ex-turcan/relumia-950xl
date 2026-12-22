#!/usr/bin/env python3
"""Turn tools/android/root/imu-poses.sh's log into the accelerometer's mount matrix (#13).

  python tools/android/imu-poses.py <log>

Finds the still stretches (|a| steady for 2 s), groups them by the axis gravity falls on, and
prints for each pose the raw mean and the chip axis that reads it. Android's axes: X right,
Y top, Z out of the screen. Face up gives +Z, upright +Y, top-left +X, face down -Z. The
mount matrix M maps chip readings to Android's (a_android = M a_chip), one row per Android
axis, as the mainline Sensors HAL's iio.<device>.mount_matrix setting takes it.
"""
import sys

def main():
    rows = []
    scale = None
    for line in open(sys.argv[1], encoding='utf-8', errors='replace'):
        if line.startswith('accel '):
            scale = float(line.split('scale ')[1].split(';')[0])
            continue
        p = line.split()
        if len(p) >= 4 and p[0].isdigit():
            rows.append([int(v) for v in p[1:4]])
    if not rows or scale is None:
        sys.exit('no samples')
    g = [[v * scale for v in r] for r in rows]
    still = []
    for i in range(len(g) - 4):
        w = g[i:i + 4]
        if all(max(abs(w[k][a] - w[0][a]) for k in range(4)) < 0.6 for a in range(3)):
            still.append(i)
    poses = {}
    for i in still:
        a = g[i]
        ax = max(range(3), key=lambda k: abs(a[k]))
        key = ('xyz'[ax], 1 if a[ax] > 0 else -1)
        poses.setdefault(key, []).append(a)
    for (ax, sign), v in sorted(poses.items()):
        n = len(v)
        mean = [sum(r[k] for r in v) / n for k in range(3)]
        print(f"chip {'+' if sign > 0 else '-'}{ax}: {n:3d} still samples, mean "
              f"{mean[0]:+6.2f} {mean[1]:+6.2f} {mean[2]:+6.2f} m/s^2, |g| "
              f"{sum(m * m for m in mean) ** 0.5:5.2f}")
    print("Match each pose (face up = Android +Z, upright = +Y, top left = +X) to the chip axis"
          " above; that axis's sign goes in the pose's row of the matrix.")

main()
