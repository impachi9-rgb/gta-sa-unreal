"""Which map models a line of sight crosses, and how far along it: settles "is this drawn in front of
or behind that" from the user's IPL and model geometry instead of by eye (bug 216).

Casts rays from a camera to target points against the triangles of every non-LOD IPL placement
near the camera (game metres, the IPL rotation applied as the game does: the stored quaternion
conjugated) and prints, per ray, each model hit with the distance of its nearest triangle, nearest
first. Interior placements (area != 0) are left out unless --interiors. A target can also be a
point of a placed model: --model-point KEY:x,y,z is the model-space point x,y,z (SA axes, as in the
model, z up) of the placement with that IPL key, e.g. the end of a traffic-light arm.

  python tools/ray_depth.py --camera 1414.9,-1424.2,14.3 --target 1439.2,-1447.2,18.2
  python tools/ray_depth.py --camera 1414.9,-1424.2,14.3 --model-point maps/la/lan_stream0.ipl:274:-6.9,0.45,2.58
  python tools/ray_depth.py --camera ... --near 1439.7,-1440.3 --radius 30   # placements and keys
  python tools/ray_depth.py --camera ... --target ... --all-hits   # every crossing, not only the nearest

--all-hits lists every surface a ray crosses per model (crossings closer than 5 cm merged): the near
and far parts of one model, e.g. the two lattice cones of the Watts towers (bug 183), which a
depth-less translucent material draws in triangle order whatever their distance.
"""
import argparse
import json
import math
import struct
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from sa_paths import lookup as sa_lookup  # noqa: E402
from region_manifest import ide_models, ipl_files  # noqa: E402
from world_ipl import ContentPaths, placements  # noqa: E402

CONTENT = sa_lookup("SA_CONTENT_ROOT")


def rotation(quaternion):
    """Rotation matrix of a placement: the IPL quaternion conjugated (CEntity from the IPL)."""
    x, y, z, w = quaternion
    x, y, z = -x, -y, -z
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def node_matrix(node):
    matrix = np.eye(4)
    if "matrix" in node:
        return np.array(node["matrix"], dtype=float).reshape(4, 4).T
    if "scale" in node:
        matrix = matrix @ np.diag(list(node["scale"]) + [1.0])
    if "rotation" in node:
        r = np.eye(4)
        r[:3, :3] = rotation([-c for c in node["rotation"][:3]] + [node["rotation"][3]])
        matrix = r @ matrix
    if "translation" in node:
        t = np.eye(4)
        t[:3, 3] = node["translation"]
        matrix = t @ matrix
    return matrix


def model_triangles(path):
    """Triangles of a converted model (glTF, y up) in SA model space (z up), shadow mesh left out."""
    data = path.read_bytes()
    length = struct.unpack("<I", data[12:16])[0]
    gltf = json.loads(data[20:20 + length])
    binary = 20 + length + 8

    def accessor(index, components):
        item = gltf["accessors"][index]
        view = gltf["bufferViews"][item["bufferView"]]
        kind = {5126: np.float32, 5125: np.uint32, 5123: np.uint16, 5121: np.uint8}[item["componentType"]]
        offset = binary + view.get("byteOffset", 0) + item.get("byteOffset", 0)
        values = np.frombuffer(data, kind, item["count"] * components, offset)
        return values.reshape(-1, components) if components > 1 else values

    result = []

    def visit(index, parent):
        node = gltf["nodes"][index]
        matrix = parent @ node_matrix(node)
        if "mesh" in node and "shadow" not in node.get("name", "").lower():
            for primitive in gltf["meshes"][node["mesh"]]["primitives"]:
                if primitive.get("mode", 4) not in (4, 5) or "indices" not in primitive:
                    continue
                vertices = accessor(primitive["attributes"]["POSITION"], 3).astype(float)
                vertices = (np.c_[vertices, np.ones(len(vertices))] @ matrix.T)[:, :3]
                vertices = np.stack([vertices[:, 0], -vertices[:, 2], vertices[:, 1]], 1)
                indices = accessor(primitive["indices"], 1).astype(np.int64)
                if primitive.get("mode", 4) == 5:
                    faces = [(indices[i], indices[i + 1], indices[i + 2]) if i % 2 == 0 else
                             (indices[i + 1], indices[i], indices[i + 2]) for i in range(len(indices) - 2)]
                    indices = np.array(faces, dtype=np.int64).reshape(-1, 3)
                else:
                    indices = indices.reshape(-1, 3)
                result.append(vertices[indices])
        for child in node.get("children", []):
            visit(child, matrix)

    children = {c for node in gltf["nodes"] for c in node.get("children", [])}
    roots = gltf["scenes"][gltf.get("scene", 0)]["nodes"] if "scenes" in gltf else \
        [i for i in range(len(gltf["nodes"])) if i not in children]
    for root in roots:
        visit(root, np.eye(4))
    return np.concatenate(result) if result else np.zeros((0, 3, 3))


def ray_hits(triangles, origin, direction):
    """Distances along a unit direction at which the ray meets the triangles (both faces)."""
    edge1 = triangles[:, 1] - triangles[:, 0]
    edge2 = triangles[:, 2] - triangles[:, 0]
    p = np.cross(direction, edge2)
    det = (edge1 * p).sum(1)
    valid = np.abs(det) > 1e-12
    inverse = np.where(valid, 1.0 / np.where(valid, det, 1.0), 0.0)
    s = origin - triangles[:, 0]
    u = (s * p).sum(1) * inverse
    q = np.cross(s, edge1)
    v = (q * direction).sum(1) * inverse
    t = (edge2 * q).sum(1) * inverse
    return t[valid & (u >= 0) & (v >= 0) & (u + v <= 1) & (t > 0)]


def point(text):
    values = [float(v) for v in text.split(",")]
    if len(values) != 3:
        raise argparse.ArgumentTypeError(f"expected x,y,z: {text}")
    return np.array(values)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--camera", type=point, required=True)
    parser.add_argument("--target", type=point, action="append", default=[])
    parser.add_argument("--model-point", action="append", default=[], help="IPL key:x,y,z in model space")
    parser.add_argument("--near", help="x,y: list the placements around this point with their keys")
    parser.add_argument("--radius", type=float, default=250.0, help="placements this close to the camera")
    parser.add_argument("--interiors", action="store_true")
    parser.add_argument("--all-hits", action="store_true", help="every crossing per model, not only the nearest")
    parser.add_argument("--content", default=CONTENT)
    args = parser.parse_args()

    paths = ContentPaths(args.content)
    models = ide_models(paths)
    main_ipls, streamed = ipl_files(paths)
    rows, _, _ = placements(paths, main_ipls, streamed)
    rows = [r for r in rows if r["model_id"] in models and not models[r["model_id"]]["name"].lower().startswith("lod")
            and (args.interiors or r.get("area", 0) == 0)]
    by_key = {r["key"]: r for r in rows}

    if args.near:
        x, y = (float(v) for v in args.near.split(","))
        for r in sorted(rows, key=lambda r: math.hypot(r["position"][0] - x, r["position"][1] - y)):
            if math.hypot(r["position"][0] - x, r["position"][1] - y) > args.radius:
                break
            print(f"{models[r['model_id']]['name']:28s} {r['key']:34s} {[round(v, 2) for v in r['position']]}")
        return

    targets = [(f"{t[0]:.2f},{t[1]:.2f},{t[2]:.2f}", t) for t in args.target]
    for item in args.model_point:
        key, local = item.rsplit(":", 1)
        row = by_key[key]
        world = rotation(row["ipl_rotation"]) @ point(local) + np.array(row["position"])
        targets.append((f"{models[row['model_id']]['name']} {local}", world))
    if not targets:
        parser.error("give --target, --model-point or --near")

    cache = {}
    placed = []
    for r in rows:
        if math.hypot(r["position"][0] - args.camera[0], r["position"][1] - args.camera[1]) > args.radius:
            continue
        model = models[r["model_id"]]
        glb = f"objects/{Path(model['ide']).stem}/{model['name']}.glb"
        if glb not in cache:
            try:
                cache[glb] = model_triangles(paths.resolve(glb))
            except (KeyError, FileNotFoundError):
                cache[glb] = None
        if cache[glb] is None or not len(cache[glb]):
            continue
        world = cache[glb] @ rotation(r["ipl_rotation"]).T + np.array(r["position"])
        placed.append((model["name"], r["key"], world))

    for label, target in targets:
        direction = target - args.camera
        distance = float(np.linalg.norm(direction))
        direction /= distance
        print(f"ray to {label}: {distance:.2f} m")
        hits = []
        for name, key, triangles in placed:
            found = ray_hits(triangles, args.camera, direction)
            if not len(found):
                continue
            if args.all_hits:
                last = None
                for t in sorted(float(v) for v in found):
                    if last is None or t - last > 0.05:
                        hits.append((t, name, key))
                    last = t
            else:
                hits.append((float(found.min()), name, key))
        for t, name, key in sorted(hits):
            mark = "  in front of the target" if t < distance - 0.05 else ""
            print(f"  {t:7.2f} m  {name:28s} {key}{mark}")


if __name__ == "__main__":
    main()
