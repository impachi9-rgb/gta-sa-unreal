"""Side-by-side table of -SaPerf reports (Saved/Perf/<name>.json, FSaFrameRecorder).

For each pair of report folders (before, after) and each report name found in both, prints the
warm frames' frame time p50/p95/p99/p99.9, the game, render and RHI thread and GPU p50/p95, the
draw calls and primitives p50/p95 and the peak RAM as one Markdown table row per folder.

  python tools/perf_compare.py <folder> [<folder> ...] [--label name ...]
"""
import argparse
import glob
import json
import os
import sys


def row(label, name, data):
    w = data["warm"]

    def p(key, q):
        part = w.get(key)
        return "%.2f" % part[q] if part else "-"

    def n(key, q):
        part = w.get(key)
        return "%.0f" % part[q] if part else "-"

    return "| %s | %s | %s / %s / %s / %s | %s / %s | %s / %s | %s / %s | %s / %s | %s / %s | %s | %.0f |" % (
        name, label, p("frame_ms", "p50"), p("frame_ms", "p95"), p("frame_ms", "p99"), p("frame_ms", "p999"),
        p("game_thread_ms", "p50"), p("game_thread_ms", "p95"), p("render_thread_ms", "p50"), p("render_thread_ms", "p95"),
        p("rhi_thread_ms", "p50"), p("rhi_thread_ms", "p95"), p("gpu_ms", "p50"), p("gpu_ms", "p95"),
        n("draw_calls", "p50"), n("draw_calls", "p95"), w.get("frames_over_16_7ms", "-"), data.get("peak_used_physical_mb", 0))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("folders", nargs="+")
    parser.add_argument("--label", action="append", default=[])
    args = parser.parse_args()
    labels = args.label + [os.path.basename(os.path.normpath(f)) for f in args.folders[len(args.label):]]
    names = sorted({os.path.splitext(os.path.basename(p))[0] for f in args.folders for p in glob.glob(os.path.join(f, "*.json"))})
    print("| report | run | frame p50 / p95 / p99 / p99.9, ms | game p50/p95 | render p50/p95 | RHI p50/p95 | GPU p50/p95 "
          "| draw calls p50/p95 | > 16.7 ms | peak RAM, MB |")
    print("|---|---|---|---|---|---|---|---|---|---|")
    for name in names:
        for folder, label in zip(args.folders, labels):
            path = os.path.join(folder, name + ".json")
            if os.path.exists(path):
                with open(path, encoding="utf-8") as f:
                    print(row(label, name, json.load(f)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
