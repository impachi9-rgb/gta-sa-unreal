#!/usr/bin/env python3
"""The cost of the core streaming step in Unreal CSV profiles (bug 280,
docs/notes/streaming-step-cost.ru.md).

    python tools/streaming_step_stats.py <profile.csv> [<profile.csv> ...] [--warmup 15] [--limit 8]

One row per profile: the frame time p50/p99/max and the frames over --limit ms, the
SaUnreal StepStreaming scope (the whole Streamer->Step, frames with a step only) p99/max and the
frames where it alone took over 2 ms, then the StreamCore<Part> columns the core's
StreamingStepProfile writes (p99/max over the frames with a step). Profiles come from
tools/run_play_routes.ps1 (build/play-routes/<run>/<route>.csv).
"""
from __future__ import annotations

import argparse
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from frame_evenness import number, percentile, read_profile  # noqa: E402

PARTS = ("Requests", "PreloadCamera", "PreloadLods", "LoadRequested", "NextFileOnCd", "MakeSpace", "Convert",
         "IplLoad", "IplRemove", "LoadIpls", "EnsureIpls", "Purge", "HostRead", "HostModel", "HostEntity",
         "HostRwObject")


def stats(path: str, warmup: float, limit: float) -> dict:
    header, data = read_profile(path)
    column = {}
    for index, name in enumerate(header):
        column.setdefault(name, index)

    def value(row: list[str], name: str) -> float:
        index = column.get(name)
        return number(row[index]) if index is not None and index < len(row) else 0.0

    elapsed = 0.0
    rows = []
    for row in data:
        elapsed += value(row, "FrameTime") / 1000.0
        if elapsed >= warmup:
            rows.append(row)
    frame = sorted(value(r, "FrameTime") for r in rows)
    stepped = [r for r in rows if value(r, "SaUnreal/GameThread/SimulationSteps") > 0 or
               value(r, "SaUnreal/GameThread/StepStreaming") > 0]
    step = sorted(value(r, "SaUnreal/GameThread/StepStreaming") for r in stepped)
    result = {
        "name": os.path.relpath(path, os.path.dirname(os.path.dirname(path))),
        "frames": len(frame),
        "p50": percentile(frame, 0.5), "p99": percentile(frame, 0.99), "max": frame[-1] if frame else 0.0,
        "over": sum(1 for v in frame if v > limit),
        "step_p99": percentile(step, 0.99), "step_max": step[-1] if step else 0.0,
        "step_over2": sum(1 for v in step if v > 2.0),
        "parts": {},
    }
    for part in PARTS:
        values = sorted(value(r, f"SaUnreal/StreamCore{part}") for r in stepped)
        result["parts"][part] = (percentile(values, 0.99), values[-1] if values else 0.0)
    return result


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("profiles", nargs="+")
    parser.add_argument("--warmup", type=float, default=15.0)
    parser.add_argument("--limit", type=float, default=8.0)
    args = parser.parse_args()
    results = [stats(p, args.warmup, args.limit) for p in args.profiles]
    print(f"{'run':40s} {'frames':>7s} {'p50':>6s} {'p99':>6s} {'max':>7s} {f'>{args.limit:g}ms':>6s} "
          f"{'step p99':>9s} {'step max':>9s} {'step>2':>7s}")
    for r in results:
        print(f"{r['name']:40s} {r['frames']:7d} {r['p50']:6.2f} {r['p99']:6.2f} {r['max']:7.2f} {r['over']:6d} "
              f"{r['step_p99']:9.3f} {r['step_max']:9.3f} {r['step_over2']:7d}")
    print("\nStreamCore parts, p99 / max ms over the frames with a step:")
    print(f"{'part':14s} " + " ".join(f"{r['name'][-22:]:>22s}" for r in results))
    for part in PARTS:
        cells = " ".join(f"{r['parts'][part][0]:9.3f} / {r['parts'][part][1]:8.3f}" for r in results)
        if any(r["parts"][part][1] > 0.0 for r in results):
            print(f"{part:14s} {cells}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
