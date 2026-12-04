"""The first minutes of play from a -SaWarmupLog run (tools/run_warmup.ps1,
docs/notes/loading-warmup.ru.md): frames a second and the mean frame, game, render, RHI and GPU
times per window of seconds since the game's first frame, the loading screen's lines, and when the
preload, async loading and PSO compiles were done.

    python tools/warmup_report.py build/warmup/after/game.log [--compare build/warmup/before/game.log]
"""
import argparse
import re
import sys

LINE = re.compile(
    r"Warm-up at (?P<t>\d+) s: (?P<frames>\d+) frames, frame (?P<frame>[\d.]+) ms \(longest (?P<longest>[\d.]+)\), "
    r"game (?P<game>[\d.]+), render (?P<render>[\d.]+), RHI (?P<rhi>[\d.]+), GPU (?P<gpu>[\d.]+) ms; "
    r"preload (?P<loaded>\d+) of (?P<requested>\d+)(?P<loading> \(loading\))?, async packages (?P<async>\d+), "
    r"PSOs: cache (?P<psocache>\d+) left, compiling (?P<psocompiling>\d+), precache requests (?P<precache>\d+); (?P<ours>.*)\.$")
WINDOWS = [(0, 60), (60, 120), (120, 180), (180, 300), (300, 100000)]
KEPT = ("Loading screen:", "Loading warm-up:", "Preload:", "Frontend: loading slot", "Shaders: loading screen done")


def read(path):
    rows, kept = [], []
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            m = LINE.search(line)
            if m:
                row = {k: (float(v) if k not in ("ours", "loading") else v) for k, v in m.groupdict().items()}
                row["loading"] = bool(m.group("loading"))
                rows.append(row)
            elif any(k in line for k in KEPT):
                kept.append(line.rstrip()[line.find("Log"):] if "Log" in line else line.rstrip())
    return rows, kept


def windows(rows):
    out = []
    for lo, hi in WINDOWS:
        sel = [r for r in rows if lo < r["t"] <= hi]
        if not sel:
            continue
        frames = sum(r["frames"] for r in sel)
        ms = sum(r["frames"] * r["frame"] for r in sel)
        mean = lambda key: sum(r["frames"] * r[key] for r in sel) / frames
        out.append({
            "window": f"{lo}-{min(hi, int(sel[-1]['t']))} s", "fps": frames * 1000.0 / ms, "frame": ms / frames,
            "longest": max(r["longest"] for r in sel), "game": mean("game"), "render": mean("render"),
            "rhi": mean("rhi"), "gpu": mean("gpu")})
    return out


def first_time(rows, test):
    for r in rows:
        if test(r):
            return r["t"]
    return None


def report(path):
    rows, kept = read(path)
    print(f"== {path}")
    for line in kept:
        print("  " + line)
    if not rows:
        print("  no -SaWarmupLog lines")
        return []
    print(f"  {'window':<12}{'FPS':>7}{'frame':>8}{'longest':>9}{'game':>7}{'render':>8}{'RHI':>7}{'GPU':>7}  (ms)")
    table = windows(rows)
    for w in table:
        print(f"  {w['window']:<12}{w['fps']:>7.0f}{w['frame']:>8.2f}{w['longest']:>9.1f}{w['game']:>7.2f}{w['render']:>8.2f}"
              f"{w['rhi']:>7.2f}{w['gpu']:>7.2f}")
    events = {
        "preload loaded": first_time(rows, lambda r: not r["loading"]),
        "async packages 0": first_time(rows, lambda r: r["async"] == 0),
        "PSO cache, compiles and precache requests 0": first_time(
            rows, lambda r: r["psocache"] == 0 and r["psocompiling"] == 0 and r["precache"] == 0),
    }
    for name, t in events.items():
        print(f"  {name}: {'at %.0f s of play' % t if t is not None else 'never in the log'}")
    first = rows[0]
    print(f"  first second: {first['ours']}")
    print(f"  last second:  {rows[-1]['ours']}")
    return table


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("log")
    parser.add_argument("--compare")
    args = parser.parse_args()
    after = report(args.log)
    if args.compare:
        before = report(args.compare)
        print("== FPS, compare first / this")
        for b, a in zip(before, after):
            print(f"  {b['window']:<12}{b['fps']:>7.0f} -> {a['fps']:.0f}")


if __name__ == "__main__":
    sys.exit(main())
