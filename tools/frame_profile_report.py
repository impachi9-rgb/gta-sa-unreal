#!/usr/bin/env python3
"""Frame time report of an Unreal CSV profile (docs/notes/frame-time.ru.md).

    python tools/frame_profile_report.py <profile.csv> [--warmup 20] [--threshold 0] [--list 40]
    python tools/frame_profile_report.py after.csv --compare before.csv

Prints the frame time percentiles (50/99/99.9, max) of the frames after the warm-up and, for
every frame slower than the threshold, which thread bound it (game, render, RHI, GPU) and the
stat columns that exceeded their own median the most in that frame. The summary groups the
slow frames by their largest contributor, so one kind of spike shows as one line.

--threshold 0 (the default) takes max(3 x median, median + 4 ms).
--json <file> also writes the numbers for a later --compare.
"""
from __future__ import annotations

import argparse
import csv
import json
import math
import statistics
import sys
from collections import Counter, defaultdict

TOTALS = ("FrameTime", "GameThreadTime", "RenderThreadTime", "RHIThreadTime", "GPUTime")
# Columns of time in milliseconds. Engine "Exclusive/" columns add up to their thread's time;
# the port's SaUnreal/GameThread/ scopes are inclusive and nest inside TickActors, so their
# parents (PARENT_SCOPES) are listed but not ranked.
ENGINE_TIME = ("Exclusive/", "GPU/", "Slate/GameThread/", "FileIO/GameThread/")
PORT_TIME = ("SaUnreal/GameThread/",)
PARENT_SCOPES = ("SaUnreal/GameThread/GameModeTick", "SaUnreal/GameThread/SimulationSteps",
                 "SaUnreal/GameThread/DrawFrame", "SaUnreal/GameThread/WorldDraw")
# Per-frame counts shown beside each slow frame; DELTA_COLUMNS are running totals.
COUNT_COLUMNS = ("SaUnreal/StepsThisFrame", "SaUnreal/ComponentsCreated", "SaUnreal/InstancesChanged",
                 "SaUnreal/ModelsCreated", "SaUnreal/ModelsDeleted", "SaUnreal/FadesChanged",
                 "SaUnreal/DirtyComponents", "SaUnreal/DirtyInstances", "SaUnreal/ConstructRenderListMs",
                 "SaUnreal/TrafficCarsCreated", "SaUnreal/AmbientPedsSpawned",
                 "PSO/PSOMisses", "PSO/PSOMissesOnHitch", "GC/Count", "FileIO/FrameCompletedExportBundleLoadsKB")
DELTA_COLUMNS = ("Shaders/NumShadersCreated", "Shaders/NumShaderMapsUsedForRendering")


def read_profile(path: str) -> tuple[list[str], list[list[str]]]:
    csv.field_size_limit(1 << 30)  # the metadata row holds the whole command line
    with open(path, newline="", encoding="utf-8", errors="replace") as handle:
        rows = list(csv.reader(handle))
    header = rows[0]
    data = []
    for row in rows[1:]:
        if not row or row[0].startswith("[") or row[0] == header[0]:
            break  # [HasHeaderRowAtEnd], the repeated header and the metadata row
        data.append(row)
    return header, data


def number(text: str) -> float:
    try:
        return float(text)
    except ValueError:
        return 0.0


def percentile(sorted_values: list[float], fraction: float) -> float:
    """Nearest rank, as SaFrameRecorder."""
    if not sorted_values:
        return 0.0
    rank = min(max(math.ceil(fraction * len(sorted_values)), 1), len(sorted_values))
    return sorted_values[rank - 1]


def distribution(values: list[float]) -> dict:
    ordered = sorted(values)
    return {
        "mean": statistics.fmean(ordered) if ordered else 0.0,
        "p50": percentile(ordered, 0.5),
        "p99": percentile(ordered, 0.99),
        "p999": percentile(ordered, 0.999),
        "max": ordered[-1] if ordered else 0.0,
    }


def analyse(path: str, warmup: float, threshold: float, listed: int, out=sys.stdout) -> dict:
    header, data = read_profile(path)
    column = {name: index for index, name in enumerate(header)}
    if "FrameTime" not in column:
        raise SystemExit(f"{path}: no FrameTime column")
    frame_col = column["FrameTime"]
    # The warm-up is measured in captured time, from the first frame.
    elapsed = 0.0
    frames = []
    for row in data:
        elapsed += number(row[frame_col]) / 1000.0
        if elapsed >= warmup:
            frames.append(row)
    if not frames:
        raise SystemExit(f"{path}: no frames after {warmup} s")
    engine_columns = [name for name in header if name.startswith(ENGINE_TIME)]
    port_columns = [name for name in header if name.startswith(PORT_TIME) and name not in PARENT_SCOPES]
    columns = engine_columns + port_columns
    values = {name: [number(row[column[name]]) if column[name] < len(row) else 0.0 for row in frames]
              for name in header}
    for name in DELTA_COLUMNS:
        if name in values:
            running = values[name]
            values[name] = [0.0] + [max(running[i] - running[i - 1], 0.0) for i in range(1, len(running))]
    frame = values["FrameTime"]
    totals = {name: distribution(values[name]) for name in TOTALS if name in column}
    median = totals["FrameTime"]["p50"]
    limit = threshold if threshold > 0 else max(3.0 * median, median + 4.0)
    medians = {name: statistics.median(values[name]) for name in columns}

    print(f"{path}", file=out)
    print(f"frames {len(frames)} after {warmup:.0f} s warm-up, {sum(frame) / 1000.0:.1f} s", file=out)
    for name, dist in totals.items():
        print(f"  {name:18} mean {dist['mean']:6.2f}  p50 {dist['p50']:6.2f}  p99 {dist['p99']:6.2f}  "
              f"p99.9 {dist['p999']:6.2f}  max {dist['max']:7.2f} ms", file=out)
    if "SaUnreal/StepsThisFrame" in column:
        # A frame that ran a 30 Hz game step against one that only drew.
        stepped = values["SaUnreal/StepsThisFrame"]
        for label, keep in (("frames with a game step", lambda v: v > 0), ("frames without", lambda v: v == 0)):
            part = distribution([ms for ms, steps in zip(frame, stepped) if keep(steps)])
            print(f"  {label:23} p50 {part['p50']:6.2f}  p99 {part['p99']:6.2f}  p99.9 {part['p999']:6.2f}  "
                  f"max {part['max']:7.2f} ms", file=out)
    slow = [index for index, value in enumerate(frame) if value > limit]
    print(f"slow frames (> {limit:.2f} ms): {len(slow)}, {len(slow) / len(frames) * 1000.0:.2f} per 1000 frames, "
          f"{len(slow) / (sum(frame) / 1000.0):.2f} per second", file=out)

    bound = Counter()
    culprit = Counter()
    culprit_excess = defaultdict(float)
    with_step = 0
    details = []
    for index in slow:
        threads = {name: values[name][index] for name in TOTALS[1:] if name in column}
        bound[max(threads, key=threads.get) if threads else "?"] += 1
        def ranked(names):
            gains = sorted(((values[name][index] - medians[name], name) for name in names), reverse=True)
            return [(name, gain) for gain, name in gains[:3] if gain > 0.05]
        top = ranked(engine_columns) + ranked(port_columns)
        for name, gain in ranked(engine_columns)[:1] + ranked(port_columns)[:1]:
            culprit[name] += 1
            culprit_excess[name] += gain
        steps = values.get("SaUnreal/StepsThisFrame", [0.0] * len(frame))[index]
        with_step += steps > 0
        counts = {name.split("/")[-1]: values[name][index] for name in COUNT_COLUMNS + DELTA_COLUMNS
                  if name in column and values[name][index] > 0}
        for name in PARENT_SCOPES:
            if name in column:
                counts[name.split("/")[-1]] = round(values[name][index], 2)
        details.append((index, frame[index], threads, top, counts))
    if slow:
        print("bound by: " + ", ".join(f"{name} {count}" for name, count in bound.most_common()), file=out)
        if "SaUnreal/StepsThisFrame" in column:
            all_steps = sum(1 for value in values["SaUnreal/StepsThisFrame"] if value > 0)
            print(f"slow frames that ran a game step: {with_step} of {len(slow)} "
                  f"(all frames: {all_steps / len(frames) * 100.0:.1f}% run one)", file=out)
        print("largest engine and port contributor of each slow frame (count, mean excess over the column's median):", file=out)
        for name, count in culprit.most_common(20):
            print(f"  {count:5}  {culprit_excess[name] / count:6.2f} ms  {name}", file=out)
        print(f"slowest {min(listed, len(details))} frames:", file=out)
        for index, ms, threads, top, counts in sorted(details, key=lambda item: -item[1])[:listed]:
            thread_text = " ".join(f"{name.replace('ThreadTime', '').replace('Time', '')} {value:.1f}"
                                   for name, value in threads.items())
            top_text = ", ".join(f"{name} +{gain:.2f}" for name, gain in top)
            count_text = " ".join(f"{name}={value:g}" for name, value in counts.items())
            print(f"  #{index:6} {ms:6.2f} ms [{thread_text}] {top_text} {{{count_text}}}", file=out)
    return {
        "path": path,
        "frames": len(frames),
        "threshold_ms": limit,
        "slow_frames": len(slow),
        "slow_per_second": len(slow) / (sum(frame) / 1000.0),
        "totals": totals,
        "bound": dict(bound),
        "culprits": {name: [count, culprit_excess[name] / count] for name, count in culprit.most_common(20)},
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("profile")
    parser.add_argument("--warmup", type=float, default=20.0, help="seconds skipped at the start (loading)")
    parser.add_argument("--threshold", type=float, default=0.0, help="slow frame limit in ms; 0 = automatic")
    parser.add_argument("--list", type=int, default=40, help="slowest frames listed")
    parser.add_argument("--json", help="also write the numbers here")
    parser.add_argument("--compare", help="a JSON or CSV of the run before, for a before/after table")
    args = parser.parse_args()
    result = analyse(args.profile, args.warmup, args.threshold, args.list)
    if args.json:
        with open(args.json, "w", encoding="utf-8") as handle:
            json.dump(result, handle, indent=1)
    if args.compare:
        if args.compare.endswith(".json"):
            with open(args.compare, encoding="utf-8") as handle:
                before = json.load(handle)
        else:
            import io
            before = analyse(args.compare, args.warmup, result["threshold_ms"], 0, out=io.StringIO())
        print("\nbefore -> after (ms):")
        for name in TOTALS:
            if name in before["totals"] and name in result["totals"]:
                b, a = before["totals"][name], result["totals"][name]
                print(f"  {name:18} " + "  ".join(f"{key} {b[key]:.2f} -> {a[key]:.2f}" for key in ("p50", "p99", "p999", "max")))
        print(f"  slow frames per second (> {result['threshold_ms']:.2f} ms): "
              f"{before['slow_per_second']:.2f} -> {result['slow_per_second']:.2f}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
