"""Ranks the timer statistics tools/run_frame_profile.ps1 -Insights exports (timers-<thread>.csv,
UnrealInsights' TimingInsights.ExportTimerStatistics) by exclusive time per frame: where the game,
render, RHI and GPU threads spend an average frame (docs/notes/frame-budget.ru.md).

    python tools/insights_report.py build/frame-profile/<name> [--top 30]
"""
import argparse
import csv
import os


def read(path):
    with open(path, newline="", encoding="utf-8-sig") as f:
        return list(csv.DictReader(f))


def number(row, *names):
    for n in names:
        if n in row and row[n] not in ("", None):
            try:
                return float(row[n])
            except ValueError:
                pass
    return 0.0


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("folder")
    parser.add_argument("--top", type=int, default=30)
    parser.add_argument("--frames", type=float, default=0, help="frames in the window (default: FEngineLoop::Tick's count)")
    args = parser.parse_args()
    groups = ["game", "render", "rhi", "gpu"]
    tables = {}
    for g in groups:
        path = os.path.join(args.folder, f"timers-{g}.csv")
        if os.path.exists(path):
            tables[g] = read(path)
    frames = args.frames
    if not frames and "game" in tables:
        for r in tables["game"]:
            if r.get("Name") in ("FEngineLoop::Tick", "Frame"):
                frames = max(frames, number(r, "Count"))
    if not frames:
        frames = 1
        print("frame count unknown: totals in ms")
    print(f"frames in the window: {frames:.0f}")
    for g, rows in tables.items():
        rows.sort(key=lambda r: -number(r, "Excl", "ExclTotal"))
        total = sum(number(r, "Excl", "ExclTotal") for r in rows)
        print(f"\n{g}: exclusive {total * 1000 / frames:.3f} ms a frame")
        print(f"  {'timer':60s} {'excl ms/f':>9s} {'incl ms/f':>9s} {'calls/f':>8s}")
        for r in rows[: args.top]:
            excl = number(r, "Excl", "ExclTotal") * 1000 / frames
            incl = number(r, "Incl", "InclTotal") * 1000 / frames
            calls = number(r, "Count") / frames
            print(f"  {r.get('Name', '?')[:60]:60s} {excl:9.3f} {incl:9.3f} {calls:8.1f}")


if __name__ == "__main__":
    main()
