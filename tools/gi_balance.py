"""How ray-traced GI changes the brightness of a frame against the prelit look (ADR 0196).

Three frames of one view, taken off-screen (tools/port_ab_frames.ps1, one camera, one clock):

    exe     the executable's colour: -SaGfx=light:off (no sun, no GI)
    sun     the sun without GI:      -SaGfx=light:sun (or sunrt)
    gi ...  the sun with GI, one or more (different -SaGiShare= / -SaGiSunScale= or AO)

The sun frame against the exe frame splits the pixels: "lit" where the sun leaves the colour as is
(within --lit, the sun's normalised light gives the executable's colour back in full light),
"shadow" where it darkens it by more than --shadow. Pixels that every frame draws the same
(the sky, unlit materials) are in neither mask when --skip-unchanged is on (default): there the
exe and sun frames are equal, and they would pull every ratio towards 1.

For each GI frame it prints, per mask, the mean luminance (Rec. 709 weights on the frame's 0..1
values) against the sun frame's and the exe frame's: GI balanced against the prelight keeps "lit"
at the sun frame's (= the executable's) brightness and "shadow" at the sun frame's, and only moves
light around inside them. A positive "lit" difference is GI lighting the prelight twice.

    python tools/gi_balance.py exe.png sun.png gi.png [gi2.png ...] [--region x0,y0,x1,y1]
"""
import argparse
import sys

import numpy as np
from PIL import Image

WEIGHTS = np.array([0.2126, 0.7152, 0.0722])


def luminance(path, region):
    rgb = np.asarray(Image.open(path).convert("RGB"), dtype=np.float64) / 255.0
    if region:
        x0, y0, x1, y1 = region
        rgb = rgb[y0:y1, x0:x1]
    return rgb @ WEIGHTS, rgb


def parse_region(value):
    x0, y0, x1, y1 = (int(part) for part in value.split(","))
    return x0, y0, x1, y1


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("exe")
    parser.add_argument("sun")
    parser.add_argument("gi", nargs="+")
    parser.add_argument("--lit", type=float, default=0.97, help="sun / exe at or above it: lit (default 0.97)")
    parser.add_argument("--shadow", type=float, default=0.9, help="sun / exe below it: shadow (default 0.9)")
    parser.add_argument("--region", type=parse_region)
    parser.add_argument("--keep-unchanged", action="store_true", help="count pixels the frames all draw alike")
    args = parser.parse_args()

    exe, exe_rgb = luminance(args.exe, args.region)
    sun, sun_rgb = luminance(args.sun, args.region)
    if exe.shape != sun.shape:
        sys.exit(f"{args.exe} and {args.sun} differ in size")
    ratio = sun / np.maximum(exe, 1.0 / 255.0)
    valid = exe > 4.0 / 255.0
    lit = valid & (ratio >= args.lit)
    shadow = valid & (ratio < args.shadow)
    unchanged = None
    if not args.keep_unchanged:
        gis = [luminance(path, args.region)[1] for path in args.gi]
        same = np.all(np.abs(exe_rgb - sun_rgb) <= 1.5 / 255.0, axis=2)
        for rgb in gis:
            same &= np.all(np.abs(rgb - sun_rgb) <= 1.5 / 255.0, axis=2)
        unchanged = same
        lit &= ~same
        shadow &= ~same
    total = exe.size
    print(f"pixels: lit {lit.sum() / total:.1%}, shadow {shadow.sum() / total:.1%}"
          + (f", unchanged by every frame {unchanged.sum() / total:.1%} (left out)" if unchanged is not None else ""))
    for name, mask in (("lit", lit), ("shadow", shadow)):
        if mask.any():
            print(f"  {name:6s} exe {exe[mask].mean():.4f}  sun {sun[mask].mean():.4f} ({sun[mask].mean() / exe[mask].mean() - 1:+.1%} vs exe)")
    for path in args.gi:
        gi, _ = luminance(path, args.region)
        if gi.shape != exe.shape:
            print(f"{path}: size differs, skipped")
            continue
        print(path)
        for name, mask in (("lit", lit), ("shadow", shadow), ("all", valid)):
            if not mask.any():
                continue
            g = gi[mask].mean()
            s = sun[mask].mean()
            e = exe[mask].mean()
            # The spread inside the mask: GI that only redistributes keeps the mean and widens it.
            spread = np.std(gi[mask] - sun[mask])
            print(f"  {name:6s} gi {g:.4f}  {g / s - 1:+.1%} vs sun  {g / e - 1:+.1%} vs exe  "
                  f"(per-pixel change sd {spread * 255:.1f}/255)")


if __name__ == "__main__":
    main()
