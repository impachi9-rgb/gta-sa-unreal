"""Report of tools/slod_frames.ps1: per shot and mode, the CSV profile's mean and p95 of frame,
game thread, render thread and GPU time, the mean draw calls and primitives, the RHI memory the
log's rhi.DumpMemory printed, and the chain's smoke line.

    python tools/slod_frames_report.py <folder of slod_frames.ps1>
"""
import csv
import re
import sys
from pathlib import Path

COLUMNS = [("frame", "FrameTime"), ("game", "GameThreadTime"), ("render", "RenderThreadTime"),
           ("gpu", "GPUTime"), ("draws", "RHI/DrawCalls"), ("prims", "RHI/PrimitivesDrawn")]


def read_csv(path):
    with open(path, newline="", encoding="utf-8", errors="replace") as handle:
        rows = list(csv.reader(handle))
    if not rows:
        return {}
    header = rows[0]
    # The first column is EVENTS (mostly empty); the metadata rows at the end are shorter.
    frame = header.index("FrameTime") if "FrameTime" in header else 1
    data = [r for r in rows[1:] if len(r) == len(header) and re.match(r"^-?[\d.]+$", r[frame] or "x")]
    out = {}
    for key, column in COLUMNS:
        if column not in header:
            continue
        index = header.index(column)
        values = sorted(float(r[index]) for r in data if r[index])
        if values:
            out[key] = (sum(values) / len(values), values[min(len(values) - 1, int(len(values) * 0.95))])
    out["frames"] = len(data)
    return out


def read_log(path):
    text = path.read_text(encoding="utf-8", errors="replace") if path.exists() else ""
    # rhi.DumpMemory ends with a line "<n>MB total" (LogMemory's "... MB total" lines are the machine's).
    memory = re.findall(r"\]\s*(\d+(?:\.\d+)?)MB total", text)
    chain = re.findall(r"LOD chain: [^\r\n]*", text)
    proxies = re.findall(r"Far proxies[^\r\n]*", text)
    return (memory[-1] if memory else "?"), (chain[-1] if chain else ""), (proxies[-1] if proxies else "")


def main():
    folder = Path(sys.argv[1])
    names = sorted({p.stem.rsplit("-", 1)[0] for p in folder.glob("*.log")})
    for name in names:
        for mode in ("chain", "original"):
            log = folder / f"{name}-{mode}.log"
            if not log.exists():
                continue
            stats = read_csv(folder / f"{name}-{mode}.csv") if (folder / f"{name}-{mode}.csv").exists() else {}
            memory, chain, proxies = read_log(log)
            parts = [f"{name:10} {mode:8}", f"frames {stats.get('frames', 0):4}"]
            for key, _ in COLUMNS:
                if key in stats:
                    mean, p95 = stats[key]
                    parts.append(f"{key} {mean:.0f}/{p95:.0f}" if key in ("draws", "prims") else f"{key} {mean:.2f}/{p95:.2f} ms")
            parts.append(f"RHI memory {memory} MB")
            print("  ".join(parts))
            for line in (chain, proxies):
                if line:
                    print(f"{'':20}{line}")


if __name__ == "__main__":
    main()
