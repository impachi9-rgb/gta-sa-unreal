"""Compare a port run of a route with the original game's recording.

Both CSVs come from tools/vehicle_route.py (original) and -SaVehicleLog (port). Rows are
matched by recorded frame number when the port replayed the recording (-SaVehicleReplay),
otherwise by route time (linear interpolation of the original at the port's route_ms).
Reports position and heading errors over time and checks them against tolerances.

Usage: python tools/compare_vehicle_route.py <original.csv> <port.csv> [--by time|frame]
       [--position-tolerance m] [--heading-tolerance deg] [--plot out.png]
"""
import argparse
import csv
import math


def load(path):
    with open(path, encoding='utf-8') as f:
        return [{k: float(v) for k, v in row.items() if v not in ('', None)} for row in csv.DictReader(f)]


def heading(row):
    return math.degrees(math.atan2(-row['fx'], row['fy']))


def angle_difference(a, b):
    return (a - b + 180.0) % 360.0 - 180.0


def interpolate(rows, t):
    if t <= rows[0]['route_ms']:
        return rows[0]
    for a, b in zip(rows, rows[1:]):
        if a['route_ms'] <= t <= b['route_ms']:
            span = b['route_ms'] - a['route_ms']
            w = 0.0 if span == 0 else (t - a['route_ms']) / span
            return {k: a[k] + (b[k] - a[k]) * w for k in ('x', 'y', 'z', 'fx', 'fy', 'vx', 'vy')}
    return rows[-1]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('original')
    parser.add_argument('port')
    parser.add_argument('--by', choices=('time', 'frame'), default='frame')
    parser.add_argument('--position-tolerance', type=float, default=0.5)
    parser.add_argument('--heading-tolerance', type=float, default=2.0,
                        help='heading tolerance until the original first brakes')
    parser.add_argument('--stop-heading-tolerance', type=float, default=None,
                        help='heading tolerance from the first brake on (default: --heading-tolerance)')
    parser.add_argument('--plot')
    args = parser.parse_args()
    original, port = load(args.original), load(args.port)
    pairs = []
    if args.by == 'frame':
        by_frame = {int(r['frame']): r for r in original}
        for p in port:
            o = by_frame.get(int(p['frame']))
            if o:
                pairs.append((p['route_ms'], o, p))
    else:
        for p in port:
            if p['route_ms'] <= original[-1]['route_ms']:
                pairs.append((p['route_ms'], interpolate(original, p['route_ms']), p))
    if not pairs:
        raise SystemExit('no matching rows')
    first_brake = next((r['route_ms'] for r in original if r['brake'] > 0), float('inf'))
    worst_position = worst_heading = worst_stop_heading = 0.0
    rows = []
    for t, o, p in pairs:
        d = math.dist((o['x'], o['y'], o['z']), (p['x'], p['y'], p['z']))
        h = abs(angle_difference(heading(o), heading(p)))
        worst_position = max(worst_position, d)
        if t < first_brake:
            worst_heading = max(worst_heading, h)
        else:
            worst_stop_heading = max(worst_stop_heading, h)
        rows.append((t, d, h, o, p))
    stop_tolerance = args.stop_heading_tolerance if args.stop_heading_tolerance is not None else args.heading_tolerance
    step = max(1, len(rows) // 15)
    print(f'{len(rows)} matched rows ({args.by})')
    print('  route_ms  pos_err_m  head_err_deg   original x,y        port x,y')
    for t, d, h, o, p in rows[::step] + [rows[-1]]:
        print(f'{t:10.0f} {d:10.3f} {h:12.3f}   {o["x"]:.2f},{o["y"]:.2f}   {p["x"]:.2f},{p["y"]:.2f}')
    o_path = sum(math.dist((a['x'], a['y']), (b['x'], b['y'])) for a, b in zip(original, original[1:]))
    print(f'original path length {o_path:.1f} m; worst position error {worst_position:.3f} m; '
          f'worst heading error {worst_heading:.3f} deg before the first brake at {first_brake:.0f} ms, '
          f'{worst_stop_heading:.3f} deg after it')
    ok = (worst_position <= args.position_tolerance and worst_heading <= args.heading_tolerance
          and worst_stop_heading <= stop_tolerance)
    print('PASS' if ok else 'FAIL', f'(tolerances {args.position_tolerance} m, {args.heading_tolerance} deg, '
          f'{stop_tolerance} deg from the brake on)')
    if args.plot:
        import matplotlib
        matplotlib.use('Agg')
        import matplotlib.pyplot as plt
        fig, ax = plt.subplots(2, 1, figsize=(9, 8))
        ax[0].plot([r['x'] for r in original], [r['y'] for r in original], label='original')
        ax[0].plot([r['x'] for r in port], [r['y'] for r in port], '--', label='port')
        ax[0].set_aspect('equal', adjustable='datalim')
        ax[0].legend()
        ax[0].set_title('trajectory (GTA x, y, m)')
        ax[1].plot([r[0] for r in rows], [r[1] for r in rows], label='position error, m')
        ax[1].plot([r[0] for r in rows], [r[2] for r in rows], label='heading error, deg')
        ax[1].set_xlabel('route ms')
        ax[1].legend()
        fig.tight_layout()
        fig.savefig(args.plot, dpi=100)
    raise SystemExit(0 if ok else 1)


if __name__ == '__main__':
    main()
