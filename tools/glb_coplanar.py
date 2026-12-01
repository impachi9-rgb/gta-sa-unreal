"""Finds overlapping near-coplanar triangles in the visible geometry of world models (z-fighting).

Two triangles of a model's visible meshes z-fight on screen when they lie in nearly the same plane
and overlap. The executable draws them as they come; whether one wins depends on the depth
precision and on the draw order, so the report lists every such pair with the materials of both,
its distance apart and its angle, for comparison with the port.

    python tools/glb_coplanar.py <model.glb>... [--distance 0.02] [--angle 2] [--json out.json]
    python tools/glb_coplanar.py --place <model.glb>@x,y,z,qx,qy,qz,qw ... (placed as an IPL does;
        only pairs from different placements are reported)

Only nodes the import keeps are read (tools/world_glb.py: collision and breakable nodes and
damaged states are left out); node transforms are applied. Triangles closer than --distance
metres along the normal and less than --angle degrees apart whose projections overlap by more
than 1 cm^2 are reported.
"""
import argparse
import json
import math
import struct
import sys
from pathlib import Path

from world_glb import read_glb, visible_document

COMPONENT = {5120: "b", 5121: "B", 5122: "h", 5123: "H", 5125: "I", 5126: "f"}
WIDTH = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}


def accessor(document, binary, index):
    a = document["accessors"][index]
    view = document["bufferViews"][a["bufferView"]]
    code = COMPONENT[a["componentType"]]
    count = WIDTH[a["type"]]
    layout = struct.Struct("<" + code * count)
    stride = view.get("byteStride", layout.size)
    start = view.get("byteOffset", 0) + a.get("byteOffset", 0)
    return [layout.unpack_from(binary, start + i * stride) for i in range(a["count"])]


def matmul(a, b):
    return [[sum(a[r][k] * b[k][c] for k in range(4)) for c in range(4)] for r in range(4)]


def node_matrix(node):
    if "matrix" in node:
        m = node["matrix"]
        return [[m[c * 4 + r] for c in range(4)] for r in range(4)]
    t = node.get("translation", [0, 0, 0])
    x, y, z, w = node.get("rotation", [0, 0, 0, 1])
    s = node.get("scale", [1, 1, 1])
    r = [[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
         [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
         [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]
    return [[r[i][0] * s[0], r[i][1] * s[1], r[i][2] * s[2], t[i]] for i in range(3)] + [[0, 0, 0, 1]]


def triangles(document, binary):
    out = []
    nodes = document.get("nodes", [])

    def visit(index, parent):
        node = nodes[index]
        m = matmul(parent, node_matrix(node))
        if "mesh" in node:
            for primitive in document["meshes"][node["mesh"]]["primitives"]:
                mode = primitive.get("mode", 4)
                positions = accessor(document, binary, primitive["attributes"]["POSITION"])
                positions = [tuple(sum(m[r][c] * (p[c] if c < 3 else 1.0) for c in range(4)) for r in range(3))
                             for p in positions]
                indices = ([i[0] for i in accessor(document, binary, primitive["indices"])]
                           if "indices" in primitive else list(range(len(positions))))
                material = document["materials"][primitive["material"]].get("name", "?") if "material" in primitive else "?"
                if mode == 4:
                    tris = [indices[i:i + 3] for i in range(0, len(indices) - 2, 3)]
                elif mode == 5:
                    tris = [(indices[i], indices[i + 1], indices[i + 2]) if i % 2 == 0 else
                            (indices[i + 1], indices[i], indices[i + 2]) for i in range(len(indices) - 2)]
                else:
                    continue
                for a, b, c in tris:
                    if a == b or b == c or a == c:
                        continue
                    out.append((positions[a], positions[b], positions[c], material))
        for child in node.get("children", []):
            visit(child, m)

    identity = [[1 if r == c else 0 for c in range(4)] for r in range(4)]
    for root in document["scenes"][document.get("scene", 0)]["nodes"]:
        visit(root, identity)
    return out


def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def clip(polygon, a, b):
    """Sutherland-Hodgman: the part of a 2D polygon left of the edge a->b."""
    def side(p):
        return (b[0] - a[0]) * (p[1] - a[1]) - (b[1] - a[1]) * (p[0] - a[0])
    out = []
    for i, p in enumerate(polygon):
        q = polygon[(i + 1) % len(polygon)]
        sp, sq = side(p), side(q)
        if sp >= 0:
            out.append(p)
        if (sp >= 0) != (sq >= 0):
            t = sp / (sp - sq)
            out.append((p[0] + (q[0] - p[0]) * t, p[1] + (q[1] - p[1]) * t))
    return out


def area2(polygon):
    return abs(sum(polygon[i][0] * polygon[(i + 1) % len(polygon)][1] - polygon[(i + 1) % len(polygon)][0] * polygon[i][1]
                   for i in range(len(polygon)))) / 2


def overlaps(t, u, distance, angle):
    n = cross(sub(t[1], t[0]), sub(t[2], t[0]))
    ln = math.sqrt(dot(n, n))
    m = cross(sub(u[1], u[0]), sub(u[2], u[0]))
    lm = math.sqrt(dot(m, m))
    if ln < 1e-9 or lm < 1e-9:
        return None
    n = (n[0] / ln, n[1] / ln, n[2] / ln)
    m = (m[0] / lm, m[1] / lm, m[2] / lm)
    cosine = abs(dot(n, m))
    if cosine < math.cos(math.radians(angle)):
        return None
    gap = max(abs(dot(sub(p, t[0]), n)) for p in u[:3])
    if gap > distance:
        return None
    # Project both onto t's plane and intersect.
    e1 = sub(t[1], t[0])
    l1 = math.sqrt(dot(e1, e1))
    e1 = (e1[0] / l1, e1[1] / l1, e1[2] / l1)
    e2 = cross(n, e1)
    flat = lambda p: (dot(sub(p, t[0]), e1), dot(sub(p, t[0]), e2))
    a = [flat(p) for p in t[:3]]
    b = [flat(p) for p in u[:3]]
    if (a[1][0] - a[0][0]) * (a[2][1] - a[0][1]) - (a[1][1] - a[0][1]) * (a[2][0] - a[0][0]) < 0:
        a.reverse()
    polygon = b
    for i in range(3):
        if not polygon:
            break
        polygon = clip(polygon, a[i], a[(i + 1) % 3])
    if len(polygon) < 3:
        return None
    shared = area2(polygon)
    if shared < 1e-4:
        return None
    return {"gap": gap, "angle": math.degrees(math.acos(min(1.0, cosine))), "area": shared}


def load(path, place=None):
    document, chunks = read_glb(path)
    binary = chunks[0][1] if chunks else b""
    visible, _, _ = visible_document(document)
    # glTF is y-up; the game's model space is z-up: (x, y, z) = (x, -z, y) of glTF.
    tris = [tuple((p[0], -p[2], p[1]) for p in t[:3]) + (t[3],) for t in triangles(visible, binary)]
    if place:
        x, y, z, qx, qy, qz, qw = place
        # IPL rotations are stored conjugated (CFileLoader::LoadObjectInstance inverts them).
        m = node_matrix({"translation": [x, y, z], "rotation": [-qx, -qy, -qz, qw]})
        tris = [tuple(tuple(sum(m[r][c] * (p[c] if c < 3 else 1.0) for c in range(4)) for r in range(3))
                      for p in t[:3]) + (f"{path.stem}:{t[3]}",) for t in tris]
    return tris


def report(path, distance, angle, tris=None, owner=None):
    tris = tris if tris is not None else load(path)
    pairs = []
    for i in range(len(tris)):
        for j in range(i + 1, len(tris)):
            if owner and owner[i] == owner[j]:
                continue
            t, u = tris[i], tris[j]
            lo = [min(p[k] for p in t[:3]) - distance for k in range(3)]
            hi = [max(p[k] for p in t[:3]) + distance for k in range(3)]
            if any(max(p[k] for p in u[:3]) < lo[k] or min(p[k] for p in u[:3]) > hi[k] for k in range(3)):
                continue
            hit = overlaps(t, u, distance, angle)
            if hit:
                centre = tuple(round(sum(p[k] for p in u[:3]) / 3, 2) for k in range(3))
                pairs.append({"a": t[3], "b": u[3], "centre": centre, **{k: round(v, 4) for k, v in hit.items()}})
    return {"model": str(path), "triangles": len(tris), "pairs": pairs}


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("models", nargs="*", type=Path)
    parser.add_argument("--place", nargs="+", default=[])
    parser.add_argument("--distance", type=float, default=0.02)
    parser.add_argument("--angle", type=float, default=2.0)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    results = []
    if args.place:
        tris, owner = [], []
        for index, item in enumerate(args.place):
            path, numbers = item.rsplit("@", 1)
            placed = load(Path(path), [float(v) for v in numbers.split(",")])
            tris += placed
            owner += [index] * len(placed)
        args.models = [Path("placed")]
    for path in args.models:
        try:
            result = (report(path, args.distance, args.angle, tris, owner) if args.place
                      else report(path, args.distance, args.angle))
        except ValueError as error:
            print(f"{path.stem}: skipped ({error})", file=sys.stderr)
            continue
        results.append(result)
        print(f"{result['model']}: {result['triangles']} triangles, {len(result['pairs'])} overlapping near-coplanar pairs")
        summary = {}
        for pair in result["pairs"]:
            key = (pair["a"], pair["b"])
            entry = summary.setdefault(key, [0, 0.0, 0.0, pair["centre"]])
            entry[0] += 1
            entry[1] += pair["area"]
            entry[2] = max(entry[2], pair["gap"])
        for (a, b), (count, total, gap, centre) in sorted(summary.items(), key=lambda kv: -kv[1][1]):
            print(f"  {a} / {b}: {count} pairs, {total:.2f} m^2, gap up to {gap * 1000:.1f} mm, e.g. at {centre}")
    if args.json:
        args.json.write_text(json.dumps(results, indent=1), encoding="utf-8")


if __name__ == "__main__":
    main()
