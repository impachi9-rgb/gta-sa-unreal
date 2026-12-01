"""Compare port step traces recorded at different step rates (docs/notes/sim-rate.ru.md).

Each file is a port trace (-SaTrace=, "# sa-trace" format) of the same replayed input, usually
-SaTraceInput with -SaTraceResample at -SaSimHz=30, 60 and 120. The first file is the
reference. Records are matched by game time (time_ms): the reference's records are compared with
the other trace linearly interpolated at the same time_ms. Prints, for the ped, the camera and
(when present) the vehicle, the largest and the RMS difference, the time of the largest one and
the difference at the end.

Usage: python tools/sim_rate_compare.py ref.txt other.txt [other2.txt ...]
       [--from-ms N] [--to-ms N] [--json out.json]
"""
import argparse
import bisect
import json
import math


def load(path):
    fields = None
    rows = []
    with open(path, encoding='utf-8') as f:
        for line in f:
            if line.startswith('#'):
                if line.startswith('# fields'):
                    fields = line.split()[2:]
                continue
            values = line.split()
            if not fields or len(values) != len(fields):
                continue
            row = {}
            for name, value in zip(fields, values):
                try:
                    row[name] = float(value)
                except ValueError:
                    row[name] = float('nan')
            rows.append(row)
    rows.sort(key=lambda r: r['time_ms'])
    # Several records of one time (paused steps) keep the last.
    unique = {}
    for r in rows:
        unique[r['time_ms']] = r
    return [unique[t] for t in sorted(unique)]


def angle(a, b):
    return (a - b + math.pi) % (2.0 * math.pi) - math.pi


class Interpolator:
    def __init__(self, rows):
        self.rows = rows
        self.times = [r['time_ms'] for r in rows]

    def at(self, t, name, wrap=False):
        i = bisect.bisect_left(self.times, t)
        if i <= 0:
            return self.rows[0][name]
        if i >= len(self.rows):
            return self.rows[-1][name]
        a, b = self.rows[i - 1], self.rows[i]
        ta, tb = self.times[i - 1], self.times[i]
        k = 0.0 if tb == ta else (t - ta) / (tb - ta)
        if wrap:
            return a[name] + angle(b[name], a[name]) * k
        return a[name] + (b[name] - a[name]) * k


GROUPS = {
    'ped position (m)': (('ped_x', 'ped_y', 'ped_z'), False),
    'ped heading (rad)': (('ped_heading',), True),
    'camera position (m)': (('cam_x', 'cam_y', 'cam_z'), False),
    'vehicle position (m)': (('veh_x', 'veh_y', 'veh_z'), False),
}


def compare(ref, other, start, end):
    interp = Interpolator(other)
    lo, hi = other[0]['time_ms'], other[-1]['time_ms']
    out = {}
    for label, (names, wrap) in GROUPS.items():
        if any(n not in ref[0] for n in names):
            continue
        if label.startswith('vehicle') and not any(r.get('veh_model', -1) >= 0 for r in ref):
            continue
        worst, worst_t, sum_sq, count, last = 0.0, 0.0, 0.0, 0, 0.0
        for r in ref:
            t = r['time_ms']
            if t < start or t > end or t < lo or t > hi:
                continue
            if wrap:
                d = abs(angle(r[names[0]], interp.at(t, names[0], True)))
            else:
                d = math.sqrt(sum((r[n] - interp.at(t, n)) ** 2 for n in names))
            if math.isnan(d):
                continue
            sum_sq += d * d
            count += 1
            last = d
            if d > worst:
                worst, worst_t = d, t
        if count:
            out[label] = {'max': worst, 'at_ms': worst_t, 'rms': math.sqrt(sum_sq / count), 'end': last,
                          'records': count}
    return out


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('reference')
    p.add_argument('others', nargs='+')
    p.add_argument('--from-ms', type=float, default=-1e18)
    p.add_argument('--to-ms', type=float, default=1e18)
    p.add_argument('--json')
    a = p.parse_args()
    ref = load(a.reference)
    if not ref:
        raise SystemExit(f'{a.reference}: no records')
    print(f'reference {a.reference}: {len(ref)} records, {ref[0]["time_ms"]:.0f}..{ref[-1]["time_ms"]:.0f} ms')
    result = {}
    for path in a.others:
        other = load(path)
        if not other:
            print(f'{path}: no records')
            continue
        r = compare(ref, other, a.from_ms, a.to_ms)
        result[path] = r
        print(f'{path}: {len(other)} records')
        for label, v in r.items():
            print(f'  {label:22} max {v["max"]:.4f} at {v["at_ms"]:.0f} ms, rms {v["rms"]:.4f}, end {v["end"]:.4f}'
                  f' ({v["records"]} records)')
    if a.json:
        with open(a.json, 'w', encoding='utf-8') as f:
            json.dump(result, f, indent=1)


if __name__ == '__main__':
    main()
