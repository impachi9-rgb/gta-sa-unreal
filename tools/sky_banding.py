"""Measures banding of the sky gradient in a frame (bug 156, docs/notes/sky-dither.ru.md).

A gradient quantised to 8 bits without dithering is a stack of flat bands: inside a band every
pixel of a row has the same value, and the value changes from one row to the next in whole
steps across the full width. A dithered gradient mixes the two neighbouring values in every row.

For a rectangle of sky (default: the frame's top quarter, minus the HUD corner) the script
reports per channel:
  mixed   - share of rows in which pixels take more than one value (dithered: near 1);
  edges   - rows where the row's dominant value steps from the previous row's (band edges);
  band    - mean run length in rows between edges (the band width a viewer sees).

    python tools/sky_banding.py frame.png [frame2.png ...] [--box x0,y0,x1,y1] [--highpass out.png]
"""
import argparse
from collections import Counter

from PIL import Image, ImageFilter


def measure(path, box, highpass):
    image = Image.open(path).convert("RGB")
    width, height = image.size
    if box is None:
        box = (int(width * 0.05), int(height * 0.02), int(width * 0.70), int(height * 0.25))
    region = image.crop(box)
    w, h = region.size
    pixels = region.load()
    result = []
    for channel in range(3):
        mixed = 0
        dominant = []
        for y in range(h):
            counts = Counter(pixels[x, y][channel] for x in range(w))
            value, count = counts.most_common(1)[0]
            if count < w * 0.98:
                mixed += 1
            dominant.append(value)
        edges = sum(1 for a, b in zip(dominant, dominant[1:]) if a != b)
        result.append((mixed / h, edges, h / (edges + 1)))
    if highpass:
        red = region.getchannel(0)
        low = red.filter(ImageFilter.GaussianBlur(12))
        out = Image.eval(Image.merge("RGB", (red, low, low)), lambda v: v)
        hp = Image.new("L", region.size)
        a, b = red.load(), low.load()
        hpp = hp.load()
        for y in range(h):
            for x in range(w):
                hpp[x, y] = max(0, min(255, (a[x, y] - b[x, y]) * 30 + 128))
        hp.save(highpass)
    return box, result


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("frames", nargs="+")
    parser.add_argument("--box")
    parser.add_argument("--highpass")
    args = parser.parse_args()
    box = tuple(int(v) for v in args.box.split(",")) if args.box else None
    for index, path in enumerate(args.frames):
        out = None
        if args.highpass:
            out = args.highpass.replace(".png", f"-{index}.png")
        used, result = measure(path, box, out)
        text = "  ".join(f"{c}: mixed {m:.2f} edges {e} band {b:.1f}px" for c, (m, e, b) in zip("RGB", result))
        print(f"{path} box={used}\n  {text}")


if __name__ == "__main__":
    main()
