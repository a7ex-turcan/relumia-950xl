"""A webcam pointed at the phone: whole frames of it, so a boot can be watched without a human taking
photos.

    python tools/cam.py [name] [--exposure N] [--index N] [--photo] [--size WxH]

saves captures/<name>.jpg, or with --photo captures/<name>.png (the mean of several frames, for a screen
that holds still: less noise, so small text reads better). The folder is not in git: frames are never
published. Needs opencv-python-headless (in .venv: `python -m venv .venv`, then
`.venv/Scripts/python -m pip install opencv-python-headless`).

Exposure is left to the camera unless explicitly set: a bright screen in a dark room may need about -6.
An exposure that was set stays in the camera's driver after the program ends, so close() hands it back;
a program that ends with os._exit must call close() first.
"""
import argparse
import atexit
from pathlib import Path

import cv2
import numpy as np

OUT = Path(__file__).resolve().parent.parent / "captures"


class Cam:
    def __init__(self, index: int = 0, exposure: float | None = None, size: tuple[int, int] = (1920, 1080),
                 focus: float | None = None):
        self.index = index
        self.focus_set = focus is not None
        atexit.register(self.close)
        self.cap = cv2.VideoCapture(index, cv2.CAP_DSHOW)
        self.cap.set(cv2.CAP_PROP_FRAME_WIDTH, size[0])
        self.cap.set(cv2.CAP_PROP_FRAME_HEIGHT, size[1])
        if exposure is None:
            self.cap.set(cv2.CAP_PROP_AUTO_EXPOSURE, 0.75)      # automatic
        else:
            self.cap.set(cv2.CAP_PROP_AUTO_EXPOSURE, 0.25)      # manual
            self.cap.set(cv2.CAP_PROP_EXPOSURE, exposure)
        if focus is not None:                                   # the webcam's autofocus hunts on a flat
            self.cap.set(cv2.CAP_PROP_AUTOFOCUS, 0)             # phone screen; pin it. DirectShow range is
            self.cap.set(cv2.CAP_PROP_FOCUS, focus)             # usually 0 (far) .. 255 (near), step ~5.
        OUT.mkdir(parents=True, exist_ok=True)
        for _ in range(30):                                     # drop initial dark/unfocused frames
            self.cap.read()

    def frame(self):
        """The picture as it is now, or None."""
        ok, got = False, None
        for _ in range(4):                                      # drop buffered frames
            ok, got = self.cap.read()
        return got if ok else None

    def snap(self, name: str) -> Path | None:
        got = self.frame()
        if got is None:
            return None
        path = OUT / f"{name}.jpg"
        cv2.imwrite(str(path), got, [cv2.IMWRITE_JPEG_QUALITY, 90])
        return path

    def photo(self, name: str, frames: int = 16) -> Path | None:
        """Mean of several frames, lightly sharpened, for still screens and small console text."""
        self.frame()
        got = [f.astype(np.float32) for ok, f in (self.cap.read() for _ in range(frames)) if ok]
        if not got:
            return None
        mean = sum(got) / len(got)
        sharp = cv2.addWeighted(mean, 1.6, cv2.GaussianBlur(mean, (0, 0), 2.0), -0.6, 0)
        path = OUT / f"{name}.png"
        cv2.imwrite(str(path), np.clip(sharp, 0, 255).astype(np.uint8))
        return path

    def close(self) -> None:
        """Hand exposure back to auto and release the camera."""
        if self.cap is None:
            return
        if not self.cap.isOpened():
            self.cap = cv2.VideoCapture(self.index, cv2.CAP_DSHOW)
        self.cap.set(cv2.CAP_PROP_AUTO_EXPOSURE, 0.75)
        if self.focus_set:
            self.cap.set(cv2.CAP_PROP_AUTOFOCUS, 1)            # hand autofocus back
        self.cap.release()
        self.cap = None


def main() -> int:
    ap = argparse.ArgumentParser(description="Capture one frame of the webcam pointed at the phone")
    ap.add_argument("name", nargs="?", default="frame")
    ap.add_argument("--exposure", type=float, help="fixed exposure, e.g. -6 for a bright screen in a dark room")
    ap.add_argument("--index", type=int, default=0, help="which camera")
    ap.add_argument("--photo", action="store_true", help="the mean of sixteen frames, as PNG")
    ap.add_argument("--focus", type=float, help="fixed focus 0 (far)..255 (near); off = autofocus")
    ap.add_argument("--size", default="1920x1080", help="requested frame size WxH")
    args = ap.parse_args()
    w, h = (int(v) for v in args.size.lower().split("x"))
    cam = Cam(args.index, args.exposure, (w, h), args.focus)
    try:
        path = cam.photo(args.name) if args.photo else cam.snap(args.name)
    finally:
        cam.close()
    print(path if path else "no picture: is another program using the camera?")
    return 0 if path else 1


if __name__ == "__main__":
    raise SystemExit(main())
