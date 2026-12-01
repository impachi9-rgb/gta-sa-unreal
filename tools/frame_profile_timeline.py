#!/usr/bin/env python3
"""Frame time over the run of an Unreal CSV profile, in windows of a few seconds
(docs/notes/frame-time.ru.md, bug 152).

frame_profile_report.py ranks single slow frames; a sustained drop (400 FPS falling to 60
for seconds while driving) is many ordinary frames that are all slower. This prints, per
window of --window seconds: frames, FPS, mean and p99 of the frame and of each thread, and
the columns whose window mean exceeds their whole-run median the most, so the window where
the frame rate falls shows what grew there.

    python tools/frame_profile_timeline.py build/frame-profile/beach-before/profile.csv --window 2
    python tools/frame_profile_timeline.py profile.csv --columns GPU/BasePass,SaUnreal/GameThread/WorldDraw
"""
from __future__ import annotations

import argparse
import statistics
import sys

from frame_profile_report import read_profile, number

THREADS = ("FrameTime", "GameThreadTime", "RenderThreadTime", "RHIThreadTime", "GPUTime")
TIMED = ("Exclusive/", "GPU/", "SaUnreal/", "Slate/GameThread/", "FileIO/GameThread/")
COUNTS = ("RHI/DrawCalls", "RHI/PrimitivesDrawn", "SaUnreal/ComponentsCreated", "SaUnreal/FadesChanged",
          "SaUnreal/DirtyInstances", "PSO/PSOMisses", "Shaders/NumShadersCreated")


def percentile(values: list[float], fraction: float) -> float:
    ordered = sorted(values)
    return ordered[min(len(ordered) - 1, int(fraction * len(ordered)))] if ordered else 0.0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("profile")
    parser.add_argument("--window", type=float, default=2.0, help="seconds per line")
    parser.add_argument("--top", type=int, default=5, help="grown columns shown per window")
    parser.add_argument("--columns", default="", help="comma-separated columns to print in every window")
    parser.add_argument("--min-growth", type=float, default=0.1, help="ms a column must grow to be listed")
    args = parser.parse_args()

    header, rows = read_profile(args.profile)
    index = {name: i for i, name in enumerate(header)}
    if "FrameTime" not in index:
        print("no FrameTime column", file=sys.stderr)
        return 1
    timed = [name for name in header if name.startswith(TIMED)]
    counts = [name for name in COUNTS if name in index]
    fixed = [name for name in args.columns.split(",") if name in index]
    medians = {name: statistics.median(number(r[index[name]]) for r in rows) for name in timed}

    windows: list[list[list[str]]] = [[]]
    elapsed = 0.0
    for row in rows:
        elapsed += number(row[index["FrameTime"]]) / 1000.0
        if elapsed >= args.window * len(windows):
            windows.append([])
        windows[-1].append(row)

    print(f"{len(rows)} frames, {elapsed:.1f} s; window {args.window} s; mean/p99 ms")
    print("   t  frames  fps   frame        game        render      rhi         gpu         " +
          "  ".join(name.split("/")[-1] for name in counts))
    for number_, window in enumerate(windows):
        if not window:
            continue
        def column(name: str) -> list[float]:
            return [number(r[index[name]]) for r in window]
        frame = column("FrameTime")
        line = f"{number_ * args.window:4.0f}  {len(window):6d} {1000.0 * len(window) / max(sum(frame), 1e-6):5.0f}"
        for name in THREADS:
            values = column(name) if name in index else [0.0]
            line += f"  {statistics.fmean(values):5.2f}/{percentile(values, 0.99):5.2f}"
        for name in counts:
            line += f"  {statistics.fmean(column(name)):8.1f}"
        print(line)
        grown = sorted(((statistics.fmean(column(name)) - medians[name], name) for name in timed), reverse=True)
        listed = [f"{name} +{delta:.2f}" for delta, name in grown[:args.top] if delta >= args.min_growth]
        listed += [f"{name} {statistics.fmean(column(name)):.2f}" for name in fixed]
        if listed:
            print("        " + "; ".join(listed))
    return 0


if __name__ == "__main__":
    sys.exit(main())
