#!/usr/bin/env python3
"""How much light a CPointLights light adds to a surface in the port, as the executable's per-vertex
lighting and as the ray-traced Unreal light of the "localshadows" option (ADR 0197, ADR 0199),
from three frames of the same shot (tools/local_light_calibration.ps1 takes them):

    <name>-exe.png     the executable's per-vertex point lighting (option off)
    <name>-none.png    no point light at all (-SaNoPointLights, option off)
    <name>-rt.png      the Unreal light only (-SaLocalShadows -SaNoPointLights)

    python tools/local_light_calibration.py <dir> [--names d3 d5 ...] [--range 12] [--height 6.3]
        [--threshold 6] [--scale 1] [--json out.json]

The executable's light E = exe - none and the Unreal light U = rt - none are taken in display
bytes (the port draws the executable's colours as display bytes, as the executable does) over the
pixels where E is at least --threshold on its brightest channel and no frame is clipped (the car
the lamp lights). U / E is the ratio of the two; --scale is the -SaLocalShadowsIntensity (or the
step scale the log printed) the "rt" frame ran with, and scale x E / U the scale that would match
the executable on that surface. The road and the walls the lamp lights (U at least --threshold
where E is below 1: the executable never lights them) are reported as the mean U there.

A name's distance is read from its name (d7 -> 7 m along the ground from the lamp's foot); with
--range and --height (the lamp's CPointLights range and its height above the car's roof) the table
(--unreal-offset: the Unreal light that much nearer, a headlight's) also prints the executable's falloff (GenerateLightsAffectingObject 0x6FFBB0: full within half the
range, linear to zero at it) and the Unreal one (1 - x^2)^0.74 (LocalLightShadows.h) at that
distance, for the shape of the ratio.
"""
from __future__ import annotations

import argparse
import json
import math
import re
from pathlib import Path

import numpy as np
from PIL import Image

FALLOFF_EXPONENT = 0.74  # sa::localshadows::kFalloffExponent


def load(path: Path) -> np.ndarray:
    return np.asarray(Image.open(path).convert("RGB"), dtype=np.float64)


def exe_falloff(distance: float, light_range: float) -> float:
    # GenerateLightsAffectingObject: the extra directional light's colour x min(1, 2 (1 - d / r)).
    if distance >= light_range:
        return 0.0
    return min(1.0, 2.0 * (1.0 - distance / light_range))


def unreal_falloff(distance: float, light_range: float) -> float:
    x = distance / light_range
    return 0.0 if x >= 1.0 else (1.0 - x * x) ** FALLOFF_EXPONENT


def measure(folder: Path, name: str, threshold: float, scale: float) -> dict:
    exe, none, rt = (load(folder / f"{name}-{kind}.png") for kind in ("exe", "none", "rt"))
    e = exe - none
    u = rt - none
    clipped = (exe.max(axis=2) >= 250) | (rt.max(axis=2) >= 250) | (none.max(axis=2) >= 250)
    lit = (e.max(axis=2) >= threshold) & ~clipped
    world = (u.max(axis=2) >= threshold) & (np.abs(e).max(axis=2) < 1.0) & ~clipped
    row = {"name": name, "pixels": int(lit.sum()), "world_pixels": int(world.sum())}
    if lit.any():
        e_sum = e[lit].sum(axis=0)
        u_sum = u[lit].sum(axis=0)
        row["exe_mean"] = [round(v, 2) for v in (e_sum / lit.sum())]
        row["rt_mean"] = [round(v, 2) for v in (u_sum / lit.sum())]
        ratio = float(u_sum.sum() / e_sum.sum()) if e_sum.sum() > 0 else float("nan")
        # Per-pixel ratio of the channel sums, for its spread over the surface.
        per = u[lit].sum(axis=1) / np.maximum(e[lit].sum(axis=1), 1e-6)
        row["ratio"] = round(ratio, 4)
        row["ratio_p25_p50_p75"] = [round(float(v), 4) for v in np.percentile(per, [25, 50, 75])]
        row["match_scale"] = round(scale / ratio, 3) if ratio > 0 else None
    if world.any():
        row["world_rt_mean"] = [round(v, 2) for v in (u[world].sum(axis=0) / world.sum())]
    return row


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--names", nargs="*")
    parser.add_argument("--range", type=float, default=0.0, help="the lamp's CPointLights range, metres")
    parser.add_argument("--height", type=float, default=0.0, help="the lamp above the lit surface, metres")
    parser.add_argument("--unreal-offset", type=float, default=0.0,
                        help="the Unreal light this much nearer the surface (a headlight's 3 m), metres")
    parser.add_argument("--threshold", type=float, default=6.0)
    parser.add_argument("--scale", type=float, default=1.0)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    names = args.names or sorted({p.name[: -len("-exe.png")] for p in args.folder.glob("*-exe.png")},
                                 key=lambda n: (float(re.sub(r"[^0-9.]", "", n) or 0), n))
    rows = []
    print(f"{'shot':>8} {'3D m':>5} {'f exe':>6} {'f UE':>6} {'pixels':>7} {'E (rgb)':>20} {'U (rgb)':>20} "
          f"{'U/E':>7} {'p25..p75':>15} {'match':>7} {'world U':>18}")
    for name in names:
        row = measure(args.folder, name, args.threshold, args.scale)
        found = re.search(r"d([0-9.]+)", name)
        if found and args.range > 0:
            ground = float(found.group(1))
            distance = math.hypot(ground, args.height)
            row["distance"] = round(distance, 2)
            row["falloff_exe"] = round(exe_falloff(distance, args.range), 3)
            unreal = math.hypot(max(ground - args.unreal_offset, 0.0), args.height)
            row["falloff_unreal"] = round(unreal_falloff(unreal, args.range), 3)
        rows.append(row)
        fmt = lambda v: "/".join(f"{x:.1f}" for x in v) if v else "-"
        spread = row.get("ratio_p25_p50_p75")
        print(f"{name:>8} {row.get('distance', float('nan')):5.1f} {row.get('falloff_exe', float('nan')):6.2f} "
              f"{row.get('falloff_unreal', float('nan')):6.2f} {row['pixels']:7d} {fmt(row.get('exe_mean')):>20} "
              f"{fmt(row.get('rt_mean')):>20} {row.get('ratio', float('nan')):7.3f} "
              f"{(f'{spread[0]:.2f}..{spread[2]:.2f}' if spread else '-'):>15} "
              f"{(row.get('match_scale') or float('nan')):7.2f} {fmt(row.get('world_rt_mean')):>18}")
    if args.json:
        args.json.write_text(json.dumps(rows, indent=2), encoding="utf-8")


if __name__ == "__main__":
    main()
