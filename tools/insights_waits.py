#!/usr/bin/env python3
"""What the other threads did while one thread waited (bug 280, docs/notes/frame-evenness.ru.md).

    python tools/insights_waits.py <events.csv> [--thread "RenderThread 0"] [--wait WaitForVisibilityTasks]
        [--min-ms 6] [--depth 4] [--top 40]

<events.csv> is an Unreal Insights export of timing events (UnrealInsights -NoUI with
"TimingInsights.ExportTimingEvents <file> -columns=ThreadId,ThreadName,TimerName,StartTime,EndTime,Duration,Depth
-threads=* -startTime=<s> -endTime=<s>"; tools/run_frame_profile.ps1 shows how to run it without a window).
Every event of --wait on --thread longer than --min-ms is a long wait; for each timer of the other
threads (depth up to --depth) the script sums the time it ran inside those waits, exclusive of its
children, and prints the timers that took the most. The waiting thread's own events nested inside
the wait (work it picked up while waiting) are counted under "<thread> (inside the wait)".
"""
from __future__ import annotations

import argparse
import bisect
import csv
import sys
from collections import defaultdict


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("events")
    parser.add_argument("--thread", default="RenderThread 0")
    parser.add_argument("--wait", default="WaitForVisibilityTasks")
    parser.add_argument("--min-ms", type=float, default=6.0)
    parser.add_argument("--depth", type=int, default=4)
    parser.add_argument("--top", type=int, default=40)
    args = parser.parse_args()

    waits = []
    with open(args.events, newline="", encoding="utf-8", errors="replace") as handle:
        for row in csv.DictReader(handle):
            if row["ThreadName"] == args.thread and row["TimerName"] == args.wait:
                if float(row["Duration"]) * 1000.0 >= args.min_ms:
                    waits.append((float(row["StartTime"]), float(row["EndTime"])))
    waits.sort()
    if not waits:
        print(f"no {args.wait} on {args.thread} of {args.min_ms} ms or more")
        return 1
    starts = [w[0] for w in waits]
    total_wait = sum(e - s for s, e in waits)
    print(f"{len(waits)} waits of {args.wait} >= {args.min_ms} ms on {args.thread}, {total_wait * 1000.0:.1f} ms in all")

    def overlap(start: float, end: float) -> float:
        i = bisect.bisect_right(starts, end) - 1
        total = 0.0
        while i >= 0 and waits[i][1] > start:
            total += max(0.0, min(end, waits[i][1]) - max(start, waits[i][0]))
            i -= 1
            if i >= 0 and waits[i][1] < start - 1.0:
                break
        return total

    # Exclusive time: an event's overlap minus its children's, per thread by depth.
    inclusive = defaultdict(float)
    child = defaultdict(float)
    open_stack: dict[str, list] = defaultdict(list)
    threads_busy = defaultdict(float)
    with open(args.events, newline="", encoding="utf-8", errors="replace") as handle:
        for row in csv.DictReader(handle):
            depth = int(row["Depth"])
            if depth > args.depth or row["ThreadName"].startswith(("GPU", "Game Frames", "Rendering Frames")):
                continue
            start, end = float(row["StartTime"]), float(row["EndTime"])
            share = overlap(start, end)
            if share <= 0.0:
                continue
            thread = row["ThreadName"]
            name = row["TimerName"]
            if thread == args.thread:
                if name == args.wait:
                    continue
                thread = f"{thread} (inside the wait)"
            group = thread.split(" #")[0].split(" (Standby")[0]
            key = (group, name)
            inclusive[key] += share
            if depth == 0:
                threads_busy[group] += share
            # The parent is the deepest open event on this thread that contains this one.
            stack = open_stack[thread]
            while stack and stack[-1][1] <= start:
                stack.pop()
            if stack:
                child[stack[-1][2]] += share
            stack.append((start, end, key))
    exclusive = {key: inclusive[key] - child.get(key, 0.0) for key in inclusive}
    print("busy time inside the waits by thread group (top-level events):")
    for group, ms in sorted(threads_busy.items(), key=lambda x: -x[1])[:12]:
        print(f"  {ms * 1000.0:9.1f} ms  {ms / total_wait * 100.0:5.1f}%  {group}")
    print(f"timers by exclusive time inside the waits (ms, per wait):")
    for (group, name), value in sorted(exclusive.items(), key=lambda x: -x[1])[:args.top]:
        print(f"  {value * 1000.0:9.1f}  {value * 1000.0 / len(waits):6.2f}  {group}: {name}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
