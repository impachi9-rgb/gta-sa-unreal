"""Summarise the `Ram frame:` lines of -SaRamFrameLog (bug 78) frame by frame.

Usage: python tools/ram_frames.py <log> [--from T] [--to T] [--rows]

For each drawn frame: how far the drawn player car, the drawn camera and the drawn other car moved
since the last frame, as a speed per second of sim time ((step + alpha) / SimHz), so an uneven
frame rate does not show as a jerk. A smooth ram has these speeds change gradually;
a jerk shows as a frame whose speed differs from both neighbours (a spike or a stall), or as a
camera whose distance to the drawn car changes by itself. The summary counts such frames for each
of the three and lists the worst; --rows prints every frame.
"""
import argparse
import math
import re

LINE = re.compile(
    r'Ram frame: step (\d+) alpha ([-\d.]+) t ([-\d.]+) car drawn ([-\d.]+) ([-\d.]+) ([-\d.]+) fwd ([-\d.]+) ([-\d.]+) '
    r'phys ([-\d.]+) ([-\d.]+) ([-\d.]+) speed ([-\d.]+) ([-\d.]+) camera ([-\d.]+) ([-\d.]+) ([-\d.]+) '
    r'fwd ([-\d.]+) ([-\d.]+) ([-\d.]+) other (.*)$')
OTHER = re.compile(r'drawn ([-\d.]+) ([-\d.]+) ([-\d.]+) fwd ([-\d.]+) ([-\d.]+) phys ([-\d.]+) ([-\d.]+) ([-\d.]+) status (\d+)')


def read(path):
    rows = []
    for line in open(path, encoding='utf-8', errors='replace'):
        m = LINE.search(line)
        if not m:
            continue
        v = [float(x) for x in m.groups()[:19]]
        o = OTHER.search(m.group(20))
        rows.append({
            'step': int(v[0]), 'alpha': v[1], 't': v[2], 'car': v[3:6], 'fwd': v[6:8], 'phys': v[8:11],
            'cam': v[13:16], 'other': [float(x) for x in o.groups()[:3]] if o else None,
            'other_status': int(o.group(9)) if o else None,
        })
    return rows


def dist(a, b):
    return math.sqrt(sum((x - y) ** 2 for x, y in zip(a, b)))


def jerks(speeds, rel=0.35, floor=0.5):
    """Frames whose speed differs from both neighbours by more than rel of their mean (and floor m/s)."""
    out = []
    for i in range(1, len(speeds) - 1):
        a, b, c = speeds[i - 1], speeds[i], speeds[i + 1]
        if a is None or b is None or c is None:
            continue
        mean = (a + c) / 2
        if abs(b - mean) > max(floor, rel * mean) and (b - a) * (b - c) > 0:
            out.append((i, b, mean))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('log')
    ap.add_argument('--from', dest='start', type=float, default=-1e9)
    ap.add_argument('--to', type=float, default=1e9)
    ap.add_argument('--rows', action='store_true')
    ap.add_argument('--hz', type=float, default=60.0, help='the sim step rate (speeds are per sim second)')
    args = ap.parse_args()
    rows = [r for r in read(args.log) if args.start <= r['t'] <= args.to]
    if len(rows) < 3:
        print(f'{len(rows)} frames: nothing to report')
        return
    car, cam, oth, gap, heading = [None], [None], [None], [], [None]
    for p, r in zip(rows, rows[1:]):
        # Sim time of the drawn pose: alpha of the way from step-1 to step. Host time is uneven off
        # screen; the drawn pose should follow the sim time smoothly whatever the frame rate.
        dt = (r['step'] + r['alpha'] - p['step'] - p['alpha']) / args.hz
        if dt <= 0:
            car.append(None); cam.append(None); oth.append(None); heading.append(None)
            continue
        car.append(dist(r['car'], p['car']) / dt)
        cam.append(dist(r['cam'], p['cam']) / dt)
        oth.append(dist(r['other'], p['other']) / dt if r['other'] and p['other'] else None)
        heading.append(math.degrees(math.atan2(r['fwd'][1], r['fwd'][0]) - math.atan2(p['fwd'][1], p['fwd'][0])) / dt)
    for r in rows:
        gap.append(dist(r['cam'], r['car']))
    print(f'{len(rows)} frames, t {rows[0]["t"]:.3f}..{rows[-1]["t"]:.3f} s, steps {rows[0]["step"]}..{rows[-1]["step"]}')
    for name, series in (('car', car), ('camera', cam), ('other car', oth)):
        j = jerks(series)
        print(f'{name}: {len(j)} jerk frames')
        for i, b, mean in sorted(j, key=lambda x: -abs(x[1] - x[2]))[:8]:
            r = rows[i]
            print(f'  t {r["t"]:.4f} step {r["step"]} alpha {r["alpha"]:.3f}: {b:.2f} m/s, neighbours {mean:.2f}')
    jumps = [(i, gap[i] - gap[i - 1]) for i in range(1, len(gap)) if abs(gap[i] - gap[i - 1]) > 0.05]
    print(f'camera-to-car distance {min(gap):.3f}..{max(gap):.3f} m, {len(jumps)} frames changing it by > 5 cm')
    steps = {}
    for r in rows:
        steps[r['step']] = steps.get(r['step'], 0) + 1
    gaps = [s for s in range(rows[0]['step'], rows[-1]['step']) if s not in steps]
    if gaps:
        print(f'steps without a drawn frame: {len(gaps)} (first {gaps[:6]})')
    if args.rows:
        for i, r in enumerate(rows):
            def f(x):
                return '-' if x is None else f'{x:6.2f}'
            print(f'{r["t"]:.4f} sim {(r["step"] + r["alpha"]) / args.hz:.4f} step {r["step"]} a {r["alpha"]:.3f} car {f(car[i])} cam {f(cam[i])} other {f(oth[i])} '
                  f'turn {f(heading[i])} gap {gap[i]:.3f} status {r["other_status"]}')


if __name__ == '__main__':
    main()
