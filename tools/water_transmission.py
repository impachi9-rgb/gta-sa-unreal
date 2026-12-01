"""How much of what lies behind the water shows through it, from a pair of frames of one camera:
one with the water (on) and one without it (off: the port's -SaNoWater, the original's "nowater"
frame of tools/capture_original.ps1).

Behind the water pixel values change from column to column (the seabed, its holes, the pier's
legs); through the water the same changes come out scaled by the transmission t, plus the water's
own colour: on = t * off + c. For each band of rows the script fits that line over the columns
(per channel, least squares) and prints t where the background varies enough to measure it.
A blend in the display's byte space gives t = (1 - a0)(1 - a1) for the two films of
CWaterLevel's flat water (vertex alphas 225 and 120: 0.0623); the same blend in linear light gives
a visibly larger t in display bytes (about 0.11 for a dark leg against the sky).

    python tools/water_transmission.py on.png off.png [--rows 340:460:8] [--cols 0:1280]
        [--crop x0,y0,x1,y1]   (a part of a larger picture, such as one panel of a contact sheet)

Prints one line per band: rows, the background's spread, t for red, green and blue, and the median.
"""
import argparse

import numpy as np
from PIL import Image


def load(path, crop):
    image = Image.open(path).convert('RGB')
    if crop:
        image = image.crop(crop)
    return np.asarray(image).astype(np.float64)


def span(text, limit):
    parts = [int(p) if p else None for p in text.split(':')]
    start, stop = parts[0] or 0, parts[1] if len(parts) > 1 and parts[1] is not None else limit
    step = parts[2] if len(parts) > 2 and parts[2] else 8
    return start, min(stop, limit), step


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('on')
    parser.add_argument('off')
    parser.add_argument('--rows', default='')
    parser.add_argument('--cols', default='')
    parser.add_argument('--crop', default='')
    parser.add_argument('--min-spread', type=float, default=12.0)
    args = parser.parse_args()
    crop = tuple(int(v) for v in args.crop.split(',')) if args.crop else None
    on, off = load(args.on, crop), load(args.off, crop)
    if on.shape != off.shape:
        raise SystemExit(f'the frames differ in size: {on.shape} and {off.shape}')
    height, width = on.shape[:2]
    r0, r1, step = span(args.rows or f'0:{height}:8', height)
    c0, c1, _ = span(args.cols or f'0:{width}', width)
    medians = []
    for y in range(r0, r1, step):
        a = on[y:y + step, c0:c1].reshape(-1, 3)
        b = off[y:y + step, c0:c1].reshape(-1, 3)
        spread = b.std(axis=0)
        values = []
        for ch in range(3):
            if spread[ch] < args.min_spread:
                values.append(None)
                continue
            values.append(float(np.cov(b[:, ch], a[:, ch])[0, 1] / b[:, ch].var()))
        known = [v for v in values if v is not None]
        if not known:
            continue
        medians.append(float(np.median(known)))
        print(f'rows {y:4d}-{y + step - 1:4d}  spread {spread.max():6.1f}  t ' +
              ' '.join('  -   ' if v is None else f'{v:6.3f}' for v in values) + f'  median {medians[-1]:6.3f}')
    if medians:
        print(f'all bands: median t {np.median(medians):.3f} over {len(medians)} bands')


if __name__ == '__main__':
    main()
