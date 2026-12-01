"""Write a synthetic step trace for comparing step rates (docs/notes/sim-rate.ru.md).

The original's traces have the player reversing the stick within a few frames, where a replay
turns through +pi at one step rate and through -pi at another and the paths part for good. This
trace drives CJ with clean, scripted input instead: standing, walking, sprinting with the button
held and tapped, turning with the stick and the mouse, jumping. Its first record is the start
state (copied from a record of an original trace, so CJ starts where the original stood); the
records after it hold the pad and mouse in rows of --row-ms milliseconds.

Replay it with -SaTraceInput=<out> -SaTraceResample -SaTraceFrom=0 at each -SaSimHz
(tools/run_sim_rate_check.ps1 -Trace <out>).

Usage: python tools/make_sim_rate_trace.py <original trace> <start step> <out> [--row-ms 10]
"""
import argparse

# (from ms, to ms, fields): the pad state of the rows in [from, to). pad_ly -128 is forward,
# pad_lx 128 is right, pad_cross is sprint, pad_square jump; mouse_x counts a row.
SCRIPT = [
    (0, 1000, {}),
    (1000, 6000, {'pad_ly': -128}),
    (6000, 11000, {'pad_ly': -128, 'pad_cross': 255}),
    (11000, 16000, {'pad_ly': -128, 'pad_cross': ('tap', 120)}),
    (16000, 18000, {'pad_ly': -128, 'pad_lx': 128}),
    (18000, 20000, {}),
    (20000, 20150, {'pad_ly': -128, 'pad_square': 255}),
    (20150, 23000, {'pad_ly': -128}),
    (23000, 26000, {'pad_ly': -128, 'mouse_x': 3.0}),
    (26000, 28000, {}),
]


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('original')
    p.add_argument('start', type=int)
    p.add_argument('out')
    p.add_argument('--row-ms', type=int, default=10)
    a = p.parse_args()
    header, fields, start = [], None, None
    with open(a.original, encoding='utf-8') as f:
        for line in f:
            if line.startswith('#'):
                header.append(line)
                if line.startswith('# fields'):
                    fields = line.split()[2:]
                continue
            values = line.split()
            if fields and len(values) == len(fields) and int(values[0]) == a.start:
                start = values
                break
    if start is None:
        raise SystemExit(f'no record {a.start} in {a.original}')
    index = {name: i for i, name in enumerate(fields)}
    pad = [n for n in fields if n.startswith('pad_')] + ['mouse_x', 'mouse_y']
    rows = []
    first = list(start)
    first[index['step']] = '0'
    rows.append(first)
    step_ms = a.row_ms
    time_step = step_ms * 0.05
    t = 0
    step = 1
    while t < SCRIPT[-1][1]:
        state = next(s for s in SCRIPT if s[0] <= t < s[1])[2]
        row = list(start)
        for name in pad:
            row[index[name]] = '0'
        for name, value in state.items():
            if isinstance(value, tuple):
                period = value[1]
                value = 255 if ((t - state_start(t)) // period) % 2 == 0 else 0
            row[index[name]] = f'{value:.9g}' if isinstance(value, float) else str(value)
        row[index['step']] = str(step)
        row[index['step_ms']] = str(step_ms)
        row[index['time_step']] = f'{time_step:.9g}'
        rows.append(row)
        t += step_ms
        step += 1
    with open(a.out, 'w', encoding='utf-8', newline='\n') as f:
        for line in header:
            f.write(line if not line.startswith('# source') else '# source synthetic (tools/make_sim_rate_trace.py)\n')
        for row in rows:
            f.write(' '.join(row) + '\n')
    print(f'{a.out}: start from record {a.start}, {len(rows) - 1} rows of {step_ms} ms')


def state_start(t):
    return next(s for s in SCRIPT if s[0] <= t < s[1])[0]


if __name__ == '__main__':
    main()
