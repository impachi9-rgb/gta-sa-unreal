"""Pixel difference of pairs of frames (A/B runs of tools/port_ab_frames.ps1 or two packages).

For each pair: the mean absolute difference over RGB (0-255), the largest one, and the share of
pixels that differ by more than --threshold in any channel. Two runs of one binary give the noise
floor to compare against (the frames of an off-screen run are not bit-stable: TAA, streaming).

    python tools/frame_diff.py a.png b.png [c.png d.png ...] [--threshold 8]
"""
import argparse
import sys

import numpy as np
from PIL import Image


def diff(a, b, threshold):
    x = np.asarray(Image.open(a).convert("RGB"), dtype=np.int16)
    y = np.asarray(Image.open(b).convert("RGB"), dtype=np.int16)
    if x.shape != y.shape:
        return None
    d = np.abs(x - y)
    return float(d.mean()), int(d.max()), float((d.max(axis=2) > threshold).mean() * 100.0)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("frames", nargs="+")
    parser.add_argument("--threshold", type=int, default=8)
    args = parser.parse_args()
    if len(args.frames) % 2:
        sys.exit("frames come in pairs")
    for a, b in zip(args.frames[::2], args.frames[1::2]):
        r = diff(a, b, args.threshold)
        if r is None:
            print(f"{a} | {b}: sizes differ")
        else:
            print(f"{a} | {b}: mean {r[0]:.3f}, max {r[1]}, > {args.threshold}: {r[2]:.3f} %")


if __name__ == "__main__":
    main()
