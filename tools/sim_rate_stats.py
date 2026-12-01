"""Rate-independent statistics of port step traces (docs/notes/sim-rate.ru.md).

A replayed walk diverges chaotically between step rates where the input reverses the stick
(the heading turns through +pi in one run and through -pi in the other), so the trajectories
are compared by what should not depend on the step rate: the path length, the time spent in each
move state, the mean horizontal speed in each, the jumps and the camera's turning. Each trace's
records are weighted by the game time they cover (step_ms).

Usage: python tools/sim_rate_stats.py trace-30.txt trace-60.txt [trace-120.txt ...]
"""
import math
import sys

sys.path.insert(0, __file__.rsplit('\\', 1)[0].rsplit('/', 1)[0])
from sim_rate_compare import load  # noqa: E402

STATES = {1: 'still', 4: 'walk', 6: 'run', 7: 'sprint'}
JUMP_ANIMS = {116, 117, 118}  # jump launch, glide and the in-air clip of the player's group


def stats(rows):
    path = 0.0
    time = {}
    dist = {}
    jumps = 0
    turn = 0.0
    previous = None
    for r in rows:
        if previous is not None:
            dt = r['time_ms'] - previous['time_ms']
            step = math.hypot(r['ped_x'] - previous['ped_x'], r['ped_y'] - previous['ped_y'])
            if step < 5.0:  # a placement, not a move
                path += step
                state = int(r['ped_move_state'])
                time[state] = time.get(state, 0.0) + dt
                dist[state] = dist.get(state, 0.0) + step
            if int(r.get('ped_anim', -1)) in JUMP_ANIMS and int(previous.get('ped_anim', -1)) not in JUMP_ANIMS:
                jumps += 1
            a = math.atan2(r['cam_fy'], r['cam_fx'])
            b = math.atan2(previous['cam_fy'], previous['cam_fx'])
            turn += abs((a - b + math.pi) % (2 * math.pi) - math.pi)
        previous = r
    return path, time, dist, jumps, turn


def main():
    rows = [(path, load(path)) for path in sys.argv[1:]]
    print(f'{"trace":40} {"path m":>8} {"jumps":>5} {"cam turn rad":>12}  ' +
          '  '.join(f'{name:>17}' for name in STATES.values()))
    for path, r in rows:
        total, time, dist, jumps, turn = stats(r)
        cells = []
        for state in STATES:
            t = time.get(state, 0.0)
            v = dist.get(state, 0.0) / (t / 1000.0) if t > 0 else 0.0
            cells.append(f'{t / 1000:6.1f} s {v:5.2f} m/s')
        print(f'{path[-40:]:40} {total:8.1f} {jumps:5d} {turn:12.2f}  ' + '  '.join(cells))


if __name__ == '__main__':
    main()
