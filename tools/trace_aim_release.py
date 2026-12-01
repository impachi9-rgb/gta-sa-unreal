"""Camera heading around each release of the aim camera (mode 53 -> 4) in a step trace.

Usage: python tools/trace_aim_release.py <trace> [--before MS] [--after MS] [--steps]

For every step where cam_mode changes from 53 (AIMWEAPON) to 4 (FOLLOWPED) it prints, in the
ped heading convention (heading h faces (-sin h, cos h)), the heading of the camera's own front
(cam_f*) and of the shown view (view_f*) together with the ped heading:
the last aim step, the first follow step, the end of the 350 ms flight and the step `--after`
ms later. The question it answers: does the follow camera after aiming keep the direction the
aim camera looked in, or swing behind the ped (towards the ped heading)?
With --steps it prints every step of the window. Works on port traces as well (same fields).
"""
import argparse
import math


def read(path):
    fields, rows = [], []
    with open(path, encoding="utf-8", errors="replace") as file:
        for line in file:
            if line.startswith("# fields"):
                fields = line.split()[2:]
            elif line.strip() and not line.startswith("#"):
                rows.append(line.split())
    return {name: index for index, name in enumerate(fields)}, rows


def heading(fx, fy):
    return math.atan2(-fx, fy)


def wrap(angle):
    return (angle + math.pi) % (2 * math.pi) - math.pi


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("trace")
    parser.add_argument("--before", type=int, default=200)
    parser.add_argument("--after", type=int, default=1500)
    parser.add_argument("--steps", action="store_true")
    args = parser.parse_args()
    column, rows = read(args.trace)
    get = lambda row, name: float(row[column[name]])
    mode = [row[column["cam_mode"]] for row in rows]
    time = [int(row[column["time_ms"]]) for row in rows]

    def describe(row):
        ped = get(row, "ped_heading")
        cam = heading(get(row, "cam_fx"), get(row, "cam_fy"))
        view = heading(get(row, "view_fx"), get(row, "view_fy"))
        return ped, cam, view

    print("step(release)  t_ms   aim: ped  cam  | first follow: cam view | +350: cam view | +after: cam view"
          "   (degrees; cam/view relative to the ped heading at that step in [])")
    summary = []
    for index in range(1, len(rows)):
        if not (mode[index - 1] == "53" and mode[index] == "4"):
            continue
        last_aim = rows[index - 1]
        ped_aim, cam_aim, view_aim = describe(last_aim)
        found = {}
        for later in range(index, len(rows)):
            dt = time[later] - time[index]
            if mode[later] != "4":
                break
            if "f350" not in found and dt >= 350:
                found["f350"] = later
            if dt >= args.after:
                found["after"] = later
                break
        def cell(at):
            if at is None:
                return "      -       "
            ped, cam, view = describe(rows[at])
            return (f"{math.degrees(cam):7.1f}[{math.degrees(wrap(cam - ped)):6.1f}] "
                    f"{math.degrees(view):7.1f}[{math.degrees(wrap(view - ped)):6.1f}]")
        print(f"{index:6d} {time[index]:8d}  {math.degrees(ped_aim):7.1f} {math.degrees(cam_aim):7.1f}"
              f"[{math.degrees(wrap(cam_aim - ped_aim)):6.1f}] | {cell(index)} | {cell(found.get('f350'))}"
              f" | {cell(found.get('after'))}")
        first_cam = describe(rows[index])[1]
        summary.append((math.degrees(wrap(first_cam - cam_aim)), math.degrees(wrap(cam_aim - ped_aim))))
        if args.steps:
            start = index - 1
            while start > 0 and time[index] - time[start] < args.before:
                start -= 1
            end = found.get("after", index)
            for at in range(start, end + 1):
                ped, cam, view = describe(rows[at])
                print(f"    {at:6d} {time[at] - time[index]:6d} ms mode {mode[at]:>2} ped {math.degrees(ped):7.1f}"
                      f" cam {math.degrees(cam):7.1f} view {math.degrees(view):7.1f}"
                      f" mouse {get(rows[at], 'mouse_x'):6.1f} lx {rows[at][column['pad_lx']]:>5}"
                      f" ly {rows[at][column['pad_ly']]:>5}")
    if summary:
        jumps = [abs(jump) for jump, _ in summary]
        offsets = [abs(offset) for _, offset in summary]
        print(f"{len(summary)} releases; |first follow cam - last aim cam|: max {max(jumps):.2f}, "
              f"mean {sum(jumps) / len(jumps):.2f} deg; |aim cam - ped| at release: max {max(offsets):.1f}, "
              f"mean {sum(offsets) / len(offsets):.1f} deg")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
