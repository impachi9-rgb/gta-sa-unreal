"""Summarises a step trace (docs/notes/trace-recorder.ru.md): length, step times, what was done.

Usage: python tools/trace_summary.py <trace>
Prints the spans of each camera mode, of movement and of each held pad button, so that a part
of a long recording can be picked for a comparison; with a version 2 trace also the weapon
spans. Then the mouse factor the follow camera (mode 4) shows: in Process_FollowPed_SA one
count turns beta by -2.5 * FOV/80 * m_fMouseAccelHorzntl and alpha by the same with +, so the
turn of the recorded front per count over 2.5 * FOV/80 is the m_fMouseAccelHorzntl the game
used. A version 1 trace does not record the value; a change inside a trace means something
besides the menu changes the sensitivity.
"""
import math
import sys


def read(path):
    fields, rows = [], []
    with open(path, encoding="utf-8", errors="replace") as file:
        for line in file:
            if line.startswith("# fields"):
                fields = line.split()[2:]
            elif line and not line.startswith("#"):
                rows.append(line.split())
    return fields, rows


def spans(values):
    """Runs of equal values as (first step, last step, value)."""
    out, start = [], 0
    for index in range(1, len(values) + 1):
        if index == len(values) or values[index] != values[start]:
            out.append((start, index - 1, values[start]))
            start = index
    return out


def main() -> int:
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    fields, rows = read(sys.argv[1])
    column = {name: index for index, name in enumerate(fields)}
    times = [int(row[column["time_ms"]]) for row in rows]
    steps = [int(row[column["step_ms"]]) for row in rows]
    print(f"{len(rows)} steps, {(times[-1] - times[0]) / 1000:.1f} s, "
          f"step {min(steps)}..{max(steps)} ms, mean {sum(steps) / len(steps):.2f} ms")
    print("camera modes:")
    for first, last, mode in spans([row[column["cam_mode"]] for row in rows]):
        print(f"  steps {first:6d}..{last:6d}  {(times[last] - times[first]) / 1000:6.2f} s  mode {mode}")
    for name in fields:
        if not name.startswith("pad_"):
            continue
        held = [(first, last) for first, last, value in spans([row[column[name]] != "0" for row in rows]) if value]
        if held:
            total = sum(times[last] - times[first] for first, last in held) / 1000
            print(f"{name}: {len(held)} spans, {total:.1f} s; first at step {held[0][0]}")
    for name in ("mouse_x", "mouse_y"):
        moved = sum(1 for row in rows if float(row[column[name]]) != 0.0)
        print(f"{name}: non-zero in {moved} steps")
    if "weapon_type" in column:
        print("weapons:")
        for first, last, weapon in spans([row[column["weapon_type"]] for row in rows]):
            print(f"  steps {first:6d}..{last:6d}  {(times[last] - times[first]) / 1000:6.2f} s  type {weapon}")
    mouse_factor(column, rows)
    return 0


def mouse_factor(column, rows):
    """Spans of the same measured mouse factor in the follow camera."""
    value = lambda row, name: float(row[column[name]])
    segments = []
    for previous, row in zip(rows, rows[1:]):
        if previous[column["cam_mode"]] != "4" or row[column["cam_mode"]] != "4":
            continue
        mouse_x, mouse_y, fov = value(row, "mouse_x"), value(row, "mouse_y"), value(row, "cam_fov")
        factor = None
        if mouse_x != 0 and mouse_y == 0:
            before = math.atan2(-value(previous, "cam_fy"), -value(previous, "cam_fx"))
            after = math.atan2(-value(row, "cam_fy"), -value(row, "cam_fx"))
            turn = (after - before + math.pi) % (2 * math.pi) - math.pi
            factor = turn / (mouse_x * -2.5 * fov / 80)
        elif mouse_y != 0 and mouse_x == 0:
            before, after = math.asin(value(previous, "cam_fz")), math.asin(value(row, "cam_fz"))
            if abs(before) < 1.4 and abs(after) < 1.4:
                factor = (after - before) / (mouse_y * 2.5 * fov / 80)
        if factor is None or abs(factor) < 1e-6:
            continue
        step = int(row[column["step"]])
        if segments and abs(factor - segments[-1][2]) < 3e-6:
            segments[-1][1] = step
            segments[-1][3] += 1
        else:
            segments.append([step, step, factor, 1])
    segments = [segment for segment in segments if segment[3] > 1]
    if segments:
        print("mouse factor in the follow camera (m_fMouseAccelHorzntl as used):")
        for first, last, factor, count in segments:
            print(f"  steps {first:6d}..{last:6d}  {factor:.7f}  ({count} steps)")


if __name__ == "__main__":
    sys.exit(main())
