#!/usr/bin/env python3
"""How even the frames of an Unreal CSV profile are, and what made the long ones (bug 280,
docs/notes/frame-evenness.ru.md).

    python tools/frame_evenness.py <profile.csv> [--warmup 20] [--limit 8] [--json out.json]
    python tools/frame_evenness.py --table <run.json> [<run.json> ...]   one row per run

Prints frame time p50/p95/p99/max, the count of frames over --limit ms (and per minute), the
frame-to-frame change (p95/p99 of |dt - previous dt|, what the eye sees as stutter), the frames
by number of game steps, and every long frame sorted into one cause:

  create      the streamer's and HLOD's component creation and registration (game thread
              CreateComponent / RwObjectChanged / EndOfFrameUpdates, render thread
              AddPrimitiveSceneInfos / CacheMeshDrawCommands / InitRenderResource)
  gc          UObject garbage collection (mark or incremental purge)
  textures    texture and mesh streaming (RenderAssetStreaming, UpdateStreamingState)
  pso         a frame bound by the render or RHI thread with PSO misses in it or the frame before
  loading     async loading flushes and synchronous reads (FlushAsyncLoading, SyncReadWait)
  steps       the simulation steps (SimulationSteps); "steps2" when the frame ran 2 or more
  audio, physics, scripts, population, peds, vehicles, draw:<scope>
              the port's other game thread scopes
  render:<col>, rhi, gpu:<col>
              the render thread, RHI thread or GPU bound the frame
  pacing      no thread was busy for most of the frame (waits, the OS, presentation)

A frame's cause is the group with the largest excess over its columns' medians on the thread
that bound the frame. Columns come from Unreal's CSV profiler (-csvCaptureFrames) and the
port's SaUnreal category (Source/SaUnreal/Public/SaProfile.h).
"""
from __future__ import annotations

import argparse
import csv
import json
import math
import statistics
import sys
from collections import Counter, defaultdict

GAME_GROUPS = {
    "create": ("SaUnreal/GameThread/CreateComponent", "SaUnreal/GameThread/RwObjectChanged",
               "Exclusive/GameThread/EndOfFrameUpdates", "Exclusive/GameThread/InitRenderResource",
               "Exclusive/GameThread/EventWait/EndOfFrameUpdates", "SaUnreal/GameThread/HlodDraw"),
    "gc": ("Exclusive/GameThread/GarbageCollection", "Exclusive/GameThread/GarbageCollectionFull"),
    "textures": ("Exclusive/GameThread/RenderAssetStreaming", "Exclusive/GameThread/UpdateStreamingState",
                 "Exclusive/GameThread/EventWait/RenderAssetStreaming"),
    "loading": ("Exclusive/GameThread/FlushAsyncLoading", "Exclusive/GameThread/AsyncLoading",
                "SaUnreal/GameThread/SyncReadWait"),
    "audio": ("SaUnreal/GameThread/StepAudio", "Exclusive/GameThread/Audio"),
    "physics": ("Exclusive/GameThread/Physics", "Exclusive/GameThread/SyncBodies",
                "Exclusive/GameThread/EventWait/StartPhysics", "Exclusive/GameThread/EventWait/EndPhysics"),
    "scripts": ("SaUnreal/GameThread/StepScripts",),
    "population": ("SaUnreal/GameThread/StepPopulation", "SaUnreal/GameThread/StepTraffic",
                   "SaUnreal/GameThread/SpawnAmbientPed", "SaUnreal/GameThread/TrafficCarSpawn",
                   "SaUnreal/GameThread/TrafficRemove"),
    "streaming-step": ("SaUnreal/GameThread/StepStreaming",),
}
RENDER_CREATE = ("Exclusive/RenderThread/AddPrimitiveSceneInfos", "Exclusive/RenderThread/RemovePrimitiveSceneInfos",
                 "Exclusive/RenderThread/FPrimitiveSceneInfo_CacheMeshDrawCommands",
                 "Exclusive/RenderThread/InitRenderResource", "Exclusive/RenderThread/UpdatePrimitiveInstances",
                 "Exclusive/RenderThread/ConsolidateInstanceDataAllocations")
# Inclusive port scopes that hold the scopes above; not ranked themselves.
PARENTS = {"SaUnreal/GameThread/GameModeTick", "SaUnreal/GameThread/SimulationSteps", "SaUnreal/GameThread/DrawFrame",
           "SaUnreal/GameThread/WorldDraw"}
THREADS = ("GameThreadTime", "RenderThreadTime", "RHIThreadTime", "GPUTime")


def read_profile(path: str) -> tuple[list[str], list[list[str]]]:
    csv.field_size_limit(1 << 30)
    with open(path, newline="", encoding="utf-8", errors="replace") as handle:
        rows = list(csv.reader(handle))
    header = rows[0]
    data = []
    for row in rows[1:]:
        if not row or row[0].startswith("[") or row[0] == header[0]:
            break
        data.append(row)
    return header, data


def number(text: str) -> float:
    try:
        return float(text)
    except ValueError:
        return 0.0


def percentile(ordered: list[float], fraction: float) -> float:
    if not ordered:
        return 0.0
    rank = min(max(math.ceil(fraction * len(ordered)), 1), len(ordered))
    return ordered[rank - 1]


def analyse(path: str, warmup: float, limit: float, listed: int, out=sys.stdout) -> dict:
    header, data = read_profile(path)
    column = {}
    for index, name in enumerate(header):
        column.setdefault(name, index)
    elapsed = 0.0
    rows = []
    for row in data:
        elapsed += number(row[column["FrameTime"]]) / 1000.0
        if elapsed >= warmup:
            rows.append(row)
    if not rows:
        raise SystemExit(f"{path}: no frames after {warmup} s")

    def col(name: str) -> list[float]:
        index = column.get(name)
        if index is None:
            return [0.0] * len(rows)
        return [number(row[index]) if index < len(row) else 0.0 for row in rows]

    frame = col("FrameTime")
    ordered = sorted(frame)
    seconds = sum(frame) / 1000.0
    steps = col("SaUnreal/StepsThisFrame")
    jitter = sorted(abs(frame[i] - frame[i - 1]) for i in range(1, len(frame)))
    result = {
        "path": path,
        "frames": len(frame),
        "seconds": seconds,
        "limit_ms": limit,
        "mean": statistics.fmean(frame),
        "p50": percentile(ordered, 0.5),
        "p95": percentile(ordered, 0.95),
        "p99": percentile(ordered, 0.99),
        "max": ordered[-1],
        "over": sum(1 for v in frame if v > limit),
        "jitter_p95": percentile(jitter, 0.95),
        "jitter_p99": percentile(jitter, 0.99),
    }
    result["over_per_min"] = result["over"] / seconds * 60.0
    by_steps = defaultdict(list)
    for ms, n in zip(frame, steps):
        by_steps[min(int(n), 3)].append(ms)
    result["steps"] = {str(n): [len(v), statistics.fmean(v), percentile(sorted(v), 0.99)] for n, v in sorted(by_steps.items())}

    names = [n for n in header if n.startswith(("Exclusive/", "SaUnreal/GameThread/", "GPU/"))]
    values = {n: col(n) for n in set(names) | set(THREADS)}
    medians = {n: statistics.median(values[n]) for n in values}
    psomiss = col("PSO/PSOMissesOnHitch")
    psomiss_all = col("PSO/PSOMisses")
    grouped_game = {c for cols in GAME_GROUPS.values() for c in cols}

    def excess(name: str, i: int) -> float:
        return values[name][i] - medians[name] if name in values else 0.0

    causes = Counter()
    cause_ms = defaultdict(float)
    details = []
    for i, ms in enumerate(frame):
        if ms <= limit:
            continue
        threads = {t: values[t][i] for t in THREADS if t in column}
        bound = max(threads, key=threads.get)
        if threads[bound] < 0.6 * ms:
            cause = "pacing"
        elif bound == "GameThreadTime":
            groups = {g: sum(excess(c, i) for c in cols) for g, cols in GAME_GROUPS.items()}
            groups["steps2" if steps[i] >= 2 else "steps"] = sum(
                excess(c, i) for c in ("SaUnreal/GameThread/StepPed", "SaUnreal/GameThread/StepVehicle",
                                       "SaUnreal/GameThread/TrafficCarsStep"))
            for name in names:
                if name.startswith("SaUnreal/GameThread/Draw") and name not in PARENTS and name not in grouped_game:
                    groups["draw:" + name.split("/")[-1][4:]] = excess(name, i)
                elif name.startswith("Exclusive/GameThread/") and name not in grouped_game:
                    groups.setdefault("engine:" + name.split("/", 2)[2], excess(name, i))
            cause = max(groups, key=groups.get)
        elif bound in ("RenderThreadTime", "RHIThreadTime") and (psomiss[i] > 0 or (i and psomiss[i - 1] > 0)
                                                                 or psomiss_all[i] > 0):
            cause = "pso"
        elif bound == "RenderThreadTime":
            create = sum(excess(c, i) for c in RENDER_CREATE)
            others = {name: excess(name, i) for name in names
                      if name.startswith("Exclusive/RenderThread/") and name not in RENDER_CREATE}
            top = max(others, key=others.get) if others else ""
            cause = "create" if create >= others.get(top, 0.0) else "render:" + top.split("/")[-1]
        elif bound == "RHIThreadTime":
            cause = "rhi"
        else:
            gpu = {name: excess(name, i) for name in names if name.startswith("GPU/")}
            cause = "gpu:" + (max(gpu, key=gpu.get).split("/")[-1] if gpu else "?")
        causes[cause] += 1
        cause_ms[cause] += ms - result["p50"]
        details.append((ms, i, cause, threads, steps[i]))
    result["causes"] = {c: [n, cause_ms[c] / n] for c, n in causes.most_common()}

    print(path, file=out)
    print(f"  {len(frame)} frames, {seconds:.1f} s after {warmup:g} s: mean {result['mean']:.2f}  p50 {result['p50']:.2f}  "
          f"p95 {result['p95']:.2f}  p99 {result['p99']:.2f}  max {result['max']:.2f} ms", file=out)
    print(f"  over {limit:g} ms: {result['over']} ({result['over_per_min']:.1f}/min); frame-to-frame change p95 "
          f"{result['jitter_p95']:.2f}, p99 {result['jitter_p99']:.2f} ms", file=out)
    print("  by game steps: " + ", ".join(f"{n}{'+' if n == '3' else ''}: {v[0]} frames mean {v[1]:.2f} p99 {v[2]:.2f}"
                                          for n, v in result["steps"].items()), file=out)
    if causes:
        print(f"  causes of frames over {limit:g} ms (count, mean ms over p50):", file=out)
        for c, n in causes.most_common():
            print(f"    {n:5}  {cause_ms[c] / n:6.2f}  {c}", file=out)
        print(f"  slowest {min(listed, len(details))}:", file=out)
        for ms, i, cause, threads, n in sorted(details, reverse=True)[:listed]:
            t = " ".join(f"{k.replace('ThreadTime', '').replace('Time', '')} {v:.1f}" for k, v in threads.items())
            print(f"    #{i:6} {ms:6.2f} ms [{t}] steps {n:g}: {cause}", file=out)
    return result


def table(paths: list[str]) -> None:
    print(f"{'run':40} {'p50':>6} {'p95':>6} {'p99':>6} {'max':>7} {'>lim':>5} {'/min':>6} {'dt p99':>7}")
    for path in paths:
        with open(path, encoding="utf-8") as handle:
            r = json.load(handle)
        name = path.replace("\\", "/").rsplit("/", 1)[-1].removesuffix(".json")
        print(f"{name:40} {r['p50']:6.2f} {r['p95']:6.2f} {r['p99']:6.2f} {r['max']:7.2f} {r['over']:5} "
              f"{r['over_per_min']:6.1f} {r['jitter_p99']:7.2f}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("profile", nargs="?")
    parser.add_argument("--warmup", type=float, default=20.0)
    parser.add_argument("--limit", type=float, default=8.0, help="a long frame, ms")
    parser.add_argument("--list", type=int, default=15)
    parser.add_argument("--json")
    parser.add_argument("--table", nargs="+", help="JSON files of earlier runs")
    args = parser.parse_args()
    if args.table:
        table(args.table)
        return 0
    if not args.profile:
        parser.error("a profile or --table")
    result = analyse(args.profile, args.warmup, args.limit, args.list)
    if args.json:
        with open(args.json, "w", encoding="utf-8") as handle:
            json.dump(result, handle, indent=1)
    return 0


if __name__ == "__main__":
    sys.exit(main())
