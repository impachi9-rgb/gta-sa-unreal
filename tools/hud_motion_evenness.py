#!/usr/bin/env python3
"""How evenly a blip cone or a radar blip moves over the drawn frames (bugs 307, 308).

    python tools/hud_motion_evenness.py markers <SaUnreal.log> [--frames 60] [--skip N]
    python tools/hud_motion_evenness.py radar <SaUnreal.log> [--frames 60] [--skip N] [--sprite S]

markers reads the -SaMarkerLog lines ("Markers: frame F time T alpha A ... entity x y z ... cone x y z
screen cone sx sy entity ex ey") and measures the cone against its entity: its height above the
entity (world, metres) and, when the log has screen positions, its pixels minus the entity's.
radar reads the -SaRadarLog lines ("Radar frame F time T player ... blips S@x,y ...") and measures
one blip sprite's screen centre (the first one listed, or --sprite).

Each series is taken over --frames consecutive drawn frames after --skip and compared with a
smooth curve through it (a quadratic fitted to a sliding window of 9 frames, in real time): the
residual is what the eye sees as jitter, while the curve is the real motion. Printed: the RMS
and largest residual, how many frames repeat the value of the one before while the series moves ("held": a value
updated per 30 Hz step, not per drawn frame), and one line per frame with --print.
"""
from __future__ import annotations

import argparse
import math
import re
import sys

N = r"(-?[0-9]+\.[0-9]+)"
MARKER = re.compile(r"Markers: frame (\d+)(?: time ([0-9.]+))? alpha ([0-9.]+)(?: steps \d+)? blip \d+/-?\d+ entity " + " ".join([N] * 3) +
                    r" placed \S+ \S+ \S+ cone " + " ".join([N] * 3) + r"(?: screen cone " + " ".join([N] * 2) +
                    r" entity " + " ".join([N] * 2) + r")?")
RADAR = re.compile(r"Radar frame (\d+) time ([0-9.]+) player (\S+) (\S+) (\S+) heading (\S+) camera (\S+) blips(.*)\.$")


def fit_residuals(times, values, half=4):
    out = []
    n = len(values)
    for i in range(n):
        lo, hi = max(0, i - half), min(n, i + half + 1)
        ts = [times[j] - times[i] for j in range(lo, hi)]
        vs = values[lo:hi]
        # Least squares a + b t + c t^2, solved by the normal equations.
        s = [sum(t ** k for t in ts) for k in range(5)]
        r = [sum(v * t ** k for t, v in zip(ts, vs)) for k in range(3)]
        m = [[s[0], s[1], s[2]], [s[1], s[2], s[3]], [s[2], s[3], s[4]]]
        a = solve(m, r)
        out.append(values[i] - (a[0] if a else sum(vs) / len(vs)))
    return out


def solve(m, r):
    m = [row[:] + [v] for row, v in zip(m, r)]
    for c in range(3):
        p = max(range(c, 3), key=lambda k: abs(m[k][c]))
        if abs(m[p][c]) < 1e-15:
            return None
        m[c], m[p] = m[p], m[c]
        for k in range(3):
            if k != c:
                f = m[k][c] / m[c][c]
                m[k] = [x - f * y for x, y in zip(m[k], m[c])]
    return [m[c][3] / m[c][c] for c in range(3)]


def report(name, times, values, show):
    res = fit_residuals(times, values)
    rms = math.sqrt(sum(x * x for x in res) / len(res))
    # A frame that repeats the one before while the series moves (a value of the step, not the frame).
    held = sum(1 for i in range(1, len(values)) if values[i] == values[i - 1]) if max(values) != min(values) else 0
    span = max(values) - min(values)
    print(f"{name}: {len(values)} frames, range {span:.4f}, jitter rms {rms:.4f} max {max(abs(x) for x in res):.4f}, held {held}")
    if show:
        for t, v, e in zip(times, values, res):
            print(f"  {t:10.4f} {v:12.4f} {e:+.4f}")
    return rms


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("kind", choices=["markers", "radar"])
    ap.add_argument("log")
    ap.add_argument("--frames", type=int, default=60)
    ap.add_argument("--skip", type=int, default=0)
    ap.add_argument("--sprite", type=int)
    ap.add_argument("--print", action="store_true")
    args = ap.parse_args()
    rows = []
    with open(args.log, encoding="utf-8", errors="replace") as f:
        for line in f:
            m = (MARKER if args.kind == "markers" else RADAR).search(line)
            if m:
                rows.append(m)
    seen = set()
    unique = []
    for m in rows:
        if m.group(1) not in seen:
            seen.add(m.group(1))
            unique.append(m)
    rows = unique[args.skip:args.skip + args.frames]
    if len(rows) < 12:
        print(f"only {len(rows)} frames in the log", file=sys.stderr)
        return 1
    frame0 = int(rows[0].group(1))
    if args.kind == "markers":
        times = [float(m.group(2)) if m.group(2) else int(m.group(1)) / 60.0 for m in rows]
        print(f"frames {frame0}..{rows[-1].group(1)}, {len(rows) / max(times[-1] - times[0], 1e-9):.1f} per second")
        report("cone height above entity (m)", times, [float(m.group(9)) - float(m.group(6)) for m in rows], args.print)
        if rows[0].group(10):
            report("screen dx cone-entity (px)", times, [float(m.group(10)) - float(m.group(12)) for m in rows], args.print)
            report("screen dy cone-entity (px)", times, [float(m.group(11)) - float(m.group(13)) for m in rows], args.print)
            report("screen y cone (px)", times, [float(m.group(11)) for m in rows], args.print)
    else:
        times = [float(m.group(2)) for m in rows]
        print(f"frames {frame0}..{rows[-1].group(1)}, {len(rows) / max(times[-1] - times[0], 1e-9):.1f} per second")
        xs, ys = [], []
        for m in rows:
            blips = re.findall(r"(\d+)@([-0-9.]+),([-0-9.]+)", m.group(8))
            pick = [b for b in blips if args.sprite is None or int(b[0]) == args.sprite]
            if not pick:
                print(f"frame {m.group(1)} has no blip sprite {args.sprite}", file=sys.stderr)
                return 1
            xs.append(float(pick[0][1]))
            ys.append(float(pick[0][2]))
        report("player x (m)", times, [float(m.group(3)) for m in rows], False)
        report("player y (m)", times, [float(m.group(4)) for m in rows], False)
        report("camera heading (rad)", times, [float(m.group(7)) for m in rows], False)
        report("blip x (px)", times, xs, args.print)
        report("blip y (px)", times, ys, args.print)
    return 0


if __name__ == "__main__":
    sys.exit(main())
