"""Draws the stencil shadow volumes of a -SaStencilShadowDump file over a capture (bug 289).

The port writes, with -SaStencilShadowDump=<file>, each pool entry's volume (GTA metres, three
vertices a triangle, BuildVolume's order: caps, then two triangles a silhouette edge). This script
projects them with the capture's camera (-SaCaptureEye / -SaCaptureLookAt, the RenderWare
projection the port draws: horizontal FOV 70 over 4:3, stretched over the picture) and draws each
entry's triangle edges in its own colour, so a line in the picture can be told to belong to an entry.

    python tools/stencil_volume_overlay.py <dump> <capture.png> <eye x,y,z> <look-at x,y,z> <out.png>
        [--fov 70] [--aspect 1.3333] [--entry N ...]
"""
import argparse
import math

from PIL import Image, ImageDraw

COLOURS = [(255, 0, 0), (0, 160, 255), (0, 200, 0), (255, 160, 0), (200, 0, 200), (0, 220, 220), (255, 255, 0)]


def read_dump(path):
    entries, current = [], None
    with open(path, encoding="utf-8") as f:
        for line in f:
            words = line.split()
            if not words or words[0] == "#":
                continue
            if words[0] == "entry":
                current = {"header": " ".join(words), "index": int(words[1]), "vertices": []}
                entries.append(current)
            elif current is not None:
                current["vertices"].append(tuple(float(w) for w in words[:3]))
    return entries


def projector(eye, look_at, size, fov, aspect):
    def sub(a, b):
        return [a[i] - b[i] for i in range(3)]

    def norm(a):
        length = math.sqrt(sum(x * x for x in a))
        return [x / length for x in a]

    def cross(a, b):
        return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]

    def dot(a, b):
        return sum(a[i] * b[i] for i in range(3))

    forward = norm(sub(look_at, eye))
    right = norm(cross(forward, [0, 0, 1]))
    up = cross(right, forward)
    tan_x = math.tan(math.radians(fov / 2))
    tan_y = tan_x / aspect
    width, height = size

    def project(p):
        v = sub(p, eye)
        z = dot(v, forward)
        if z < 0.05:
            return None
        return (width / 2 + dot(v, right) / z / tan_x * width / 2, height / 2 - dot(v, up) / z / tan_y * height / 2)

    return project


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("dump")
    parser.add_argument("capture")
    parser.add_argument("eye")
    parser.add_argument("look_at")
    parser.add_argument("out")
    parser.add_argument("--fov", type=float, default=70.0)
    parser.add_argument("--aspect", type=float, default=4.0 / 3.0)
    parser.add_argument("--entry", type=int, action="append", help="only these pool entries")
    args = parser.parse_args()
    eye = [float(v) for v in args.eye.split(",")]
    look_at = [float(v) for v in args.look_at.split(",")]
    image = Image.open(args.capture).convert("RGB")
    project = projector(eye, look_at, image.size, args.fov, args.aspect)
    draw = ImageDraw.Draw(image)
    for n, entry in enumerate(read_dump(args.dump)):
        print(f"{COLOURS[n % len(COLOURS)]}: {entry['header']}")
        if args.entry and entry["index"] not in args.entry:
            continue
        vertices = entry["vertices"]
        for t in range(0, len(vertices) - 2, 3):
            points = [project(v) for v in vertices[t:t + 3]]
            if None in points:
                continue
            draw.line(points + [points[0]], fill=COLOURS[n % len(COLOURS)], width=1)
    image.save(args.out)


if __name__ == "__main__":
    main()
