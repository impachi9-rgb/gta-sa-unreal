"""Measures how continuous the wires in a frame are (ADR 0203, phone-wire AA).

A wire against the sky is a thin line darker than the sky around it. In a region of the frame
(--roi, preferably sky behind the wires) the tool takes each pixel's luminance against the median
of its column over --window pixels (a line a few pixels thick does not move that median) and marks
the pixels at least --threshold darker: the wire mask. The mask's 8-connected pieces are the wire
as the frame draws it: one long piece per wire when it is unbroken, a row of short dashes when it
breaks up.

Per frame it prints:
  wire px     pixels in the mask
  pieces      pieces of at least 3 pixels
  unbroken    share of the mask's pixels in pieces at least --long pixels wide (the main number:
              1.0 is every wire whole across that width, near 0 is dashes)
  longest     the widest piece, in pixels
  columns     share of the region's columns where some wire is drawn

    python tools/wire_continuity.py --roi 0,0,2560,500 build/original-frames/wire-aa/*.png
    python tools/wire_continuity.py --roi 0,0,2560,500 --json out.json a.png b.png

Reads the frames, never writes them. Needs numpy and Pillow.
"""
import argparse
import json
from collections import deque
from pathlib import Path

import numpy as np


def luminance(rgb):
    rgb = rgb.astype(np.float32)
    return 0.2126 * rgb[..., 0] + 0.7152 * rgb[..., 1] + 0.0722 * rgb[..., 2]


def column_median(values, window):
    """Each pixel's median over its column, window pixels centred on it (edges clamped)."""
    half = window // 2
    padded = np.pad(values, ((half, half), (0, 0)), mode="edge")
    stack = np.stack([padded[offset:offset + values.shape[0]] for offset in range(window)])
    return np.median(stack, axis=0)


def wire_mask(rgb, window, threshold):
    lum = luminance(rgb)
    return column_median(lum, window) - lum >= threshold


def pieces(mask):
    """(pixel count, horizontal extent) of each 8-connected piece of the mask."""
    height, width = mask.shape
    seen = np.zeros(mask.shape, dtype=bool)
    found = []
    for start in zip(*np.nonzero(mask)):
        if seen[start]:
            continue
        seen[start] = True
        queue = deque([start])
        count, low, high = 0, start[1], start[1]
        while queue:
            y, x = queue.popleft()
            count += 1
            low, high = min(low, x), max(high, x)
            for dy in (-1, 0, 1):
                for dx in (-1, 0, 1):
                    ny, nx = y + dy, x + dx
                    if 0 <= ny < height and 0 <= nx < width and mask[ny, nx] and not seen[ny, nx]:
                        seen[ny, nx] = True
                        queue.append((ny, nx))
        found.append((count, high - low + 1))
    return found


def measure(rgb, window=9, threshold=6.0, long=100):
    mask = wire_mask(rgb, window, threshold)
    found = [piece for piece in pieces(mask) if piece[0] >= 3]
    total = sum(count for count, _extent in found)
    unbroken = sum(count for count, extent in found if extent >= long)
    return {
        "wire_px": int(total),
        "pieces": len(found),
        "unbroken": round(unbroken / total, 4) if total else 0.0,
        "longest": int(max((extent for _count, extent in found), default=0)),
        "columns": round(float(mask.any(axis=0).mean()), 4),
    }


def main():
    from PIL import Image
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("frames", nargs="+", type=Path)
    parser.add_argument("--roi", help="x0,y0,x1,y1 in pixels (default: the whole frame)")
    parser.add_argument("--window", type=int, default=9, help="column median window, pixels (odd)")
    parser.add_argument("--threshold", type=float, default=6.0, help="darker than the sky by, 0-255 luminance")
    parser.add_argument("--long", type=int, default=100, help="a piece this wide (px) counts as unbroken")
    parser.add_argument("--json", type=Path, help="also write the results here")
    parser.add_argument("--mask-dir", type=Path, help="write each frame's wire mask here as a PNG")
    arguments = parser.parse_args()
    results = {}
    print(f"{'frame':48s} {'wire px':>8s} {'pieces':>7s} {'unbroken':>9s} {'longest':>8s} {'columns':>8s}")
    for frame in arguments.frames:
        rgb = np.array(Image.open(frame).convert("RGB"))
        if arguments.roi:
            x0, y0, x1, y1 = (int(value) for value in arguments.roi.split(","))
            rgb = rgb[y0:y1, x0:x1]
        result = measure(rgb, arguments.window, arguments.threshold, arguments.long)
        results[str(frame)] = result
        print(f"{frame.name:48s} {result['wire_px']:8d} {result['pieces']:7d} {result['unbroken']:9.3f} "
              f"{result['longest']:8d} {result['columns']:8.3f}")
        if arguments.mask_dir:
            arguments.mask_dir.mkdir(parents=True, exist_ok=True)
            mask = wire_mask(rgb, arguments.window, arguments.threshold)
            Image.fromarray((mask * 255).astype(np.uint8)).save(arguments.mask_dir / f"{frame.stem}-mask.png")
    if arguments.json:
        arguments.json.write_text(json.dumps({"roi": arguments.roi, "window": arguments.window,
                                              "threshold": arguments.threshold, "long": arguments.long,
                                              "frames": results}, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
