"""Flicker in a burst of frames from a fixed camera (-SaCaptureBurst with -SaCaptureEye/-SaCaptureLookAt).

With the camera and the scene standing still, a pixel that keeps changing between consecutive
frames flickers. For each pair of consecutive frames the script counts the pixels whose luma
changes by more than a threshold, and the pixels that flip: brighter then darker again (or the
reverse) by more than the threshold within three frames. It reports the mean over the pairs, for
the whole picture and for a region (x0,y0,x1,y1 in pixels, e.g. where the grass is), and writes a
heat map of the flips (white: flips in every frame) beside the frames.

    python tools/frame_flicker.py <Screenshots folder> <capture name> [--region x0,y0,x1,y1] [--threshold 12]
"""
import argparse
from pathlib import Path

import numpy as np
from PIL import Image


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('folder', type=Path)
    parser.add_argument('name')
    parser.add_argument('--region', default='')
    parser.add_argument('--threshold', type=float, default=12.0)
    args = parser.parse_args()
    files = sorted(args.folder.glob(f'{args.name}_burst_*.png'))
    if len(files) < 3:
        raise SystemExit(f'fewer than 3 burst frames named {args.name}_burst_NN.png in {args.folder}')
    frames = [np.asarray(Image.open(f).convert('RGB'), dtype=np.float32) for f in files]
    luma = [f[..., 0] * 0.299 + f[..., 1] * 0.587 + f[..., 2] * 0.114 for f in frames]
    h, w = luma[0].shape
    x0, y0, x1, y1 = (0, 0, w, h)
    if args.region:
        x0, y0, x1, y1 = (int(v) for v in args.region.split(','))
    t = args.threshold
    changed, flips = [], np.zeros((h, w), dtype=np.float32)
    for a, b, c in zip(luma, luma[1:], luma[2:]):
        d1, d2 = b - a, c - b
        changed.append(np.abs(d1) > t)
        flips += ((d1 > t) & (d2 < -t)) | ((d1 < -t) & (d2 > t))
    changed = np.mean(changed, axis=0)
    pairs = len(luma) - 2
    rate = flips / pairs

    def report(label, sl):
        print(f'{label}: changed {changed[sl].mean() * 100:.3f} % of pixels per frame, '
              f'flipping {rate[sl].mean() * 100:.3f} %, pixels flipping in a quarter of the frames or more '
              f'{(rate[sl] >= 0.25).mean() * 100:.3f} %')

    print(f'{len(files)} frames {w}x{h}, threshold {t}')
    report('whole', (slice(None), slice(None)))
    if args.region:
        report(f'region {x0},{y0},{x1},{y1}', (slice(y0, y1), slice(x0, x1)))
    heat = Image.fromarray(np.clip(rate * 255.0, 0, 255).astype(np.uint8))
    out = args.folder / f'{args.name}_flicker.png'
    heat.save(out)
    print(f'heat map {out}')


if __name__ == '__main__':
    main()
