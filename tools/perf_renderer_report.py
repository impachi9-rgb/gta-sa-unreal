"""The report of tools/perf_renderer.ps1: forward against deferred, per route and configuration.

Every folder is one configuration (<prefix>-<config>, as perf_renderer.ps1 names them) holding
tools/perf_routes.ps1's <label>-<route>-<n>.json (FSaFrameRecorder: the warm part after the route's
warm-up). Per route and configuration, the mean over the runs of: frame mean and p99, GPU p50 and
p99, render thread p50 and p99, draw calls and primitives p50, the peak video memory; and the change
of each against the first configuration (the reference, fwd-msaa4 by default).

Each run's "rendering" block (renderer, RHI, feature level, AA method, screen percentage) is checked
against what the configuration's name asks for; a mismatch is listed under the table: a forward run
where deferred was meant (the package was started without its profile, tools/renderer_args.ps1), a
deferred run on SM5 where SM6 was meant, a method another setting overrode.

    python tools/perf_renderer_report.py build/perf-routes/renderer-fwd-msaa4 build/perf-routes/renderer-def-taa \\
        --prefix renderer --sizes build/perf-routes/renderer-sizes.json --markdown build/perf-routes/renderer-report.md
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
METHODS = {"none": 0, "fxaa": 1, "taa": 2, "msaa": 3, "tsr": 4, "smaa": 5}


def expected(config):
    """What a configuration name of perf_renderer.ps1 asks for: renderer, AA method, scale, level."""
    kind, _, rest = config.partition("-")
    want = {"renderer": "forward" if kind == "fwd" else "deferred"}
    match = re.match(r"(sm5-)?(\d+)?([a-z0-9]+)$", rest)
    if not match:
        return want
    sm5, scale, mode = match.groups()
    if scale:
        want["screen_percentage"] = float(scale)
    if mode == "msaa4" or (mode == "spatial" and kind == "fwd"):
        want["anti_aliasing_method"] = METHODS["msaa"]
        want["msaa_count"] = 4
    elif mode == "noaa":
        want["anti_aliasing_method"] = METHODS["none"]
    elif mode in METHODS:
        want["anti_aliasing_method"] = METHODS[mode]
    if want["renderer"] == "deferred":
        want["feature_level"] = "SM5" if sm5 else "SM6"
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
    parser.add_argument("--prefix", default="renderer")
    parser.add_argument("--sizes", help="perf_renderer.ps1's <prefix>-sizes.json")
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
    lines = [f"# Forward against deferred ({args.prefix})", "",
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
    if args.sizes and os.path.exists(args.sizes):
        with open(args.sizes, encoding="utf-8-sig") as handle:
            sizes = json.load(handle)
        lines += ["## Disk", "", "| | paks MB | package MB | shader archives MB | PSO caches KB |", "|---|---|---|---|---|"]
        for name, entry in sizes.items():
            shaders = ", ".join(f"{s['name']} {s['mb']}" for s in entry.get("shaders") or []) or "-"
            pso = ", ".join(f"{s['name']} {s['kb']}" for s in entry.get("pso_caches") or []) or "-"
            lines.append(f"| {name} | {entry.get('paks_mb')} | {entry.get('package_mb')} | {shaders} | {pso} |")
        lines.append("")
        for name, entry in sizes.items():
            for line in entry.get("cook_log") or []:
                lines.append(f"- {name} cook: `{line}`")
        lines.append("")
    text = "\n".join(lines)
    print(text)
    if args.markdown:
        with open(args.markdown, "w", encoding="utf-8") as handle:
            handle.write(text)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
