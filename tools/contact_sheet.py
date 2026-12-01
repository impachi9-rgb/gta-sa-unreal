"""Joins captured frames into one picture (a grid), to look at a burst or a before/after pair at once.

    python tools/contact_sheet.py out.png a.png b.png c.png d.png [--columns 2] [--width 1280]
    python tools/contact_sheet.py out.png "build/package-check/.../Screenshots/Gun_burst_*.png"
    python tools/contact_sheet.py out.png a.png --crop x0,y0,x1,y1   (the same crop of every frame)
"""
import argparse
import glob
import math

from PIL import Image


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("output")
    parser.add_argument("frames", nargs="+")
    parser.add_argument("--columns", type=int, default=2)
    parser.add_argument("--width", type=int, default=1280, help="width of the sheet in pixels")
    parser.add_argument("--crop", default="", help="x0,y0,x1,y1 cut from every frame first")
    args = parser.parse_args()
    paths = []
    for pattern in args.frames:
        found = sorted(glob.glob(pattern))
        paths.extend(found if found else [pattern])
    images = [Image.open(p).convert("RGB") for p in paths]
    if args.crop:
        box = tuple(int(v) for v in args.crop.split(","))
        images = [im.crop(box) for im in images]
    columns = min(args.columns, len(images))
    rows = math.ceil(len(images) / columns)
    w, h = images[0].size
    sheet = Image.new("RGB", (w * columns, h * rows))
    for i, im in enumerate(images):
        sheet.paste(im.resize((w, h)), ((i % columns) * w, (i // columns) * h))
    scale = args.width / sheet.width
    sheet.resize((args.width, max(1, round(sheet.height * scale)))).save(args.output)
    print(f"{len(images)} frames -> {args.output}")


if __name__ == "__main__":
    main()
