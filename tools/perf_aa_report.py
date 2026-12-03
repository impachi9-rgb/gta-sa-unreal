"""The report of tools/perf_aa.ps1: anti-aliasing methods and render scales, per route and configuration.

Every folder is one configuration (<prefix>-<config>, as perf_aa.ps1 names them) holding
tools/perf_routes.ps1's <label>-<route>-<n>.json (FSaFrameRecorder: the warm part after the route's
warm-up). Per route and configuration, the mean over the runs of: frame mean and p99, GPU p50 and
p99, render thread p50 and p99, draw calls and primitives p50, the peak video memory; and the change
of each against the first configuration (the reference, tsr by default).

Each run's "rendering" block (RHI, feature level, AA method, screen percentage) is checked against what
the configuration's name asks for; a mismatch is listed under the table: a method another setting
overrode, a vendor method whose plugin is missing, D3D12 below SM6.

    python tools/perf_aa_report.py build/perf-routes/aa-tsr build/perf-routes/aa-taa --prefix aa \\
        --markdown build/perf-routes/aa-report.md
"""
import argparse
import glob
import json
import os
import re
import statistics

METRICS = [
    # (column, json path in "warm", digits)
    ("frame mean", ("frame_ms", "mean"), 2),
    ("frame p99", ("frame_ms", "p99"), 2),
    ("GPU p50", ("gpu_ms", "p50"), 2),
    ("GPU p99", ("gpu_ms", "p99"), 2),
    ("RT p50", ("render_thread_ms", "p50"), 2),
    ("RT p99", ("render_thread_ms", "p99"), 2),
    ("draws p50", ("draw_calls", "p50"), 0),
    ("prims p50 (k)", ("primitives", "p50"), 0),
]
# r.AntiAliasingMethod (Engine/Classes/Engine/EngineBaseTypes.h); DLAA is TSR's slot with the plugin.
METHODS = {"noaa": 0, "taa": 2, "spatial": 2, "tsr": 4, "tsr200": 4, "dlaa": 4, "smaa": 5}


def expected(config):
    """What a configuration name of perf_aa.ps1 asks for: AA method, scale, feature level."""
    want = {"feature_level": "SM6"}
    match = re.match(r"(\d+)?([a-z]+)$", config)
    if not match:
        return want
    scale, mode = match.groups()
    want["screen_percentage"] = float(scale) if scale else 100.0
    if mode in METHODS:
        want["anti_aliasing_method"] = METHODS[mode]
    return want


def load(folder, prefix):
    label = os.path.basename(os.path.normpath(folder))
    config = label[len(prefix) + 1:] if prefix and label.startswith(prefix + "-") else label
    routes = {}
    problems = []
    for path in sorted(glob.glob(os.path.join(folder, f"{glob.escape(label)}-*.json"))):
        match = re.match(re.escape(label) + r"-(.+)-(\d+)\.json$", os.path.basename(path))
        if not match:
            continue
        with open(path, encoding="utf-8") as handle:
            report = json.load(handle)
        warm = report.get("warm", {})
        row = {}
        for name, (group, stat), _ in METRICS:
            value = warm.get(group, {}).get(stat)
            if value is not None:
                row[name] = value / 1000.0 if name.startswith("prims") else value
        row["VRAM peak MB"] = report.get("peak_video_memory_mb")
        routes.setdefault(match.group(1), []).append(row)
        rendering = report.get("rendering")
        if rendering is None:
            problems.append(f"{os.path.basename(path)}: no \"rendering\" block (a game older than this report)")
            continue
        for key, value in expected(config).items():
            got = rendering.get(key)
            if isinstance(value, float):
                bad = got is None or abs(float(got) - value) > 0.5
            else:
                bad = got != value
            if bad:
                problems.append(f"{os.path.basename(path)}: {key} {got!r}, expected {value!r}")
    return config, routes, problems


def mean(rows, name):
    values = [r[name] for r in rows if r.get(name) is not None]
    return statistics.fmean(values) if values else None


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("folders", nargs="+")
    parser.add_argument("--prefix", default="aa")
    parser.add_argument("--markdown")
    args = parser.parse_args()

    loaded = [load(folder, args.prefix) for folder in args.folders]
    loaded = [entry for entry in loaded if entry[1]]
    if not loaded:
        print("no runs found")
        return 1
    reference = loaded[0][0]
    columns = [name for name, _, _ in METRICS] + ["VRAM peak MB"]
    digits = {name: d for name, _, d in METRICS}
    digits["VRAM peak MB"] = 0
    lines = [f"# Anti-aliasing and render scale ({args.prefix})", "",
             f"Mean over the runs of each route's warm part; in brackets the change against `{reference}`.", ""]
    routes = sorted({route for _, by_route, _ in loaded for route in by_route})
    for route in routes:
        lines += [f"## {route}", "", "| configuration | runs | " + " | ".join(columns) + " |",
                  "|---|---|" + "---|" * len(columns)]
        base = dict(loaded[0][1]).get(route, [])
        for config, by_route, _ in loaded:
            rows = by_route.get(route, [])
            if not rows:
                continue
            cells = []
            for name in columns:
                value = mean(rows, name)
                if value is None:
                    cells.append("-")
                    continue
                text = f"{value:.{digits[name]}f}"
                ref = mean(base, name)
                if config != reference and ref:
                    text += f" ({100.0 * (value - ref) / ref:+.0f} %)"
                cells.append(text)
            lines.append(f"| {config} | {len(rows)} | " + " | ".join(cells) + " |")
        lines.append("")
    problems = [p for _, _, ps in loaded for p in ps]
    lines += ["## Checks", ""]
    lines += [f"- {p}" for p in problems] if problems else ["- every run rendered with what its configuration asks for"]
    lines.append("")
    text = "\n".join(lines)
    print(text)
    if args.markdown:
        with open(args.markdown, "w", encoding="utf-8") as handle:
            handle.write(text)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
