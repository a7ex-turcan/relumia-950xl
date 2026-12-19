"""Record the desk webcam's microphone (Logitech C920) and look for test tones (#14).

  python tools/mic.py <seconds> [freq Hz ...] [--out captures/x.wav] [--window 0.25]

Records through WASAPI at 48 kHz, saves a WAV under captures/ (gitignored: it is the
room's sound; delete it after use) and prints, per window, the level of each frequency
asked for (Goertzel, dB re full scale) and the window's overall RMS. The owner OK'd
recording with this microphone for the loudspeaker tests (19 Dec 2026).
Needs `pip install sounddevice numpy` in .venv.
"""
import argparse
import math
import os
import sys
import time
import wave

import numpy as np
import sounddevice as sd


def find_c920():
    for i, d in enumerate(sd.query_devices()):
        if d["max_input_channels"] > 0 and "C920" in d["name"] and \
                sd.query_hostapis(d["hostapi"])["name"] == "Windows WASAPI":
            return i
    sys.exit("no C920 microphone (WASAPI) found")


def goertzel_db(x, f, rate):
    n = len(x)
    k = 2 * math.cos(2 * math.pi * f / rate)
    s1 = s2 = 0.0
    for v in x:
        s0 = v + k * s1 - s2
        s2, s1 = s1, s0
    p = s1 * s1 + s2 * s2 - k * s1 * s2
    amp = 2 * math.sqrt(max(p, 0)) / n
    return 20 * math.log10(max(amp, 1e-9))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("seconds", type=float)
    ap.add_argument("freqs", type=float, nargs="*")
    ap.add_argument("--out", default=None)
    ap.add_argument("--window", type=float, default=0.25)
    a = ap.parse_args()
    rate = 48000
    dev = find_c920()
    print(f"recording {a.seconds} s from device {dev} at {time.strftime('%H:%M:%S')}", flush=True)
    rec = sd.rec(int(a.seconds * rate), samplerate=rate, channels=1, dtype="float32", device=dev)
    sd.wait()
    x = rec[:, 0].astype(np.float64)
    x -= x.mean()
    out = a.out or os.path.join("captures", time.strftime("mic-%Y%m%d-%H%M%S.wav"))
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with wave.open(out, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes((np.clip(x, -1, 1) * 32767).astype("<i2").tobytes())
    print(f"saved {out}")
    n = int(a.window * rate)
    head = "   t      rms" + "".join(f"  {f:>7.0f}Hz" for f in a.freqs)
    print(head)
    for k in range(0, len(x) - n + 1, n):
        s = x[k:k + n]
        rms = 20 * math.log10(max(math.sqrt(float(np.mean(s * s))), 1e-9))
        cols = "".join(f"  {goertzel_db(s, f, rate):9.1f}" for f in a.freqs)
        print(f"{k / rate:5.2f}  {rms:7.1f}{cols}")


if __name__ == "__main__":
    main()
