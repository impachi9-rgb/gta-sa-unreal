"""Projects the instances of a -SaDrawnLog / -SaHeldLog log onto the frame (bug 351).

Names what covers a region of a frame: reads the last "Held log" block of a game log, projects
each instance's bound sphere (position + bound centre, rotation ignored) with the shot's camera
and prints those whose sphere overlaps the region. The camera is the one of
tools/slod_frames.ps1's shot ("eye" and "look" in GTA metres, -SaFov= horizontal degrees).

    python tools/drawn_log_project.py <log> --eye 1936.4,-1736.4,14.5 --look 1813.6,-736.4,116 \
        --fov 4 --region 380,160,1660,800

Then -SaHideModels=<names> on the same shot confirms which model it is.
"""
import argparse
import math
import re

ROW = re.compile(r"\s+(\S+) \(flags (\S+)\) pos ([-\d.]+),([-\d.]+),([-\d.]+) bound ([-\d.]+),([-\d.]+),([-\d.]+) "
                 r"r ([-\d.]+) at (\d+) m.*materials (.*)")


def vector(text):
    return [float(v) for v in text.split(",")]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("log")
    parser.add_argument("--eye", type=vector, required=True)
    parser.add_argument("--look", type=vector, required=True)
    parser.add_argument("--fov", type=float, default=70.0, help="horizontal degrees (-SaFov=)")
    parser.add_argument("--res", default="1920x1080")
    parser.add_argument("--region", type=vector, help="x0,y0,x1,y1 in pixels (default: the whole frame)")
    args = parser.parse_args()
    width, height = (int(v) for v in args.res.split("x"))
    x0, y0, x1, y1 = args.region or (0, 0, width, height)
    lines = open(args.log, encoding="utf-8", errors="replace").read().splitlines()
    starts = [i for i, line in enumerate(lines) if "Held log" in line]
    if not starts:
        raise SystemExit("no Held log block: run the shot with -SaDrawnLog or -SaHeldLog")
    eye = args.eye
    forward = [args.look[i] - eye[i] for i in range(3)]
    length = math.sqrt(sum(v * v for v in forward))
    forward = [v / length for v in forward]
    right = [forward[1], -forward[0], 0.0]
    length = math.sqrt(sum(v * v for v in right))
    right = [v / length for v in right]
    up = [right[1] * forward[2] - right[2] * forward[1], right[2] * forward[0] - right[0] * forward[2],
          right[0] * forward[1] - right[1] * forward[0]]
    focal = width / 2 / math.tan(math.radians(args.fov / 2))
    for line in lines[starts[-1] + 1:]:
        match = ROW.match(line)
        if not match:
            break
        centre = [float(match.group(i)) + float(match.group(i + 3)) for i in (3, 4, 5)]
        radius = float(match.group(9))
        offset = [centre[i] - eye[i] for i in range(3)]
        depth = sum(offset[i] * forward[i] for i in range(3))
        if depth <= radius:
            continue
        sx = width / 2 + sum(offset[i] * right[i] for i in range(3)) / depth * focal
        sy = height / 2 - sum(offset[i] * up[i] for i in range(3)) / depth * focal
        sr = radius / depth * focal
        if sx + sr > x0 and sx - sr < x1 and sy + sr > y0 and sy - sr < y1:
            print(f"{match.group(1):24s} {match.group(2):9s} {match.group(10):>5} m  screen {sx:6.0f},{sy:6.0f} "
                  f"r {sr:5.0f}  {match.group(11)[:60]}")


if __name__ == "__main__":
    main()
