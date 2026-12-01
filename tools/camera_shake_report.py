"""Summarise how much the drawn camera shakes, from a -SaTraceFrames record.

For every 30 Hz step it reports, over the drawn frames of that step: the largest turn of the
view per real second, how often that turn reverses direction (a shake turns back and forth;
a swing does not), the largest change of the view's position per real second relative to the
target's (the camera moving on its own, not with the car), and the camera distance. Steps whose
turn rate or relative speed is above the given limits are marked.

Usage: python tools/camera_shake_report.py <frames.txt> [--from STEP] [--to STEP]
           [--turn-limit RAD_PER_S] [--move-limit M_PER_S]
"""
import argparse
import collections
import math


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('frames')
    parser.add_argument('--from', dest='first', type=int, default=0)
    parser.add_argument('--to', dest='last', type=int, default=1 << 30)
    parser.add_argument('--turn-limit', type=float, default=1.0)
    parser.add_argument('--move-limit', type=float, default=2.0)
    args = parser.parse_args()
    fields = None
    rows = []
    with open(args.frames) as text:
        for line in text:
            if line.startswith('# fields'):
                fields = line.split()[2:]
                continue
            if line.startswith('#') or not line.strip():
                continue
            rows.append(dict(zip(fields, line.split())))
    steps = collections.OrderedDict()
    previous = None
    previous_turn = None
    for row in rows:
        step = int(row['step'])
        real = float(row['real_ms'])
        front = [float(row[k]) for k in ('view_fx', 'view_fy', 'view_fz')]
        view = [float(row[k]) for k in ('view_x', 'view_y', 'view_z')]
        target = [float(row[k]) for k in ('target_x', 'target_y', 'target_z')]
        entry = steps.setdefault(step, {'turn': 0.0, 'reversals': 0, 'move': 0.0, 'distance': 0.0, 'frames': 0})
        entry['frames'] += 1
        entry['distance'] = math.dist(view, target)
        if previous and real > previous['real']:
            dt = (real - previous['real']) / 1000.0
            dot = max(-1.0, min(1.0, sum(a * b for a, b in zip(front, previous['front']))))
            angle = math.acos(dot)
            entry['turn'] = max(entry['turn'], angle / dt)
            # The turn's direction about the vertical: the sign of the cross product's z.
            cross_z = previous['front'][0] * front[1] - previous['front'][1] * front[0]
            turn = 0 if abs(cross_z) < 1e-6 else (1 if cross_z > 0 else -1)
            if turn and previous_turn and turn != previous_turn:
                entry['reversals'] += 1
            if turn:
                previous_turn = turn
            relative = [(v - t) - (pv - pt) for v, t, pv, pt in zip(view, target, previous['view'], previous['target'])]
            entry['move'] = max(entry['move'], math.sqrt(sum(c * c for c in relative)) / dt)
        previous = {'real': real, 'front': front, 'view': view, 'target': target}
    marked = 0
    for step, entry in steps.items():
        if not args.first <= step <= args.last:
            continue
        flag = entry['turn'] > args.turn_limit or entry['move'] > args.move_limit
        marked += flag
        print(f"{step:6d} frames {entry['frames']:3d} turn {entry['turn']:7.3f} rad/s reversals {entry['reversals']:2d} "
              f"relative move {entry['move']:7.3f} m/s distance {entry['distance']:6.3f}{'  <<' if flag else ''}")
    print(f'{marked} steps over the limits')


if __name__ == '__main__':
    main()
