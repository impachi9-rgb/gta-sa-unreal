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
    solve(frame("linear"), frame("display"), base, glass)
    return True


def decode(x):
    x = np.maximum(x, 0.0)
    return np.where(x <= 0.04045, x / 12.92, ((x + 0.055) / 1.055) ** 2.4)


def encode(x):
    x = np.maximum(x, 0.0)
    return np.where(x <= 0.0031308, x * 12.92, 1.055 * x ** (1.0 / 2.4) - 0.055)


def solve(linear, display, zero, glass):
    """The F each glass pixel implies, checked against the linear frame.

    Both copies reflect the same R with the same F. The display one (ADR 0198) leaves
    d = F R + (1 - F) E and the zero frame (no front-layer reflection) Z = (1 - F) E, so for a
    trial F: R = (d - Z) / F, E = Z / (1 - F), and the linear copy should leave
    T = encode(F decode(R) + (1 - F) decode(E)) (sa::reflections::GlassLinear). The F whose T is
    nearest the linear frame (over R, G, B) is the pixel's F; its median against glass's Fresnel
    at the view's angle, and the residual, say whether the linear frame is the composition the
    core describes.
    """
    if linear is None or display is None:
        return
    t = linear[glass] / 255.0
    d = display[glass] / 255.0
    z = zero / 255.0
    best_f = np.zeros(len(t))
    best_err = np.full(len(t), np.inf)
    for f in np.linspace(0.01, 0.95, 189):
        r = z + (d - z) / f
        e = z / (1.0 - f)
        err = np.abs(encode(f * decode(r) + (1.0 - f) * decode(e)) - t).mean(axis=1)
        better = err < best_err
        best_err[better] = err[better]
        best_f[better] = f
    lit = (d - z).mean(axis=1) * 255.0 > 4.0  # pixels with a reflection to solve from
    if not lit.any():
        return
    print(f"  solve     {int(lit.sum())} pixels with display - zero > 4: implied F median {np.median(best_f[lit]):.3f} "
          f"(p25 {np.percentile(best_f[lit], 25):.3f}, p75 {np.percentile(best_f[lit], 75):.3f}), "
          f"residual median {np.median(best_err[lit]) * 255.0:.1f}/255")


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
