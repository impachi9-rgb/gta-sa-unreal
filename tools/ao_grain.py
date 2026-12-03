#!/usr/bin/env python3
"""How grainy the ray-traced ambient occlusion of the port is (ADR 0196, ADR 0199): the fine detail
(high-frequency energy) of frames with AO against the same shot without it.

    python tools/ao_grain.py <off> <on> [<on2> ...] [--region x0,y0,x1,y1] [--size 5]

Each argument is a frame or a burst folder (tools/ao_grain.ps1, tools/port_ab_frames.ps1 -Burst N);
a folder's frames are averaged. The detail of a frame is the standard deviation of its luma minus
its own --size x --size box mean, in display bytes, over --region (default: the lower half, the
near ground where AO lies). The texture's detail is the same with and without AO, so "excess" (the
frame's detail minus the AO-off frame's) is the noise the AO and its denoiser leave: 0 or below is
no grain (below 0: the denoiser smooths a little of the texture too). "darkening" is the AO's mean
effect on luma there.

Why not a per-pixel ratio of the two frames: the burst frames of one run already differ by a few
per cent (streaming, the anti-aliasing's jitter), which buries the AO's own noise.
"""
from __future__ import annotations

import argparse
from pathlib import Path

import numpy as np
from PIL import Image


def luma(path: Path) -> np.ndarray:
    image = np.asarray(Image.open(path).convert("RGB"), dtype=np.float64)
    return image @ np.array([0.2126, 0.7152, 0.0722])


def box_mean(values: np.ndarray, size: int = 9) -> np.ndarray:
    pad = size // 2
    padded = np.pad(values, pad, mode="edge")
    total = padded.cumsum(axis=0).cumsum(axis=1)
    total = np.pad(total, ((1, 0), (1, 0)))
    h, w = values.shape
    window = (total[size:size + h, size:size + w] - total[:h, size:size + w] - total[size:size + h, :w] + total[:h, :w])
    return window / (size * size)


def frames(path: Path) -> list[Path]:
    return sorted(path.glob("*.png")) if path.is_dir() else [path]


def measure(path: Path, region: tuple[int, int, int, int] | None, size: int) -> tuple[float, float]:
    details, means = [], []
    for file in frames(path):
        image = luma(file)
        if region is None:
            region = (0, image.shape[0] // 2, image.shape[1], image.shape[0])
        x0, y0, x1, y1 = region
        part = image[y0:y1, x0:x1]
        details.append(float((part - box_mean(part, size)).std()))
        means.append(float(part.mean()))
    return float(np.mean(details)), float(np.mean(means))


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("off", type=Path)
    parser.add_argument("on", type=Path, nargs="+")
    parser.add_argument("--region")
    parser.add_argument("--size", type=int, default=5)
    args = parser.parse_args()
    region = tuple(int(v) for v in args.region.split(",")) if args.region else None
    off_detail, off_mean = measure(args.off, region, args.size)
    print(f"{'frames':<40} {'detail':>7} {'excess':>7} {'darkening':>9}")
    print(f"{args.off.name:<40} {off_detail:7.3f} {0.0:7.3f} {0.0:9.4f}")
    for path in args.on:
        detail, mean = measure(path, region, args.size)
        print(f"{path.name:<40} {detail:7.3f} {detail - off_detail:7.3f} {1.0 - mean / off_mean:9.4f}")


if __name__ == "__main__":
    main()
