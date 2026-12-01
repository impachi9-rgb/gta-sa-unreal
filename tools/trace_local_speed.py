"""Ped speed in the ped's own axes for one or two step traces (docs/notes/trace-recorder.ru.md).

The heading of an aiming ped follows the mouse, so two runs whose mouse turns differ drift apart
in world position while the strafe itself (speed along the ped's forward and right axes) stays
comparable. Forward is (-sin h, cos h) and right is (cos h, sin h), h = ped_heading, as
CPlaceable's matrix of CPed::m_fCurrentRotation.

    python tools/trace_local_speed.py original.txt [port.txt] --steps 30442..30600 [--every 3]

Prints step, pad_lx/ly, and per trace the speed, forward and right components (per 1/50 s).
With two traces it ends with the largest difference of each component over the steps both have.
"""
import argparse
import math
import sys


def read(path):
    fields, rows = None, {}
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            if line.startswith("# fields"):
                fields = line.split()[2:]
                continue
            if line.startswith("#") or not line.strip() or fields is None:
                continue
            row = dict(zip(fields, line.split()))
            rows[int(row["step"])] = row
    if fields is None:
        sys.exit(f"{path}: no '# fields' line")
    return rows


def local(row):
    vx, vy, h = float(row["ped_vx"]), float(row["ped_vy"]), float(row["ped_heading"])
    return math.hypot(vx, vy), -math.sin(h) * vx + math.cos(h) * vy, math.cos(h) * vx + math.sin(h) * vy


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("traces", nargs="+")
    parser.add_argument("--steps", required=True, help="first..last")
    parser.add_argument("--every", type=int, default=1)
    args = parser.parse_args()
    first, last = (int(v) for v in args.steps.split(".."))
    traces = [read(p) for p in args.traces[:2]]
    worst = [0.0, 0.0, 0.0]
    for step in range(first, last + 1):
        rows = [t.get(step) for t in traces]
        if rows[0] is None:
            continue
        values = [local(r) if r else None for r in rows]
        if len(values) == 2 and values[1] is not None:
            for i in range(3):
                worst[i] = max(worst[i], abs(values[0][i] - values[1][i]))
        if (step - first) % args.every:
            continue
        text = f"{step} lx={rows[0]['pad_lx']:>4} ly={rows[0]['pad_ly']:>4}"
        for v in values:
            text += "  |  -" if v is None else "  |  v=%.4f fw=%+.4f rt=%+.4f" % v
        print(text)
    if len(traces) == 2:
        print("largest difference: speed %.5f forward %.5f right %.5f" % tuple(worst))


if __name__ == "__main__":
    main()
