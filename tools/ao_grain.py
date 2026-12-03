#!/usr/bin/env python3
"""How grainy the ray-traced ambient occlusion of the port is (ADR 0196, ADR 0198): from a frame
without AO and frames of the same shot with it, the AO factor R = luma(with) / luma(without) per
pixel, its grain (the spread of R around its own 9x9 box mean: noise the denoiser left, not the
shape of the occlusion) and how much it darkens.

    python tools/ao_grain.py <off.png> <on.png> [<on2.png> ...] [--region x0,y0,x1,y1] [--min-luma 24]

A burst folder (tools/port_ab_frames.ps1 -Burst N: <name>-on\\*.png) in place of an "on" frame
adds the temporal noise: the mean over pixels of R's standard deviation across the burst's
frames (a still camera: what changes between frames is the noise). Grain and noise are in units of
R (0.01 = 1 % of the pixel's brightness). Only flat pixels count: brighter than --min-luma (display
bytes) in the frame without AO (where a byte's step is not already a large part of R) and with a
3x3 spread below --flat bytes there (edges move with the anti-aliasing's jitter, which is not the
AO's noise). An "off" burst folder gives its own frame-to-frame noise as the floor ("off temporal").
"""
from __future__ import annotations

import argparse
from pathlib import Path

import numpy as np
from PIL import Image


def luma(path: Path, region: tuple[int, int, int, int] | None) -> np.ndarray:
    image = np.asarray(Image.open(path).convert("RGB"), dtype=np.float64)
    if region:
        x0, y0, x1, y1 = region
        image = image[y0:y1, x0:x1]
    return image @ np.array([0.2126, 0.7152, 0.0722])


def box_mean(values: np.ndarray, size: int = 9) -> np.ndarray:
    pad = size // 2
    padded = np.pad(values, pad, mode="edge")
    total = padded.cumsum(axis=0).cumsum(axis=1)
    total = np.pad(total, ((1, 0), (1, 0)))
    h, w = values.shape
    window = (total[size:size + h, size:size + w] - total[:h, size:size + w] - total[size:size + h, :w] + total[:h, :w])
    return window / (size * size)


def spread3(values: np.ndarray) -> np.ndarray:
    mean = box_mean(values, 3)
    return np.sqrt(np.maximum(box_mean(values * values, 3) - mean * mean, 0.0))


def factor(off: np.ndarray, on: np.ndarray, valid: np.ndarray) -> np.ndarray:
    ratio = np.where(valid, on / np.maximum(off, 1e-6), 1.0)
    return np.clip(ratio, 0.0, 2.0)


def measure(off: np.ndarray, frames: list[np.ndarray], min_luma: float, flat: float) -> dict:
    valid = (off >= min_luma) & (spread3(off) < flat)
    ratios = [factor(off, frame, valid) for frame in frames]
    first = ratios[0]
    residual = (first - box_mean(first))[valid]
    mad = float(np.median(np.abs(residual - np.median(residual)))) * 1.4826
    row = {
        "darkening": round(1.0 - float(first[valid].mean()), 4),
        "grain": round(float(residual.std()), 4),
        "grain_mad": round(mad, 4),
        "pixels": int(valid.sum()),
    }
    if len(ratios) >= 3:
        stack = np.stack(ratios)
        row["temporal"] = round(float(stack.std(axis=0)[valid].mean()), 4)
        row["frames"] = len(ratios)
    return row


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("off", type=Path)
    parser.add_argument("on", type=Path, nargs="+")
    parser.add_argument("--region")
    parser.add_argument("--min-luma", type=float, default=24.0)
    parser.add_argument("--flat", type=float, default=2.0)
    args = parser.parse_args()
    region = tuple(int(v) for v in args.region.split(",")) if args.region else None
    off_files = sorted(args.off.glob("*.png")) if args.off.is_dir() else [args.off]
    off = luma(off_files[0], region)
    print(f"{'frames':<48} {'darkening':>9} {'grain':>7} {'grain MAD':>9} {'temporal':>8} {'pixels':>9}")
    if len(off_files) >= 3:
        row = measure(off, [luma(f, region) for f in off_files], args.min_luma, args.flat)
        print(f"{'off temporal (floor)':<48} {'':>9} {'':>7} {'':>9} {row['temporal']:8.4f} {row['pixels']:9d}")
    for path in args.on:
        files = sorted(path.glob("*.png")) if path.is_dir() else [path]
        row = measure(off, [luma(f, region) for f in files], args.min_luma, args.flat)
        temporal = f"{row['temporal']:8.4f}" if "temporal" in row else f"{'-':>8}"
        print(f"{str(path)[-48:]:<48} {row['darkening']:9.4f} {row['grain']:7.4f} {row['grain_mad']:9.4f} {temporal} {row['pixels']:9d}")


if __name__ == "__main__":
    main()
