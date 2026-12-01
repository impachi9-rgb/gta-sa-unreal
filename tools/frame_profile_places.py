#!/usr/bin/env python3
"""One table of frame times for several CSV profiles of tools\\run_fps_places.ps1
(docs/notes/frame-time.ru.md, "FPS по местам").

    python tools/frame_profile_places.py --root build/frame-profile before-town before-richman
    python tools/frame_profile_places.py --root build/frame-profile --name after --compare before \
        after-town after-richman

For each run (build/frame-profile/<run>/profile.csv, frames after --warmup seconds): FPS (frames
over time), frame p50/p95/p99/p99.9, the game, render and RHI threads and the GPU at p50/p95,
draw calls, and the GPU passes (GPU/ columns of -csvGpuStats) with the largest mean. With
--compare, a run named <name>-<place> is shown next to <compare>-<place>, and the passes list
shows both means.
"""
from __future__ import annotations

import argparse
import os
import statistics
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from frame_profile_report import number, percentile, read_profile  # noqa: E402

THREADS = (("game", "GameThreadTime"), ("render", "RenderThreadTime"), ("RHI", "RHIThreadTime"), ("GPU", "GPUTime"))
DRAW_CALLS = ("RHI/DrawCalls", "DrawCall/Total")


def load(path: str, warmup: float) -> dict:
    header, rows = read_profile(path)
    column = {name: i for i, name in enumerate(header)}
    frame_col = column["FrameTime"]
    clock = 0.0
    kept = []
    for row in rows:
        clock += number(row[frame_col]) / 1000.0
        if clock >= warmup:
            kept.append(row)
    if not kept:
        raise SystemExit(f"{path}: no frames after {warmup} s")

    def values(name):
        index = column.get(name)
        return sorted(number(row[index]) for row in kept) if index is not None else []

    frame = values("FrameTime")
    result = {
        "frames": len(frame),
        "fps": len(frame) / (sum(frame) / 1000.0),
        "frame": [percentile(frame, f) for f in (0.5, 0.95, 0.99, 0.999)],
        "threads": {label: [percentile(values(name), f) for f in (0.5, 0.95)] for label, name in THREADS if name in column},
        "gpu": {},
    }
    for name in DRAW_CALLS:
        if name in column:
            calls = values(name)
            result["calls"] = [percentile(calls, 0.5), percentile(calls, 0.95)]
            break
    for name, index in column.items():
        if name.startswith("GPU/") and name != "GPU/Total":
            result["gpu"][name[4:]] = statistics.fmean(number(row[index]) for row in kept)
    return result


def line(label: str, r: dict) -> str:
    frame = " / ".join(f"{v:.2f}" for v in r["frame"])
    threads = " | ".join(f"{v[0]:.2f}/{v[1]:.2f}" for v in r["threads"].values())
    calls = f"{r['calls'][0]:.0f}/{r['calls'][1]:.0f}" if "calls" in r else "-"
    return f"| {label} | {r['fps']:.0f} | {frame} | {threads} | {calls} |"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("runs", nargs="+")
    parser.add_argument("--root", default="build/frame-profile")
    parser.add_argument("--warmup", type=float, default=8.0)
    parser.add_argument("--compare", default="")
    parser.add_argument("--name", default="")
    parser.add_argument("--passes", type=int, default=10)
    args = parser.parse_args()

    def get(run):
        path = os.path.join(args.root, run, "profile.csv")
        return load(path, args.warmup) if os.path.exists(path) else None

    print("| run | FPS | frame p50 / p95 / p99 / p99.9, ms | game | render | RHI | GPU (p50/p95, ms) | draw calls p50/p95 |")
    print("|---|---|---|---|---|---|---|---|")
    pairs = []
    for run in args.runs:
        after = get(run)
        before = None
        if args.compare and args.name and run.startswith(args.name + "-"):
            before_run = args.compare + run[len(args.name):]
            before = get(before_run)
            if before:
                print(line(before_run, before))
        if after:
            print(line(run, after))
        else:
            print(f"| {run} | no profile |")
        pairs.append((run, before, after))
    for run, before, after in pairs:
        if not after:
            continue
        names = sorted(after["gpu"], key=lambda n: -max(after["gpu"][n], (before or {"gpu": {}})["gpu"].get(n, 0.0)))
        print(f"\nGPU passes, mean ms ({run}{', before / after' if before else ''}):")
        for name in names[:args.passes]:
            if before:
                print(f"  {name:40s} {before['gpu'].get(name, 0.0):6.3f} / {after['gpu'][name]:6.3f}")
            else:
                print(f"  {name:40s} {after['gpu'][name]:6.3f}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
