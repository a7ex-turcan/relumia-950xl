"""Straighten and enlarge the 950 XL's screen in a desk-camera frame (C920, 1920x1080, 17 Dec).

Usage: .venv/Scripts/python tools/cam-crop.py <in.png> <out.png> [angle] [cx cy w h]
angle: how far the phone is turned, negative = clockwise (default -41); the frame is turned back by it;
cx cy w h: the screen's centre and size in the frame (default 1150 610 330 540). Output 3x enlarged.
"""
import sys
import cv2
src, dst = sys.argv[1], sys.argv[2]
ang = float(sys.argv[3]) if len(sys.argv) > 3 else -41.0
cx, cy, w, h = (map(int, sys.argv[4:8]) if len(sys.argv) > 7 else (1150, 610, 330, 540))
im = cv2.imread(src)
M = cv2.getRotationMatrix2D((cx, cy), -ang, 1.0)
rot = cv2.warpAffine(im, M, (im.shape[1], im.shape[0]), flags=cv2.INTER_CUBIC)
crop = rot[cy - h // 2:cy + h // 2, cx - w // 2:cx + w // 2]
crop = cv2.resize(crop, None, fx=3, fy=3, interpolation=cv2.INTER_CUBIC)
cv2.imwrite(dst, crop)
print(dst, crop.shape)
