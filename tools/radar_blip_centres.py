"""Measure one radar blip's pixel centre across PNGs from -SaCaptureBurst.

    python tools/radar_blip_centres.py <folder> <capture> --region 80,520,180,620 --colour 32,240,64

Choose a rectangle that contains the blip throughout the burst and a distinctive RGB colour
sampled from the sprite. A pixel matches when each channel is within --tolerance of the target.
Pixels closer to the target get more weight. A similarly coloured object in the rectangle can
bias the result. Inspect the frames and narrow the rectangle or tolerance if necessary.
"""
import argparse
import csv
import glob
from pathlib import Path
import sys

import numpy as np
from PIL import Image


def measure(pixels, colour, tolerance):
    """Return local centre coordinates (pixel centres at n + 0.5) and the pixel count."""
    distance = np.max(np.abs(pixels - colour), axis=2)
    weights = np.maximum(0, tolerance + 1 - distance)
    total = weights.sum()
    if not total:
        return None
    x = weights.sum(axis=0) @ (np.arange(weights.shape[1]) + 0.5) / total
    y = weights.sum(axis=1) @ (np.arange(weights.shape[0]) + 0.5) / total
    return x, y, int(np.count_nonzero(weights))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("folder", type=Path)
    parser.add_argument("capture")
    parser.add_argument("--region", required=True, metavar="X0,Y0,X1,Y1",
                        help="pixel rectangle with the right and bottom edges excluded")
    parser.add_argument("--colour", required=True, metavar="R,G,B", help="target colour (0–255 per channel)")
    parser.add_argument("--tolerance", type=int, default=24, help="maximum difference per channel (default: 24)")
    args = parser.parse_args()
    try:
        x0, y0, x1, y1 = map(int, args.region.split(","))
        red, green, blue = map(int, args.colour.split(","))
    except ValueError:
        parser.error("use integer coordinates x0,y0,x1,y1 and colour r,g,b")
    if not (0 <= x0 < x1 and 0 <= y0 < y1):
        parser.error("the region must have nonnegative coordinates and positive area")
    if any(not 0 <= value <= 255 for value in (red, green, blue, args.tolerance)):
        parser.error("colour channels and tolerance must be between 0 and 255")

    frames = []
    for path in args.folder.glob(glob.escape(args.capture) + "_burst_*.png"):
        suffix = path.stem.rsplit("_", 1)[-1]
        if suffix.isascii() and suffix.isdecimal():
            frames.append((int(suffix), path))
    if not frames:
        parser.error(f"no burst PNGs named {args.capture}_burst_NN.png in {args.folder}")

    colour = np.array((red, green, blue), dtype=np.int16)
    region = (x0, y0, x1, y1)
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow(("frame", "image", "x", "y", "matching_pixels"))
    size = None
    missing = 0
    for frame, path in sorted(frames):
        with Image.open(path) as image:
            if size is not None and image.size != size:
                parser.error(f"{path.name}: size differs from the first frame")
            size = image.size
            if x1 > image.width or y1 > image.height:
                parser.error(f"{path.name}: region lies outside the {image.width}x{image.height} frame")
            pixels = np.asarray(image.crop(region).convert("RGB"), dtype=np.int16)
        centre = measure(pixels, colour, args.tolerance)
        if centre is None:
            writer.writerow((frame, path.name, "", "", 0))
            missing += 1
        else:
            x, y, count = centre
            writer.writerow((frame, path.name, f"{x0 + x:.4f}", f"{y0 + y:.4f}", count))
    if missing:
        print(f"no matching pixels in {missing} of {len(frames)} frames", file=sys.stderr)
    return int(missing != 0)


if __name__ == "__main__":
    sys.exit(main())
