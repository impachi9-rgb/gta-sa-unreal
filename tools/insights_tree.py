"""Where one thread's time goes, as a call tree: reads the timing events UnrealInsights exports
(TimingInsights.ExportTimingEvents ... -columns=ThreadName,TimerName,StartTime,EndTime,Depth, one
thread; tools/insights_export.ps1 -Events) and prints, per call path, the inclusive and exclusive
milliseconds per frame (frames: the depth-0 --frame events) down to --min ms.

    python tools/insights_tree.py <events.csv> [--min 0.02] [--depth 6]
"""
import argparse
import csv
from collections import defaultdict


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("events")
    parser.add_argument("--min", type=float, default=0.02)
    parser.add_argument("--depth", type=int, default=6)
    parser.add_argument("--frame", default="Frame", help="the depth-0 timer that marks one frame")
    args = parser.parse_args()
    incl = defaultdict(float)
    excl = defaultdict(float)
    calls = defaultdict(int)
    stack = []  # (path, end)
    frames = 0
    with open(args.events, newline="", encoding="utf-8-sig") as f:
        for row in csv.DictReader(f):
            depth = int(row["Depth"])
            start, end = float(row["StartTime"]), float(row["EndTime"])
            dur = (end - start) * 1000.0
            del stack[depth:]
            if depth == 0 and row["TimerName"] == args.frame:
                frames += 1
            path = (stack[-1][0] + (row["TimerName"],)) if stack else (row["TimerName"],)
            incl[path] += dur
            excl[path] += dur
            calls[path] += 1
            if stack:
                excl[stack[-1][0]] -= dur
            stack.append((path, end))
    frames = max(frames, 1)
    print(f"frames ({args.frame} events): {frames}")
    children = defaultdict(list)
    for p in incl:
        children[p[:-1]].append(p)

    def show(parent, level):
        for p in sorted(children.get(parent, []), key=lambda p: -incl[p]):
            i = incl[p] / frames
            if i < args.min:
                continue
            print(f"{'  ' * level}{p[-1][:70]:70s} incl {i:7.3f} excl {excl[p] / frames:7.3f} calls {calls[p] / frames:7.1f}")
            if level + 1 < args.depth:
                show(p, level + 1)

    show((), 0)


if __name__ == "__main__":
    main()
