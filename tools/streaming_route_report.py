#!/usr/bin/env python3
"""Streaming route report of an Unreal CSV profile (docs/plan-streaming.ru.md stage 0,
docs/notes/streaming.ru.md): frame time, hitches by cause, draw calls per pass, LOD swaps.

    python tools/streaming_route_report.py <profile.csv> [--warmup 5] [--json out.json] [--list 10]

Frame time: p50 / p95 / p99 / p99.9 / max of FrameTime and of each thread after the warm-up, and
frames over 16.7 and 33.3 ms per 10 000.

Hitches: frames over 2 x the median frame time. Each is put down to the cause with the largest
excess over its own median in that frame:
  mesh      first draw of new meshes on the render thread: the render (or RHI) thread's excess,
            when the frame or the two before it created models or instance components, compiled
            shaders or missed the PSO cache
  instances instance add / remove and the fade updates on the game thread (RwObjectChanged,
            CreateComponent, DeleteModel, FadeRenderState)
  car       a car built (CarBuildMeshes and the car / traffic spawn scopes around it; nested, so
            the largest one counts)
  read      waiting for reads: SyncReadWait (CdStreamSync) and the engine's flush / load scopes
  gc        garbage collection
  other     none of these reaches a quarter of the frame's excess: the frame is listed by the
            thread that bound it ("other: render" etc.), and the engine scope (Exclusive/*, GPU/*)
            that grew the most in it is counted in a separate list
The excess of a cause is its column's value minus that column's median over the run.

Draw calls: RHI/DrawCalls and every DrawCall/<pass> column (p50 / p95): Prepass is the depth
pass, Basepass, ShadowDepths, Translucency, SingleLayerWater and the rest as Unreal names them.

LOD swaps: SaUnreal/LodSwapsInstant (sa::LodSwapMeter, instant swaps at any distance per frame):
the share of frames with one, and of the hitches with one.
"""
from __future__ import annotations

import argparse
import json
import os
import statistics
import sys
from collections import Counter

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from frame_profile_report import number, percentile, read_profile  # noqa: E402

THREADS = ("GameThreadTime", "RenderThreadTime", "RHIThreadTime", "GPUTime")
INSTANCE_SCOPES = ("SaUnreal/GameThread/RwObjectChanged", "SaUnreal/GameThread/CreateComponent",
                   "SaUnreal/GameThread/DeleteModel", "SaUnreal/GameThread/FadeRenderState")
CAR_SCOPES = ("SaUnreal/GameThread/CarBuildMeshes", "SaUnreal/GameThread/CarVisualSetup",
              "SaUnreal/GameThread/CarPhysicsSetup", "SaUnreal/GameThread/CarMeshComponent",
              "SaUnreal/GameThread/CarSharedMeshBuild", "SaUnreal/GameThread/TrafficCreate",
              "SaUnreal/GameThread/TrafficCarSpawn", "SaUnreal/GameThread/TrafficSpawnActor")
NEW_MESH_COUNTS = ("SaUnreal/ModelsCreated", "SaUnreal/ComponentsCreated", "PSO/PSOMisses", "PSO/PSOMissesOnHitch")
SHADERS_CREATED = "Shaders/NumShadersCreated"  # a running total


def read_wait_column(name: str) -> bool:
    if name == "SaUnreal/GameThread/SyncReadWait":
        return True
    if not name.startswith(("Exclusive/GameThread/", "FileIO/GameThread/")):
        return False
    lowered = name.lower()
    return any(key in lowered for key in ("flushasync", "asyncload", "loadpackage", "flushrendering", "waitfor"))


def gc_column(name: str) -> bool:
    return name.startswith("Exclusive/GameThread/") and ("GarbageCollection" in name or "/GC" in name)


def dist(values: list[float]) -> dict:
    ordered = sorted(values)
    return {"p50": percentile(ordered, 0.5), "p95": percentile(ordered, 0.95), "p99": percentile(ordered, 0.99),
            "p999": percentile(ordered, 0.999), "max": ordered[-1] if ordered else 0.0}


def analyse(path: str, warmup: float) -> dict:
    header, data = read_profile(path)
    column = {name: index for index, name in enumerate(header)}
    if "FrameTime" not in column:
        raise SystemExit(f"{path}: no FrameTime column")
    elapsed = 0.0
    rows = []
    at = []  # seconds of captured time at the end of each kept frame
    for row in data:
        elapsed += number(row[column["FrameTime"]]) / 1000.0
        if elapsed >= warmup:
            rows.append(row)
            at.append(elapsed)
    if not rows:
        raise SystemExit(f"{path}: no frames after {warmup} s")

    def col(name: str) -> list[float]:
        index = column.get(name)
        if index is None:
            return [0.0] * len(rows)
        return [number(row[index]) if index < len(row) else 0.0 for row in rows]

    frame = col("FrameTime")
    seconds = sum(frame) / 1000.0
    result = {"path": path, "frames": len(rows), "seconds": seconds, "frame": dist(frame),
              "over_16_7_per_10k": sum(1 for v in frame if v > 16.7) / len(frame) * 10000.0,
              "over_33_3_per_10k": sum(1 for v in frame if v > 33.3) / len(frame) * 10000.0,
              "over_16_7": sum(1 for v in frame if v > 16.7), "over_33_3": sum(1 for v in frame if v > 33.3)}
    result["threads"] = {name: dist(col(name)) for name in THREADS if name in column}

    # Hitches.
    median = statistics.median(frame)
    limit = 2.0 * median
    cache: dict[str, list[float]] = {}
    medians: dict[str, float] = {}

    def values(name: str) -> list[float]:
        if name not in cache:
            cache[name] = col(name)
            medians[name] = statistics.median(cache[name])
        return cache[name]

    def excess(name: str, index: int) -> float:
        return max(values(name)[index] - medians[name], 0.0)

    shaders = col(SHADERS_CREATED)
    shader_delta = [0.0] + [max(shaders[i] - shaders[i - 1], 0.0) for i in range(1, len(shaders))]
    # Counts of -1 mean "not measured" (PSO stats without a PSO cache).
    new_mesh = [sum(max(values(name)[i], 0.0) for name in NEW_MESH_COUNTS if name in column) + shader_delta[i]
                for i in range(len(rows))]
    # Waiting for another thread (EventWait) is not a cause.
    engine_columns = [name for name in header if name.startswith(("Exclusive/", "GPU/")) and "EventWait" not in name]
    other_top = Counter()
    read_columns = [name for name in header if read_wait_column(name)]
    gc_columns = [name for name in header if gc_column(name)]
    instance_columns = [name for name in INSTANCE_SCOPES if name in column]
    car_columns = [name for name in CAR_SCOPES if name in column]
    swaps = col("SaUnreal/LodSwapsInstant")
    causes = Counter()
    cause_excess = Counter()
    hitches = []
    for i, ms in enumerate(frame):
        if ms <= limit:
            continue
        recent_mesh = any(new_mesh[j] > 0 for j in range(max(i - 2, 0), i + 1))
        render = max(excess("RenderThreadTime", i) if "RenderThreadTime" in column else 0.0,
                     excess("RHIThreadTime", i) if "RHIThreadTime" in column else 0.0)
        found = {
            "mesh": render if recent_mesh else 0.0,
            "instances": sum(excess(name, i) for name in instance_columns),
            "car": max((excess(name, i) for name in car_columns), default=0.0),
            "read": sum(excess(name, i) for name in read_columns),
            "gc": sum(excess(name, i) for name in gc_columns),
        }
        cause, amount = max(found.items(), key=lambda item: item[1])
        if amount < 0.25 * (ms - median):
            threads = {name: values(name)[i] for name in THREADS if name in column}
            bound = max(threads, key=threads.get).replace("ThreadTime", "").replace("Time", "").lower() if threads else "?"
            cause = f"other: {bound}"
            # The engine scope that grew the most in that frame, for the "other" list.
            top = max(engine_columns, key=lambda name: excess(name, i), default="")
            if top and excess(top, i) > 0.05:
                other_top[top] += 1
        causes[cause] += 1
        cause_excess[cause] += ms - median
        hitches.append({"frame": i, "at": round(at[i], 1), "ms": ms, "cause": cause, "excess": {k: round(v, 2) for k, v in found.items() if v > 0.05},
                        "swaps": swaps[i], "new_mesh": new_mesh[i]})
    result["hitch_limit_ms"] = limit
    result["hitches"] = len(hitches)
    result["hitches_per_minute"] = len(hitches) / seconds * 60.0 if seconds > 0 else 0.0
    result["hitch_causes"] = {name: [count, cause_excess[name] / count] for name, count in causes.most_common()}
    result["other_top_columns"] = dict(other_top.most_common(12))
    result["slowest"] = sorted(hitches, key=lambda h: -h["ms"])[:20]

    # Draw calls per pass.
    passes = ["RHI/DrawCalls"] + sorted(name for name in header if name.startswith("DrawCall/"))
    result["draw_calls"] = {name: dist(col(name)) for name in passes if name in column}
    # Triangles of the direct draws only: the D3D11 RHI counts no primitives for indirect draws
    # (RHIDrawIndexedPrimitiveIndirect, RHI_DRAW_CALL_INC), and the world's instanced components
    # draw indirectly through GPU Scene, so their triangles are missing here.
    if "RHI/PrimitivesDrawn" in column:
        result["triangles"] = dist(col("RHI/PrimitivesDrawn"))

    # LOD swaps.
    if "SaUnreal/LodSwapsInstant" in column:
        result["lod_swaps"] = {
            "frames_with_one_pct": sum(1 for v in swaps if v > 0) / len(swaps) * 100.0,
            "per_second": sum(swaps) / seconds if seconds > 0 else 0.0,
            "hitches_with_one_pct": (sum(1 for h in hitches if h["swaps"] > 0) / len(hitches) * 100.0) if hitches else 0.0,
        }
    return result


def print_report(result: dict, listed: int, out=sys.stdout) -> None:
    f = result["frame"]
    print(f"{result['path']}: {result['frames']} frames, {result['seconds']:.1f} s", file=out)
    print(f"  frame p50 {f['p50']:.2f}  p95 {f['p95']:.2f}  p99 {f['p99']:.2f}  p99.9 {f['p999']:.2f}  max {f['max']:.2f} ms; "
          f"> 16.7 ms {result['over_16_7']} ({result['over_16_7_per_10k']:.1f} per 10k), "
          f"> 33.3 ms {result['over_33_3']} ({result['over_33_3_per_10k']:.1f} per 10k)", file=out)
    for name, d in result["threads"].items():
        print(f"  {name:17} p50 {d['p50']:.2f}  p95 {d['p95']:.2f}  p99 {d['p99']:.2f}  max {d['max']:.2f} ms", file=out)
    print(f"  hitches (> 2 x median = {result['hitch_limit_ms']:.2f} ms): {result['hitches']} "
          f"({result['hitches_per_minute']:.1f} per minute)", file=out)
    for name, (count, mean) in result["hitch_causes"].items():
        print(f"    {count:5}  {name:16} mean excess {mean:.2f} ms", file=out)
    if result.get("other_top_columns"):
        print("    other: the engine scope that grew most (frames): " +
              ", ".join(f"{name} {count}" for name, count in result["other_top_columns"].items()), file=out)
    for h in result["slowest"][:listed]:
        excess = ", ".join(f"{k} +{v}" for k, v in h["excess"].items())
        print(f"    #{h['frame']:6} at {h.get('at', 0):6.1f} s {h['ms']:6.2f} ms {h['cause']:16} [{excess}] swaps {h['swaps']:g} new meshes {h['new_mesh']:g}",
              file=out)
    if result["draw_calls"]:
        print("  draw calls p50 / p95: " + ", ".join(
            f"{name.split('/')[-1]} {d['p50']:.0f} / {d['p95']:.0f}" for name, d in result["draw_calls"].items()), file=out)
    else:
        print("  draw calls: no RHI/DrawCalls or DrawCall/* columns in the capture", file=out)
    if "triangles" in result:
        t = result["triangles"]
        print(f"  triangles of direct draws (not GPU Scene instances) p50 / p95: {t['p50'] / 1e6:.2f} / {t['p95'] / 1e6:.2f} M", file=out)
    if "lod_swaps" in result:
        s = result["lod_swaps"]
        print(f"  instant LOD swaps: {s['per_second']:.2f}/s, frames with one {s['frames_with_one_pct']:.1f}%, "
              f"hitches with one {s['hitches_with_one_pct']:.0f}%", file=out)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("profile")
    parser.add_argument("--warmup", type=float, default=5.0)
    parser.add_argument("--json")
    parser.add_argument("--list", type=int, default=10)
    args = parser.parse_args()
    result = analyse(args.profile, args.warmup)
    print_report(result, args.list)
    if args.json:
        with open(args.json, "w", encoding="utf-8") as handle:
            json.dump(result, handle, indent=1)
    return 0


if __name__ == "__main__":
    sys.exit(main())
