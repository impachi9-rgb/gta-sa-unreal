"""Pixel difference of pairs of frames (A/B runs of tools/port_ab_frames.ps1 or two packages).

For each pair: the mean absolute difference over RGB (0-255), the largest one, and the share of
pixels that differ by more than --threshold in any channel. Two runs of one binary give the noise
floor to compare against (the frames of an off-screen run are not bit-stable: TAA, streaming).

    python tools/frame_diff.py a.png b.png [c.png d.png ...] [--threshold 8] [--region x0,y0,x1,y1]
"""
import argparse
import sys

import numpy as np
from PIL import Image


def parse_region(value):
    """Parse a pixel rectangle with exclusive right and bottom edges."""
    try:
        x0, y0, x1, y1 = (int(part) for part in value.split(","))
    except ValueError:
        raise argparse.ArgumentTypeError("region must be four integers: x0,y0,x1,y1") from None
    if not (0 <= x0 < x1 and 0 <= y0 < y1):
        raise argparse.ArgumentTypeError("region must have nonnegative coordinates and positive area")
    return x0, y0, x1, y1


def diff(a, b, threshold, region=None):
    x = np.asarray(Image.open(a).convert("RGB"), dtype=np.int16)
    y = np.asarray(Image.open(b).convert("RGB"), dtype=np.int16)
    if x.shape != y.shape:
        return None
    if region is not None:
        x0, y0, x1, y1 = region
        height, width = x.shape[:2]
        if x1 > width or y1 > height:
            raise ValueError(f"region lies outside the {width}x{height} frames")
        x, y = x[y0:y1, x0:x1], y[y0:y1, x0:x1]
    delta = y - x
    d = np.abs(delta)
    stats = float(d.mean()), int(d.max()), float((d.max(axis=2) > threshold).mean() * 100.0)
    if region is None:
        return stats
    return (*stats, delta.mean(axis=(0, 1)))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("frames", nargs="+")
    parser.add_argument("--threshold", type=int, default=8)
    parser.add_argument("--region", type=parse_region, metavar="X0,Y0,X1,Y1",
                        help="compare a pixel rectangle and report signed RGB and luma changes")
    args = parser.parse_args()
    if len(args.frames) % 2:
        sys.exit("frames come in pairs")
    for a, b in zip(args.frames[::2], args.frames[1::2]):
        try:
            result = diff(a, b, args.threshold, args.region)
        except ValueError as exc:
            parser.error(f"{a} | {b}: {exc}")
        if result is None:
            print(f"{a} | {b}: sizes differ")
            continue
        mean, maximum, percent = result[:3]
        output = f"{a} | {b}: mean {mean:.3f}, max {maximum}, > {args.threshold}: {percent:.3f} %"
        if args.region is not None:
            rgb = result[3]
            luma = rgb @ (0.299, 0.587, 0.114)
            coords = ",".join(str(coord) for coord in args.region)
            rgb_text = " ".join(f"{channel:+.3f}" for channel in rgb)
            output += f"; region {coords}, dRGB {rgb_text}, dLuma {luma:+.3f} (B - A)"
        print(output)


if __name__ == "__main__":
    main()
