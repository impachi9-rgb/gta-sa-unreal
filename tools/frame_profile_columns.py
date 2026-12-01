"""Mean and percentiles of the CSV profiler's columns, side by side for runs of
tools/run_frame_profile.ps1 (docs/notes/frame-time.ru.md).

frame_profile_report.py answers "what made the slow frames slow"; this answers "where does an
average frame's time go" for a steady scene (a crowd in view): every column whose mean in any run
is at least --min ms (or that --match names), in each run, with the frame time and the threads
first.

    python tools/frame_profile_columns.py build/frame-profile/crowd-before/profile.csv \
        build/frame-profile/crowd-after/profile.csv --warmup 30 --match SaUnreal/ --min 0.05
"""
import argparse
import statistics
import sys

from frame_profile_report import read_profile

TIMED = ("Exclusive/", "GPU/", "SaUnreal/")
FIRST = ("FrameTime", "GameThreadTime", "RenderThreadTime", "RHIThreadTime", "GPUTime")


def read(path, warmup):
    # The rows as frame_profile_report.read_profile reads them (events column first, a metadata
    # row and a repeated header at the end).
    header, data = read_profile(path)
    columns = {name: [] for name in header}
    elapsed = 0.0
    index = header.index("FrameTime") if "FrameTime" in header else None
    for r in data:
        if index is not None:
            try:
                elapsed += float(r[index] or 0) / 1000.0
            except ValueError:
                pass
            if elapsed < warmup:
                continue
        for name, value in zip(header, r):
            try:
                columns[name].append(float(value))
            except ValueError:
                pass
    return {k: v for k, v in columns.items() if v}


def percentile(values, p):
    s = sorted(values)
    return s[min(len(s) - 1, int(round(p / 100.0 * (len(s) - 1))))]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("profiles", nargs="+")
    parser.add_argument("--warmup", type=float, default=30.0, help="seconds skipped at the start")
    parser.add_argument("--min", type=float, default=0.05, help="smallest mean (ms or count) listed")
    parser.add_argument("--match", action="append", default=[], help="also list columns containing this")
    args = parser.parse_args()
    runs = [read(p, args.warmup) for p in args.profiles]
    names = []
    for name in FIRST:
        if any(name in r for r in runs):
            names.append(name)
    others = set()
    for r in runs:
        for name, values in r.items():
            if name in FIRST:
                continue
            timed = name.startswith(TIMED)
            if (timed and statistics.fmean(values) >= args.min) or any(m in name for m in args.match):
                others.add(name)
    names += sorted(others, key=lambda n: -max(statistics.fmean(r[n]) if n in r else 0.0 for r in runs))
    width = max(len(n) for n in names)
    print("frames: " + "  ".join(str(len(r.get("FrameTime", []))) for r in runs))
    print(f"{'column':<{width}}  " + "  ".join(f"{'mean':>8} {'p50':>8} {'p99':>8}" for _ in runs))
    for name in names:
        cells = []
        for r in runs:
            v = r.get(name)
            cells.append(f"{statistics.fmean(v):8.3f} {percentile(v, 50):8.3f} {percentile(v, 99):8.3f}" if v else f"{'-':>8} {'-':>8} {'-':>8}")
        print(f"{name:<{width}}  " + "  ".join(cells))
    return 0


if __name__ == "__main__":
    sys.exit(main())
