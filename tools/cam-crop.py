"""Make the 950 XL's console upright in a desk-camera frame (C920, 1920x1080, 17 Dec).

Usage: .venv/Scripts/python tools/cam-crop.py <in.png> <out.png> [cw|ccw|<degrees> [cx cy w h]]
cw (default): the camera's current framing, where the phone fills the frame with its top at the left;
the frame turns 90 degrees clockwise, nothing cropped. <degrees>: an older framing where the phone lay
turned (negative = clockwise; the frame turns back by it), cropped to cx cy w h and enlarged 3x.
"""
import sys
import cv2

src, dst = sys.argv[1], sys.argv[2]
mode = sys.argv[3] if len(sys.argv) > 3 else "cw"
im = cv2.imread(src)
if mode in ("cw", "ccw"):
    out = cv2.rotate(im, cv2.ROTATE_90_CLOCKWISE if mode == "cw" else cv2.ROTATE_90_COUNTERCLOCKWISE)
else:
    ang = float(mode)
    cx, cy, w, h = (map(int, sys.argv[4:8]) if len(sys.argv) > 7 else (1150, 610, 330, 540))
    M = cv2.getRotationMatrix2D((cx, cy), -ang, 1.0)
    rot = cv2.warpAffine(im, M, (im.shape[1], im.shape[0]), flags=cv2.INTER_CUBIC)
    out = rot[cy - h // 2:cy + h // 2, cx - w // 2:cx + w // 2]
    out = cv2.resize(out, None, fx=3, fy=3, interpolation=cv2.INTER_CUBIC)
cv2.imwrite(dst, out)
print(dst, out.shape)
