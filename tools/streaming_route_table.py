#!/usr/bin/env python3
"""Tables of tools/run_streaming_routes.ps1 runs (docs/notes/streaming.ru.md).

    python tools/streaming_route_table.py <build/streaming-routes> <run name> [<run name> ...]

Reads <dir>/<name>.report.json (tools/streaming_route_report.py) and <dir>/<name>.log (the
"Pop-in:", "LOD swaps:", "World pops:" and "Drive route" lines) of each run and prints three markdown tables:
frame time and hitches; draw calls per pass; pop-in and LOD swaps. A run beside which another game
process ran (<name>.others.txt) is marked "⚠экран" (a game on screen, the user playing) or "⚠фон"
(another off-screen run).
"""
from __future__ import annotations

import json
import os
import re
import sys

POP = re.compile(r"Pop-in: \w+ streaming, \d+ within 50 m and \d+ within 100 m over [\d.]+ s \(([\d.]+)/s, ([\d.]+)/s\), "
                 r"near LODs per frame ([\d.]+)")
SWAPS = re.compile(r"LOD swaps: instant LOD->HD ([\d.]+) / ([\d.]+) / ([\d.]+), HD->LOD ([\d.]+) / ([\d.]+) / ([\d.]+) per s .*?"
                   r"with a transition ([\d.]+) / ([\d.]+) per s; repeats within 1 s ([\d.]+) / ([\d.]+) / ([\d.]+) per s; "
                   r"frames with one ([\d.]+)%, worst frame (\d+)")
POPS = re.compile(r"World pops: appear ([\d.]+) / ([\d.]+) / ([\d.]+), vanish ([\d.]+) / ([\d.]+) / ([\d.]+) per s .*?"
                  r"frames with one ([\d.]+)%, worst frame (\d+)")
DRIVE = re.compile(r"Drive route finished: (\d+) m in ([\d.]+) s \(([\d.]+) m/s\), (\d+) resets")
DRIVE_PROGRESS = re.compile(r"Drive route: ([\d.]+) s, (\d+) of (\d+) m, [\d.]+ m/s now, (\d+) resets")
PASSES = ("Prepass", "Basepass", "ShadowDepths", "Translucency", "SingleLayerWater")


def fmt(value: float, digits: int = 2) -> str:
    return f"{value:.{digits}f}".replace(".", ",")


def main() -> int:
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    # The headers are Russian (docs/notes/streaming.ru.md): UTF-8 whatever the console's code page.
    sys.stdout.reconfigure(encoding="utf-8")
    folder, names = sys.argv[1], sys.argv[2:]
    runs = []
    for name in names:
        path = os.path.join(folder, f"{name}.report.json")
        if not os.path.exists(path):
            continue
        with open(path, encoding="utf-8") as handle:
            report = json.load(handle)
        text = ""
        log = os.path.join(folder, f"{name}.log")
        if os.path.exists(log):
            with open(log, encoding="utf-8", errors="replace") as handle:
                text = handle.read()
        label = name.replace("route-", "")
        others = os.path.join(folder, f"{name}.others.txt")
        if os.path.exists(others):
            with open(others, encoding="utf-8-sig", errors="replace") as handle:
                lines = [line for line in handle.read().splitlines() if line.strip()]
            if lines:
                # Another game ran beside it: the frame times are not comparable.
                label += " ⚠" + ("экран" if any("ON SCREEN" in line for line in lines) else "фон")
        runs.append((label, report, text))

    print("| прогон | кадр p50 / p95 / p99 / p99.9, мс | > 16,7 / > 33,3 мс на 10 000 | игровой / рендер / GPU p95, мс | "
          "пиков > 2× медианы в мин | причины пиков (число) |")
    print("|---|---|---|---|---|---|")
    for name, r, _ in runs:
        f = r["frame"]
        t = r["threads"]
        threads = " / ".join(fmt(t[k]["p95"]) if k in t else "—" for k in ("GameThreadTime", "RenderThreadTime", "GPUTime"))
        causes = ", ".join(f"{cause} {count}" for cause, (count, _) in list(r["hitch_causes"].items())[:4]) or "—"
        print(f"| {name} | {fmt(f['p50'])} / {fmt(f['p95'])} / {fmt(f['p99'])} / {fmt(f['p999'])} | "
              f"{fmt(r['over_16_7_per_10k'], 1)} / {fmt(r['over_33_3_per_10k'], 1)} | {threads} | "
              f"{fmt(r['hitches_per_minute'], 1)} | {causes} |")
    print()
    print("| прогон | draw calls всего p50 / p95 | " + " | ".join(f"{p} p95" for p in PASSES) + " | прочие проходы p95 |")
    print("|---|---|" + "---|" * (len(PASSES) + 1))
    for name, r, _ in runs:
        calls = r["draw_calls"]
        total = calls.get("RHI/DrawCalls")
        cells = [fmt(calls[f"DrawCall/{p}"]["p95"], 0) if f"DrawCall/{p}" in calls else "—" for p in PASSES]
        rest = sorted(((d["p95"], key.split("/")[-1]) for key, d in calls.items()
                       if key.startswith("DrawCall/") and key.split("/")[-1] not in PASSES and d["p95"] > 0), reverse=True)
        rest_text = ", ".join(f"{n} {fmt(v, 0)}" for v, n in rest[:4]) or "—"
        total_text = f"{fmt(total['p50'], 0)} / {fmt(total['p95'], 0)}" if total else "—"
        print(f"| {name} | {total_text} | " + " | ".join(cells) + f" | {rest_text} |")
    print()
    print("| прогон | появлений < 50 / < 100 м в с | смен LOD→HD без перехода < 100 / < 300 м / всего в с | "
          "HD→LOD без перехода < 100 / < 300 м / всего в с | с переходом в с | повторов за 1 с < 100 / < 300 м / всего в с | "
          "кадров со сменой, % | худший кадр | появились / исчезли сразу < 100 / < 300 м / всего в с | езда |")
    print("|---|---|---|---|---|---|---|---|---|---|")
    for name, r, text in runs:
        pop = POP.search(text)
        swaps = SWAPS.search(text)
        drive = DRIVE.search(text)
        pops = POPS.search(text)
        if pops:
            p = [float(x) for x in pops.groups()[:6]]
            pops_text = " / ".join(fmt(v) for v in p[0:3]) + "; " + " / ".join(fmt(v) for v in p[3:6])
        else:
            pops_text = "—"
        progress = DRIVE_PROGRESS.findall(text)
        pop_text = f"{fmt(float(pop[1]))} / {fmt(float(pop[2]))}" if pop else "—"
        if swaps:
            g = [float(x) for x in swaps.groups()[:12]]
            up = " / ".join(fmt(v) for v in g[0:3])
            down = " / ".join(fmt(v) for v in g[3:6])
            faded = fmt(g[6] + g[7])
            repeats = " / ".join(fmt(v) for v in g[8:11])
            frames = fmt(g[11], 1)
            worst = swaps[13]
        else:
            up = down = faded = repeats = frames = worst = "—"
        if drive:
            drive_text = f"{drive[1]} м за {fmt(float(drive[2]), 0)} с ({fmt(float(drive[3]), 1)} м/с), сбросов {drive[4]}"
        elif progress:
            last = progress[-1]
            drive_text = f"не доехала: {last[1]} из {last[2]} м за {fmt(float(last[0]), 0)} с, сбросов {last[3]}"
        else:
            drive_text = "—"
        print(f"| {name} | {pop_text} | {up} | {down} | {faded} | {repeats} | {frames} | {worst} | {pops_text} | {drive_text} |")
    return 0


if __name__ == "__main__":
    sys.exit(main())
