"""Starts, stops and turns of the aiming strafe in a step trace (docs/notes/trace-recorder.ru.md),
measured and set against the two models of CTaskSimpleUseGun::ControlGunMove (0x61E0C0).

The strafe vector moves towards the stick by `timeStep * 0.07` per frame on each axis (stock
1.0 US) or by `0.07 * 50/30 = 0.1167` per frame (HighFpsFixes aimingRifleWalk, 0x61E0CA), and
SetMoveAnim (0x61E3F0) zeroes it while |x| + |y| < 0.1. The ped's speed is the clip's root
speed times |x|, so the measured right speed tracks x.

    python tools/trace_strafe_spans.py trace.txt [--steps A..B]

For every change of pad_lx while the camera is in the aim mode (53) and the ped is on foot it
prints the step, the stick before and after, the trace's time until the right speed settles
(90 % of its new value, or below 10 % of the old one for a stop) and the times both models give
on the same rows' time steps. A model time of "never" means the vector never leaves zero.
"""
import argparse
import sys
from trace_local_speed import read, local


def model(rows, steps, start, target, x0, per_frame):
    """Milliseconds until the model's x reaches 90 % of target (or 10 % of x0 for a stop)."""
    x = x0
    elapsed = 0.0
    for s in steps:
        if s < start:
            continue
        r = rows[s]
        ts = float(r["time_step"])
        rate = per_frame if per_frame else ts * 0.07
        if x < target:
            x = min(target, x + rate)
        elif x > target:
            x = max(target, x - rate)
        if abs(x) < 0.1:
            x = 0.0
        elapsed += float(r["step_ms"]) if "step_ms" in r else ts * 20
        if target != 0 and x * target > 0 and abs(x) >= 0.9 * abs(target):
            return elapsed
        if target == 0 and abs(x) <= 0.1 * abs(x0):
            return elapsed
        if elapsed > 3000:
            break
    return None


def main():
    p = argparse.ArgumentParser()
    p.add_argument("trace")
    p.add_argument("--steps")
    a = p.parse_args()
    rows = read(a.trace)
    steps = sorted(rows)
    if a.steps:
        lo, hi = (int(v) for v in a.steps.split(".."))
        steps = [s for s in steps if lo <= s <= hi]
    aim = lambda r: r["cam_mode"] == "53" and r["ped_in_vehicle"] == "0"
    stick = lambda r: max(-1.0, min(1.0, int(r["pad_lx"]) / 128))
    fmt = lambda v: "never" if v is None else "%5.0f" % v
    print("step    stick      trace ms  stock ms  plugin ms  steady right /50s")
    prev = None
    for i, s in enumerate(steps):
        r = rows[s]
        if not aim(r):
            prev = None
            continue
        x = stick(r)
        if prev is not None and x != prev and (x == 0 or abs(x) > 0.5):
            # Trace: right speed relative to the steady value after the change.
            # The span lasts while the stick stays; its steady value is the last fifth's.
            later = []
            for t in steps[i:]:
                if not aim(rows[t]) or stick(rows[t]) != x:
                    break
                later.append(rows[t])
            right = [local(t)[2] for t in later]
            elapsed, measured = 0.0, None
            before = local(rows[steps[i - 1]])[2]
            tail = right[len(right) * 4 // 5:] or [0.0]
            settle = sum(tail) / len(tail) if x else 0.0
            for t, v in zip(later, right):
                elapsed += float(t["step_ms"])
                if (x and v * settle > 0 and abs(v) >= 0.9 * abs(settle)) or (not x and abs(v) <= 0.1 * abs(before)):
                    measured = elapsed
                    break
            stock = model(rows, steps, s, x, prev, None)
            plugin = model(rows, steps, s, x, prev, 0.07 * 50 / 30)
            print("%-7d %+.2f->%+.2f  %8s  %8s  %9s  %.4f" % (s, prev, x, fmt(measured), fmt(stock), fmt(plugin), settle))
        prev = x
    return 0


if __name__ == "__main__":
    sys.exit(main())
