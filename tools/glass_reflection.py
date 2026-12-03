"""The contribution of the car glass's ray-traced reflection over the glass pixels (ADR 0198, 0200).

Reads the frames tools/glass_reflection.ps1 takes, <dir>/<shot>-<variant>.png:
    zero               the glass without its front-layer reflection
    mask-on, mask-off  the front-layer reflection saturated (r.Lumen.Reflections.SpecularScale
                       100) on and off: the pixels whose largest channel differs by more than
                       --mask-threshold are the glass that has a front-layer reflection
    linear, display, exe   the compositions to measure (any missing one is skipped)
For each shot and composition, over the glass pixels: the mean of the frame minus zero (R, G, B
and their mean), its 95th percentile (of the channel mean), the share of glass pixels the
reflection lifts by more than --visible (in the channel mean), and the glass's mean value in the
frame itself.

    python tools/glass_reflection.py <dir> glancing-12 windscreen-12 windscreen-19
"""
import argparse
import os
import sys

import numpy as np
from PIL import Image

VARIANTS = ("linear", "display", "exe")


def load(path):
    return np.asarray(Image.open(path).convert("RGB"), dtype=np.float64)


def measure(folder, shot, mask_threshold, visible):
    def frame(variant):
        path = os.path.join(folder, f"{shot}-{variant}.png")
        return load(path) if os.path.exists(path) else None

    zero, mask_on, mask_off = frame("zero"), frame("mask-on"), frame("mask-off")
    if zero is None or mask_on is None or mask_off is None:
        print(f"{shot}: zero, mask-on and mask-off are needed")
        return False
    glass = np.abs(mask_on - mask_off).max(axis=2) > mask_threshold
    count = int(glass.sum())
    print(f"{shot}: {count} glass pixels (mask: largest channel of |mask-on - mask-off| > {mask_threshold})")
    if count == 0:
        return False
    base = zero[glass]
    print(f"  zero      glass {base.mean(axis=0).round(1).tolist()}")
    for variant in VARIANTS:
        image = frame(variant)
        if image is None:
            continue
        pixels = image[glass]
        delta = pixels - base
        luma = delta.mean(axis=1)
        means = delta.mean(axis=0)
        print(f"  {variant:<8}  +{luma.mean():5.1f}/255 (R {means[0]:+5.1f} G {means[1]:+5.1f} B {means[2]:+5.1f}), "
              f"p95 {np.percentile(luma, 95):5.1f}, lifted > {visible}: {(luma > visible).mean() * 100:5.1f} %, "
              f"glass {pixels.mean(axis=0).round(1).tolist()}")
    return True


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("folder")
    parser.add_argument("shots", nargs="+")
    parser.add_argument("--mask-threshold", type=float, default=24.0)
    parser.add_argument("--visible", type=float, default=8.0)
    args = parser.parse_args()
    ok = all([measure(args.folder, shot, args.mask_threshold, args.visible) for shot in args.shots])
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
