"""Report of tools/nanite_probe.ps1: per view, the CSV profile of the probe level without and with
Nanite side by side (mean and p95 of frame, game, render thread and GPU time; mean draw calls and
primitives), and the RHI memory the log's last rhi.DumpMemory printed when there is one.

    python tools/nanite_probe_report.py <folder of nanite_probe.ps1>
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from slod_frames_report import COLUMNS, read_csv, read_log  # noqa: E402


def main():
    folder = Path(sys.argv[1])
    views = sorted({p.stem.split("-", 2)[2] for p in folder.glob("nanite-*-*.csv")})
    for view in views:
        for level in ("off", "on"):
            path = folder / f"nanite-{level}-{view}.csv"
            if not path.exists():
                continue
            stats = read_csv(path)
            parts = [f"{view:8} nanite {level:3}", f"frames {stats.get('frames', 0):4}"]
            for key, _ in COLUMNS:
                if key in stats:
                    mean, p95 = stats[key]
                    parts.append(f"{key} {mean:.0f}/{p95:.0f}" if key in ("draws", "prims") else f"{key} {mean:.2f}/{p95:.2f} ms")
            parts.append(f"RHI memory {read_log(folder / f'nanite-{level}.log')[0]} MB (last view)")
            print("  ".join(parts))


if __name__ == "__main__":
    main()
