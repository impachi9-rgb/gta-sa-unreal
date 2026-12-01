#!/usr/bin/env python3
"""Summarises a camera frame trace (-SaTraceFrames=, docs/notes/frame-camera.ru.md).

One record per run of the follow camera: each drawn frame, or each step of a replayed trace.
The summary shows the time steps the camera ran with, how far the view turned per mouse count
(it must not depend on the frame's length), and the frames where the view turned without the
mouse by more than --still (a camera that sways or "returns" shows up there).

    python tools/trace_frames.py build/traces/frames.txt [--still 1e-3] [--list 20]
"""
from __future__ import annotations

import argparse
import math
import statistics
import sys


def read(path: str) -> tuple[list[str], list[dict[str, float]]]:
    fields: list[str] = []
    rows: list[dict[str, float]] = []
    with open(path, encoding="utf-8") as handle:
        for line in handle:
            if line.startswith("# fields "):
                fields = line[9:].split()
                continue
            if not line.strip() or line.startswith("#"):
                continue
            values = line.split()
            if len(values) != len(fields):
                raise SystemExit(f"{path}: a record of {len(values)} values for {len(fields)} fields")
            rows.append({name: float(value) for name, value in zip(fields, values)})
    if not fields:
        raise SystemExit(f"{path}: no '# fields' line")
    return fields, rows


def yaw_pitch(row: dict[str, float]) -> tuple[float, float]:
    fx, fy, fz = row["view_fx"], row["view_fy"], row["view_fz"]
    return math.atan2(fy, fx), math.asin(max(-1.0, min(1.0, fz)))


def wrap(angle: float) -> float:
    while angle > math.pi:
        angle -= 2 * math.pi
    while angle < -math.pi:
        angle += 2 * math.pi
    return angle


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("trace")
    parser.add_argument("--still", type=float, default=1e-3, help="radians a frame without mouse may turn")
    parser.add_argument("--list", type=int, default=20, help="how many such frames to list")
    args = parser.parse_args(argv)
    _, rows = read(args.trace)
    if len(rows) < 2:
        print("fewer than two records")
        return 1
    steps = [r["time_step"] for r in rows]
    real = [b["real_ms"] - a["real_ms"] for a, b in zip(rows, rows[1:])]
    print(f"records {len(rows)}, steps {int(rows[0]['step'])}..{int(rows[-1]['step'])}")
    print(f"time step: min {min(steps):.4f} median {statistics.median(steps):.4f} max {max(steps):.4f}")
    if any(real):
        print(f"real ms between records: median {statistics.median(real):.3f} max {max(real):.3f}")
    per_count: dict[int, list[float]] = {}
    still: list[tuple[float, dict[str, float]]] = []
    for a, b in zip(rows, rows[1:]):
        if int(a["cam_mode"]) != int(b["cam_mode"]):
            continue
        ya, pa = yaw_pitch(a)
        yb, pb = yaw_pitch(b)
        turn = math.hypot(wrap(yb - ya), pb - pa)
        if b["mouse_x"] != 0.0:
            per_count.setdefault(int(b["cam_mode"]), []).append(-wrap(yb - ya) / b["mouse_x"])
        elif b["mouse_y"] == 0.0 and turn > args.still:
            still.append((turn, b))
    for mode, values in sorted(per_count.items()):
        if len(values) > 2:
            print(f"mode {mode}: front yaw per mouse x count: median {statistics.median(values):.7f}, "
                  f"spread (p10..p90) {sorted(values)[len(values) // 10]:.7f}..{sorted(values)[len(values) * 9 // 10]:.7f}, "
                  f"n={len(values)}")
    print(f"frames that turned more than {args.still} rad without the mouse: {len(still)}")
    for turn, row in sorted(still, key=lambda item: -item[0])[: args.list]:
        print(f"  frame {int(row['frame'])} step {int(row['step'])} mode {int(row['cam_mode'])} "
              f"time_step {row['time_step']:.4f}: {turn:.5f} rad")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
