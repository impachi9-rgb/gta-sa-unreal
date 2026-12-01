"""Compares, from the converted data, how bright each HD model and its LOD are drawn (bug 186).

Every IPL instance with a LOD link gives a pair (HD model, LOD model). For both models the tool
reads the visible geometry of the glb and computes, area-weighted over the triangles:

  - lit: the share of the area whose geometry has rpGEOMETRYLIGHT (the converter's mesh
    extras "lit"; tools/ue_world_unlit.py sets SaLit = 0 on the rest);
  - day / night: the mean prelit colour in the game's bytes (COLOR_0 / _NIGHT_COLOR are linear
    in the glb, the shader encodes them back, tools/ue_world_day_colours.py);
  - tex: the mean colour of the material textures (PNG bytes), times the material colour;
  - drawn: what the world shader of tools/ue_world_import.py makes of it,
    tex * colour * saturate(lerp(day, night, balance) + ambient * lit),
    at noon (balance 0) and at midnight (balance 1) with the timecyc.dat ambient of weather 0.

and lists the pairs whose drawn luminance (Rec.601) differs by more than --threshold, with the
factor that explains most of the difference (prelit, texture, lit flag, material colour). It is a
first-order measure: what the camera sees of a model is not the mean of its whole surface.

  python tools/lod_pair_brightness.py [--threshold 0.15] [--csv out.csv] [--near X,Y --radius R]
  python tools/lod_pair_brightness.py --model LAcityhall1_LAn

Reads the content directory only; writes nothing unless --csv is given.
"""
import argparse
import csv
import io
import json
import math
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
from sa_paths import lookup as sa_lookup  # noqa: E402
from region_manifest import ide_models, ipl_files  # noqa: E402
from world_coordinates import ipl_game_rotation  # noqa: E402
from world_ipl import ContentPaths, placements  # noqa: E402

CONTENT = sa_lookup("SA_CONTENT_ROOT")
COMPONENT = {5120: np.int8, 5121: np.uint8, 5122: np.int16, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
WIDTH = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}
SCALE = {5121: 255.0, 5123: 65535.0}
LUMA = np.array([0.299, 0.587, 0.114])


def srgb(linear):
    linear = np.clip(linear, 0.0, 1.0)
    return np.where(linear <= 0.0031308, linear * 12.92, 1.055 * np.power(linear, 1 / 2.4) - 0.055)


def read_glb(path):
    data = path.read_bytes()
    length = struct.unpack_from("<I", data, 12)[0]
    document = json.loads(data[20:20 + length])
    offset = 20 + length
    binary = b""
    if offset + 8 <= len(data):
        size = struct.unpack_from("<I", data, offset)[0]
        binary = data[offset + 8:offset + 8 + size]
    return document, binary


def accessor(document, binary, index):
    item = document["accessors"][index]
    view = document["bufferViews"][item["bufferView"]]
    width = WIDTH[item["type"]]
    kind = COMPONENT[item["componentType"]]
    size = np.dtype(kind).itemsize * width
    start = view.get("byteOffset", 0) + item.get("byteOffset", 0)
    stride = view.get("byteStride", 0) or size
    raw = np.frombuffer(binary, np.uint8, count=stride * (item["count"] - 1) + size, offset=start)
    rows = np.lib.stride_tricks.as_strided(raw, (item["count"], size), (stride, 1)).copy()
    values = rows.view(kind).reshape(item["count"], width).astype(np.float64)
    if item.get("normalized") and item["componentType"] in SCALE:
        values /= SCALE[item["componentType"]]
    return values


def timecycle_ambient(content):
    """(noon, midnight) ambient of weather 0 (EXTRASUNNY_LA) in timecyc.dat, as 0..1."""
    rows = []
    for line in (content / "data" / "timecyc.dat").read_text(encoding="cp1252").splitlines():
        line = line.strip()
        if not line or line.startswith("/"):
            continue
        rows.append([int(value) for value in line.split()[:3]])
        if len(rows) == 8:
            break
    # Rows: midnight, 5AM, 6AM, 7AM, midday, 7PM, 8PM, 10PM.
    return np.array(rows[4]) / 255.0, np.array(rows[0]) / 255.0


class Textures:
    def __init__(self):
        self.cache = {}

    def mean(self, path, key=None):
        """Mean RGB (bytes / 255) of a PNG file, or of PNG bytes (path a BytesIO) cached by key."""
        key = key or str(path).casefold()
        if key not in self.cache:
            try:
                with Image.open(path) as image:
                    rgba = np.asarray(image.convert("RGBA"), dtype=np.float64) / 255.0
                self.cache[key] = rgba[..., :3].reshape(-1, 3).mean(0)
            except (OSError, ValueError):
                self.cache[key] = None
        return self.cache[key]


def visible_meshes(document):
    nodes = document.get("nodes", [])
    roots = document["scenes"][document.get("scene", 0)]["nodes"]
    pending = [(index, "ok", False) for index in roots]
    found = []
    while pending:
        index, state, excluded = pending.pop()
        node = nodes[index]
        metadata = (node.get("extras") or {}).get("gtasa") or {}
        state = metadata.get("state", state)
        excluded = excluded or "collision" in metadata or metadata.get("role") == "breakable"
        if "mesh" in node and not excluded and state != "damaged":
            found.append(node["mesh"])
        pending.extend((child, state, excluded) for child in node.get("children", []))
    return found


def model_triangles(path, textures):
    """Per visible triangle: area, unit normal and centroid in the game's model space (z up),
    day and night prelit (game bytes / 255), albedo (texture mean times material colour), lit."""
    document, binary = read_glb(path)
    materials = document.get("materials", [])
    images = document.get("images", [])
    gltf_textures = document.get("textures", [])
    parts = []
    missing_tex = 0
    for mesh_index in visible_meshes(document):
        mesh = document["meshes"][mesh_index]
        lit = bool(((mesh.get("extras") or {}).get("gtasa") or {}).get("lit", True))
        for primitive in mesh.get("primitives", []):
            attributes = primitive.get("attributes", {})
            mode = primitive.get("mode", 4)
            if mode not in (4, 5) or "POSITION" not in attributes:
                continue
            # glTF is y up; the game's model space is (x, -z, y) of it.
            gltf = accessor(document, binary, attributes["POSITION"])
            positions = np.stack([gltf[:, 0], -gltf[:, 2], gltf[:, 1]], axis=1)
            if "indices" in primitive:
                flat = accessor(document, binary, primitive["indices"]).astype(np.int64).reshape(-1)
            else:
                flat = np.arange(len(positions))
            if mode == 4:
                indices = flat[:len(flat) // 3 * 3].reshape(-1, 3)
            elif len(flat) >= 3:
                # Triangle strip (the converter keeps RenderWare's tristrips): every odd triangle
                # is wound the other way; degenerate triangles have no area and drop out.
                indices = np.stack([flat[:-2], flat[1:-1], flat[2:]], axis=1)
                odd = np.arange(len(indices)) % 2 == 1
                indices[odd] = indices[odd][:, [1, 0, 2]]
            else:
                continue
            a, b, c = (positions[indices[:, k]] for k in range(3))
            cross = np.cross(b - a, c - a)
            length = np.linalg.norm(cross, axis=1)
            keep = length > 1e-9
            if not keep.any():
                continue
            indices, a, b, c, cross, length = indices[keep], a[keep], b[keep], c[keep], cross[keep], length[keep]
            ones = np.ones((len(positions), 3))
            day = srgb(accessor(document, binary, attributes["COLOR_0"])[:, :3]) if "COLOR_0" in attributes else ones
            night = srgb(accessor(document, binary, attributes["_NIGHT_COLOR"])[:, :3])                 if "_NIGHT_COLOR" in attributes else day
            tex = np.ones(3)
            colour = np.ones(3)
            if "material" in primitive:
                material = materials[primitive["material"]]
                pbr = material.get("pbrMetallicRoughness", {})
                colour = srgb(np.array(pbr.get("baseColorFactor", [1, 1, 1, 1])[:3], dtype=np.float64))
                reference = pbr.get("baseColorTexture")
                if reference is not None:
                    source = gltf_textures[reference["index"]].get("source")
                    image = images[source] if source is not None else {}
                    if "uri" in image:
                        value = textures.mean((path.parent / image["uri"]).resolve())
                    elif "bufferView" in image:
                        # A texture of the model's own TXD is embedded in the glb.
                        view = document["bufferViews"][image["bufferView"]]
                        start = view.get("byteOffset", 0)
                        value = textures.mean(io.BytesIO(binary[start:start + view["byteLength"]]),
                                              f"{str(path).casefold()}#{image.get('name')}")
                    else:
                        value = None
                    if value is None:
                        missing_tex += 1
                    else:
                        tex = value
            count = len(indices)
            parts.append({
                "area": 0.5 * length,
                "normal": cross / length[:, None],
                "centroid": (a + b + c) / 3,
                "volume": np.einsum("ij,ij->i", a, np.cross(b, c)) / 6,
                "day": (day[indices[:, 0]] + day[indices[:, 1]] + day[indices[:, 2]]) / 3,
                "night": (night[indices[:, 0]] + night[indices[:, 1]] + night[indices[:, 2]]) / 3,
                "albedo": np.tile(tex * colour, (count, 1)),
                "lit": np.full(count, lit),
            })
    if not parts:
        return None
    result = {key: np.concatenate([part[key] for part in parts]) for key in parts[0]}
    # Outward normals: RenderWare's winding is not known per model, so the sign of the signed
    # volume picks it (a closed model has a positive volume with outward normals).
    if result["volume"].sum() < 0:
        result["normal"] = -result["normal"]
    result["missing_tex"] = missing_tex
    return result


def aggregate(triangles, weights, ambient_noon, ambient_night):
    total = weights.sum()
    if total <= 0:
        return None
    w = weights[:, None] / total
    lit = triangles["lit"][:, None]
    noon = triangles["albedo"] * np.clip(triangles["day"] + ambient_noon * lit, 0, 1)
    midnight = triangles["albedo"] * np.clip(triangles["night"] + ambient_night * lit, 0, 1)
    return {"day": (triangles["day"] * w).sum(0), "night": (triangles["night"] * w).sum(0),
            "tex": (triangles["albedo"] * w).sum(0), "noon": (noon * w).sum(0),
            "midnight": (midnight * w).sum(0), "lit": float((lit[:, 0] * w[:, 0]).sum()),
            "missing_tex": triangles["missing_tex"]}


def view_weights(triangles, rotation, position, camera):
    """Projected area towards the camera of each front-facing triangle (no occlusion)."""
    matrix = rotation_matrix(rotation)
    normal = triangles["normal"] @ matrix.T
    centroid = triangles["centroid"] @ matrix.T + np.array(position)
    to_camera = np.array(camera) - centroid
    distance = np.linalg.norm(to_camera, axis=1)
    facing = np.einsum("ij,ij->i", normal, to_camera) / np.maximum(distance, 1e-6)
    return triangles["area"] * np.maximum(facing, 0) / np.maximum(distance, 1e-6) ** 2


def rotation_matrix(rotation):
    x, y, z, w = rotation
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def luma(value):
    return float(value @ LUMA)


def cause(hd, lod):
    """The factor whose LOD/HD log ratio explains most of the drawn difference at noon or night."""
    factors = {
        "prelit day": math.log(max(luma(lod["day"]), 1e-4) / max(luma(hd["day"]), 1e-4)),
        "prelit night": math.log(max(luma(lod["night"]), 1e-4) / max(luma(hd["night"]), 1e-4)),
        "texture": math.log(max(luma(lod["tex"]), 1e-4) / max(luma(hd["tex"]), 1e-4)),
    }
    names = sorted(factors, key=lambda name: -abs(factors[name]))
    parts = [f"{name} {math.exp(factors[name]):.2f}" for name in names if abs(factors[name]) > 0.05]
    if abs(hd["lit"] - lod["lit"]) > 0.01:
        parts.insert(0, f"lit {hd['lit']:.2f}->{lod['lit']:.2f}")
    return ", ".join(parts) or "mixed"


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--content", default=CONTENT)
    parser.add_argument("--threshold", type=float, default=0.15,
                        help="relative difference of drawn luminance that is listed (0.15 = 15%%)")
    parser.add_argument("--csv", help="write every pair to this CSV")
    parser.add_argument("--near", help="X,Y: only pairs placed within --radius of this point")
    parser.add_argument("--radius", type=float, default=300.0)
    parser.add_argument("--model", help="only pairs whose HD or LOD model has this name")
    parser.add_argument("--top", type=int, default=60)
    parser.add_argument("--view", help="X,Y,Z: weight each instance's triangles by their projected "
                        "area seen from this camera (front faces, no occlusion) instead of the whole surface")
    args = parser.parse_args()

    content = Path(args.content)
    paths = ContentPaths(content)
    models = ide_models(paths)
    main_ipls, streamed = ipl_files(paths)
    rows, _, _ = placements(paths, main_ipls, streamed)
    by_key = {row["key"]: row for row in rows}
    near = [float(value) for value in args.near.split(",")] if args.near else None
    pairs = {}
    for row in rows:
        if not row.get("lod_key"):
            continue
        lod_row = by_key[row["lod_key"]]
        if near and math.hypot(row["position"][0] - near[0], row["position"][1] - near[1]) > args.radius:
            continue
        hd_model, lod_model = models.get(row["model_id"]), models.get(lod_row["model_id"])
        if not hd_model or not lod_model:
            continue
        if args.model and args.model.casefold() not in (hd_model["name"].casefold(), lod_model["name"].casefold()):
            continue
        key = row["key"] if args.view else (row["model_id"], lod_row["model_id"])
        pairs.setdefault(key, (row, lod_row))

    ambient_noon, ambient_night = timecycle_ambient(content)
    camera = [float(value) for value in args.view.split(",")] if args.view else None
    textures = Textures()
    triangles = {}

    def triangles_of(model_id):
        if model_id not in triangles:
            model = models[model_id]
            path = content / "objects" / Path(model["ide"]).stem.lower() / f"{model['name']}.glb"
            triangles[model_id] = model_triangles(path, textures) if path.exists() else None
        return triangles[model_id]

    def stats_of(row):
        data = triangles_of(row["model_id"])
        if data is None:
            return None
        if camera is None:
            weights = data["area"]
        else:
            weights = view_weights(data, ipl_game_rotation(row["ipl_rotation"], row["flags"]), row["position"], camera)
        return aggregate(data, weights, ambient_noon, ambient_night)

    results = []
    for _, (row, lod_row) in sorted(pairs.items(), key=lambda item: str(item[0])):
        hd, lod = stats_of(row), stats_of(lod_row)
        if hd is None or lod is None:
            continue
        noon = luma(lod["noon"]) / max(luma(hd["noon"]), 1e-4)
        midnight = luma(lod["midnight"]) / max(luma(hd["midnight"]), 1e-4)
        results.append({"hd": models[row["model_id"]]["name"], "lod": models[lod_row["model_id"]]["name"],
                        "x": round(row["position"][0], 1), "y": round(row["position"][1], 1),
                        "noon_hd": luma(hd["noon"]), "noon_lod": luma(lod["noon"]), "noon_ratio": noon,
                        "night_hd": luma(hd["midnight"]), "night_lod": luma(lod["midnight"]),
                        "night_ratio": midnight,
                        "day_hd": luma(hd["day"]), "day_lod": luma(lod["day"]),
                        "nightc_hd": luma(hd["night"]), "nightc_lod": luma(lod["night"]),
                        "tex_hd": luma(hd["tex"]), "tex_lod": luma(lod["tex"]),
                        "lit_hd": hd["lit"], "lit_lod": lod["lit"],
                        "missing_tex": hd["missing_tex"] + lod["missing_tex"],
                        "cause": cause(hd, lod)})

    def off(item):
        return max(abs(math.log(max(item["noon_ratio"], 1e-4))), abs(math.log(max(item["night_ratio"], 1e-4))))

    limit = math.log(1 + args.threshold)
    listed = sorted((item for item in results if off(item) > limit), key=off, reverse=True)
    lit_mismatch = [item for item in results if abs(item["lit_hd"] - item["lit_lod"]) > 0.01]
    print(f"Ambient noon {np.round(ambient_noon * 255).astype(int)}, midnight {np.round(ambient_night * 255).astype(int)} (timecyc.dat weather 0)")
    print(f"{len(results)} LOD/HD model pairs; {len(listed)} differ in drawn luminance by more than "
          f"{args.threshold:.0%} at noon or midnight; {len(lit_mismatch)} differ in the lit flag.")
    darker_noon = sum(1 for item in listed if item["noon_ratio"] < 1 / (1 + args.threshold))
    brighter_noon = sum(1 for item in listed if item["noon_ratio"] > 1 + args.threshold)
    print(f"  at noon: LOD darker {darker_noon}, brighter {brighter_noon}")
    if results:
        ratios = np.array([item["noon_ratio"] for item in results])
        print(f"  noon LOD/HD ratio: median {np.median(ratios):.3f}, "
              f"quartiles {np.percentile(ratios, 25):.3f}..{np.percentile(ratios, 75):.3f}")
    print(f"{'HD':28s} {'LOD':28s} {'x':>8s} {'y':>8s}  noon HD/LOD (ratio)   night HD/LOD (ratio)  cause")
    for item in listed[:args.top]:
        print(f"{item['hd'][:28]:28s} {item['lod'][:28]:28s} {item['x']:8.1f} {item['y']:8.1f}  "
              f"{item['noon_hd']*255:5.1f}/{item['noon_lod']*255:5.1f} ({item['noon_ratio']:.2f})  "
              f"{item['night_hd']*255:5.1f}/{item['night_lod']*255:5.1f} ({item['night_ratio']:.2f})  {item['cause']}")
    if args.csv:
        with open(args.csv, "w", newline="", encoding="utf-8") as handle:
            writer = csv.DictWriter(handle, fieldnames=list(results[0].keys()) if results else ["hd"])
            writer.writeheader()
            writer.writerows(results)


if __name__ == "__main__":
    main()
