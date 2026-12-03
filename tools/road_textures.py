"""Which world textures are road surfaces: measured from where the game's cars drive (bug 341, ADR 0189).

SA has no road flag on a render material, and its texture names do not say it: the asphalt of most
of Los Santos is "snpedtest1", the freeways "sf_road5" or "cos_hiwaymid_256", and the collision of
those roads has the surface DEFAULT under the asphalt and the pavement alike. What does say it is
the car path graph (nodes*.dat, CPathFind): a road is where the cars drive.

For every non-LOD, non-interior IPL placement (the IPL rotation conjugated, as the game places it),
each render triangle that faces up (normal z >= 0.7) counts its area for its texture; the part whose
centroid lies within --reach metres (horizontally, and within --height vertically) of a car path
link (two vehicle nodes of nodes*.dat, the link's centre line) counts as on a road. A texture is a
road texture when at least --share of its upward area is on a road and that area is at least
--min-area square metres. The centre line is the middle of the carriageway (SA's vehicle nodes sit
between the lanes of both directions; a lane is 5 m), so the reach of 3 m takes the asphalt next
to the centre and never the pavement beyond the outer lanes.

Writes Source/SaGameCore/Private/RoadTextures.inc (lower-case names, sorted, one C++ string
literal per line) for sa::reflections::IsRoadTextureName. The names are identifiers of the game's
textures, not the textures; the tool reads the user's converted content (%SA_CONTENT_ROOT%) and
changes nothing there.

    python tools/road_textures.py                 # measure and write the table
    python tools/road_textures.py --check         # measure and compare with the committed table
    python tools/road_textures.py --report N      # also print the N textures nearest the threshold
    python tools/road_textures.py --texture snpedtest1 --texture sidewalk4_lae   # their numbers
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
from ray_depth import node_matrix, rotation  # noqa: E402
from world_ipl import ContentPaths, placements  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
OUTPUT = ROOT / "Source" / "SaGameCore" / "Private" / "RoadTextures.inc"
CELL = 16.0  # metres of the grid that holds the path links
LANE_WIDTH = 5.4  # CPathFind's lane width (CCarPathLink::OneWayLaneOffset, 1 / 16 / 5.4)
# Collision surfaces (data/surfinfo.dat) that are paved: asphalt, pavement, concrete, painted ground.
PAVED = {"DEFAULT", "TARMAC", "TARMAC_FUCKED", "TARMAC_REALLYFUCKED", "PAVEMENT", "PAVEMENT_FUCKED",
         "FUCKED_CONCRETE", "PAINTED_GROUND", "CONCRETE_BEACH"}


def path_links(paths, margin):
    """Car path links: the centre line between two vehicle nodes of nodes*.dat (game metres) and
    the half width of the carriageway from the link's navigation node (CCarPathLink): a two-way
    road spans max(opposite, same-direction lanes) x LANE_WIDTH (5.4 m) plus half the node's
    width (1/16 m) each side of the line, a one-way road its lanes x 5.4 / 2. The margin is taken
    off, so the reach stays on the asphalt and off the kerb."""
    nodes = {}
    navigation = {}
    links = []
    for area in range(64):
        data = paths.resolve(f"paths/nodes{area}.dat").read_bytes()
        total, vehicles, _peds, navi_count, addresses = struct.unpack_from("<5I", data, 0)
        link_count = addresses + 192 if addresses else 0
        navi_base = 20 + total * 28
        link_base = navi_base + navi_count * 14
        navi_link_base = link_base + link_count * 4
        for index in range(navi_count):
            offset = navi_base + index * 14
            width = struct.unpack_from("<b", data, offset + 10)[0] / 16.0
            lanes = data[offset + 11]
            navigation[(area, index)] = (width, lanes & 7, (lanes >> 3) & 7)
        for index in range(vehicles):
            offset = 20 + index * 28
            x, y, z = (v / 8.0 for v in struct.unpack_from("<3h", data, offset + 8))
            base = struct.unpack_from("<h", data, offset + 16)[0]
            flags = struct.unpack_from("<I", data, offset + 24)[0]
            nodes[(area, index)] = (x, y, z)
            for k in range(flags & 0xF):
                if base < 0 or base + k >= addresses:
                    continue
                target = struct.unpack_from("<HH", data, link_base + (base + k) * 4)
                navi = struct.unpack_from("<H", data, navi_link_base + (base + k) * 2)[0]
                links.append(((area, index), target, (navi >> 10, navi & 0x3FF)))
    segments = {}
    for a, b, navi in links:
        if a not in nodes or b not in nodes or navi not in navigation:
            continue
        width, opposite, same = navigation[navi]
        if opposite and same:
            half = max(opposite, same) * LANE_WIDTH + abs(width) / 2.0
        else:
            half = max(opposite, same, 1) * LANE_WIDTH / 2.0
        key = (min(a, b), max(a, b))
        segments[key] = max(segments.get(key, 0.0), half - margin)
    return np.array([nodes[a] + nodes[b] + (max(reach, 1.0),) for (a, b), reach in sorted(segments.items())],
                    dtype=float)


def link_grid(segments):
    """Cell -> indices of the links passing within their reach of it."""
    grid = {}
    for i, (x0, y0, _z0, x1, y1, _z1, reach) in enumerate(segments):
        lo_x, hi_x = min(x0, x1) - reach, max(x0, x1) + reach
        lo_y, hi_y = min(y0, y1) - reach, max(y0, y1) + reach
        for cx in range(math.floor(lo_x / CELL), math.floor(hi_x / CELL) + 1):
            for cy in range(math.floor(lo_y / CELL), math.floor(hi_y / CELL) + 1):
                grid.setdefault((cx, cy), []).append(i)
    return {cell: np.array(items) for cell, items in grid.items()}


def model_parts(path):
    """A converted model in SA model space (glTF y up -> z up): [(texture name, triangles)] of its
    render meshes (the shadow mesh left out) and [(surface name, triangles)] of its collision mesh."""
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

    def texture(material):
        base = material.get("pbrMetallicRoughness", {}).get("baseColorTexture")
        if base is None:
            return None
        source = gltf["textures"][base["index"]].get("source") if "textures" in gltf else base["index"]
        image = gltf["images"][source] if source is not None else {}
        name = image.get("name") or material.get("name") or ""
        return name.rsplit(".dds", 1)[0].lower() or None

    render = []
    collision = []

    def visit(index, parent):
        node = gltf["nodes"][index]
        name = node.get("name", "").lower()
        if "shadow" in name:
            return
        matrix = parent @ node_matrix(node)
        if "mesh" in node:
            for primitive in gltf["meshes"][node["mesh"]]["primitives"]:
                if primitive.get("mode", 4) not in (4, 5) or "indices" not in primitive:
                    continue
                material = gltf["materials"][primitive["material"]] if "material" in primitive else {}
                surface = material.get("extras", {}).get("gtasa", {}).get("surface")
                key = surface if "collision" in name else texture(material)
                if key is None:
                    continue
                vertices = accessor(primitive["attributes"]["POSITION"], 3).astype(float)
                vertices = (np.c_[vertices, np.ones(len(vertices))] @ matrix.T)[:, :3]
                vertices = np.stack([vertices[:, 0], -vertices[:, 2], vertices[:, 1]], 1)
                indices = accessor(primitive["indices"], 1).astype(np.int64)
                if primitive.get("mode", 4) == 5:
                    count = len(indices) - 2
                    if count <= 0:
                        continue
                    first = np.arange(count)
                    even = first % 2 == 0
                    a = np.where(even, indices[first], indices[first + 1])
                    b = np.where(even, indices[first + 1], indices[first])
                    faces = np.stack([a, b, indices[first + 2]], 1)
                    faces = faces[(faces[:, 0] != faces[:, 1]) & (faces[:, 1] != faces[:, 2]) & (faces[:, 0] != faces[:, 2])]
                else:
                    faces = indices.reshape(-1, 3)
                (collision if "collision" in name else render).append((key, vertices[faces]))
        for child in node.get("children", []):
            visit(child, matrix)

    children = {c for node in gltf["nodes"] for c in node.get("children", [])}
    roots = gltf["scenes"][gltf.get("scene", 0)]["nodes"] if "scenes" in gltf else \
        [i for i in range(len(gltf["nodes"])) if i not in children]
    for root in roots:
        visit(root, np.eye(4))
    return render, collision


def upward(triangles):
    """Area and centroid of the triangles that face up (either winding)."""
    cross = np.cross(triangles[:, 1] - triangles[:, 0], triangles[:, 2] - triangles[:, 0])
    norm = np.linalg.norm(cross, axis=1)
    keep = norm > 1e-9
    up = np.zeros(len(triangles), dtype=bool)
    up[keep] = np.abs(cross[keep, 2] / norm[keep]) >= 0.7
    return 0.5 * norm[up], triangles[up].mean(axis=1)


def paved_under(points, collision, height):
    """Per point (model space): 1 when the collision face straight under or over it (within height)
    is a paved surface, 0 when it is another surface, -1 when there is none."""
    result = np.full(len(points), -1, dtype=np.int8)
    if not collision or not len(points):
        return result
    triangles = np.concatenate([t for _, t in collision])
    paved = np.concatenate([np.full(len(t), surface in PAVED) for surface, t in collision])
    a, b, c = triangles[:, 0], triangles[:, 1], triangles[:, 2]
    v0, v1 = (b - a)[:, :2], (c - a)[:, :2]
    det = v0[:, 0] * v1[:, 1] - v0[:, 1] * v1[:, 0]
    usable = np.abs(det) > 1e-9
    a, b, c, v0, v1, det, paved = a[usable], b[usable], c[usable], v0[usable], v1[usable], det[usable], paved[usable]
    if not len(a):
        return result
    step = max(1, 2_000_000 // len(a))
    for start in range(0, len(points), step):
        p = points[start:start + step]
        d = p[:, None, :2] - a[None, :, :2]
        u = (d[..., 0] * v1[None, :, 1] - d[..., 1] * v1[None, :, 0]) / det[None]
        v = (v0[None, :, 0] * d[..., 1] - v0[None, :, 1] * d[..., 0]) / det[None]
        inside = (u >= -1e-4) & (v >= -1e-4) & (u + v <= 1 + 1e-4)
        z = a[None, :, 2] + u * (b[None, :, 2] - a[None, :, 2]) + v * (c[None, :, 2] - a[None, :, 2])
        gap = np.where(inside, np.abs(z - p[:, None, 2]), np.inf)
        nearest = gap.argmin(axis=1)
        found = gap[np.arange(len(p)), nearest] <= height
        result[start:start + step] = np.where(found, paved[nearest].astype(np.int8), -1)
    return result


def near_links(points, segments, grid, height):
    """Whether each point lies on a carriageway: within a link's reach (horizontal) and height
    (vertical)."""
    result = np.zeros(len(points), dtype=bool)
    cells = np.floor(points[:, :2] / CELL).astype(np.int64)
    order = {}
    for i, cell in enumerate(map(tuple, cells)):
        order.setdefault(cell, []).append(i)
    for cell, items in order.items():
        links = grid.get(cell)
        if links is None:
            continue
        p = points[items]
        s = segments[links]
        a, b, reach = s[:, :3], s[:, 3:6], s[:, 6]
        ab = b[:, :2] - a[:, :2]
        length2 = np.maximum((ab * ab).sum(1), 1e-9)
        ap = p[:, None, :2] - a[None, :, :2]
        t = np.clip((ap * ab[None]).sum(2) / length2[None], 0.0, 1.0)
        closest = a[None, :, :2] + t[..., None] * ab[None]
        distance = np.linalg.norm(p[:, None, :2] - closest, axis=2)
        z = a[None, :, 2] + t * (b[None, :, 2] - a[None, :, 2])
        hit = (distance <= reach[None]) & (np.abs(p[:, None, 2] - z) <= height)
        result[items] = hit.any(axis=1)
    return result


def measure(content, margin, height):
    """Per texture: [upward area, on a carriageway over a paved surface, on a carriageway over
    another surface, on a carriageway over no collision] in square metres."""
    paths = ContentPaths(content)
    segments = path_links(paths, margin)
    grid = link_grid(segments)
    models = ide_models(paths)
    main_ipls, streamed = ipl_files(paths)
    rows, _, _ = placements(paths, main_ipls, streamed)
    cache = {}
    result = {}
    for row in rows:
        model = models.get(row["model_id"])
        if model is None or model["name"].lower().startswith("lod") or (row.get("flags", 0) & 0xFF) != 0:
            continue  # LODs (no collision; their full model counts) and interiors
        glb = f"objects/{Path(model['ide']).stem}/{model['name']}.glb"
        if glb not in cache:
            try:
                render, collision = model_parts(paths.resolve(glb))
            except (KeyError, FileNotFoundError):
                render, collision = [], []
            parts = []
            for tex, triangles in render:
                areas, centres = upward(triangles)
                if len(areas):
                    parts.append((tex, areas, centres, paved_under(centres, collision, height)))
            cache[glb] = parts
        if not cache[glb]:
            continue
        turn = rotation(row["ipl_rotation"])
        origin = np.array(row["position"])
        for tex, areas, centres, paved in cache[glb]:
            hit = near_links(centres @ turn.T + origin, segments, grid, height)
            entry = result.setdefault(tex, [0.0, 0.0, 0.0, 0.0])
            entry[0] += float(areas.sum())
            entry[1] += float(areas[hit & (paved == 1)].sum())
            entry[2] += float(areas[hit & (paved == 0)].sum())
            entry[3] += float(areas[hit & (paved == -1)].sum())
    return len(segments), result


def is_road(entry, args):
    total, paved, unpaved, _unknown = entry
    return total > 0 and paved >= args.min_area and paved / total >= args.share and paved >= unpaved


def write(names, args):
    lines = [
        "// Generated by tools/road_textures.py (bug 341, ADR 0189); do not edit by hand.",
        f"// Road textures: at least {args.share:.2f} of the upward area on a carriageway of a car path link",
        f"// (nodes*.dat, its lanes x 5.4 m less {args.margin:g} m) over a paved collision surface, at least",
        f"// {args.min_area:g} m2 of it, and more of it over a paved surface than over another. Lower case, sorted.",
    ]
    lines += [f'"{name}",' for name in names]
    return "\n".join(lines) + "\n"


def describe(tex, entry, names):
    total, paved, unpaved, unknown = entry
    return (f"{tex:32s} {total:9.0f} m2, on a road: paved {paved:8.0f} ({paved / total:.2f}), other {unpaved:7.0f}, "
            f"no collision {unknown:6.0f}{'  ROAD' if tex in names else ''}")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--content", default=sa_lookup("SA_CONTENT_ROOT"))
    parser.add_argument("--margin", type=float, default=1.0, help="metres taken off the carriageway's half width")
    parser.add_argument("--height", type=float, default=1.5, help="metres above or below the link / the collision")
    parser.add_argument("--share", type=float, default=0.25, help="share of the upward area on a paved road")
    parser.add_argument("--min-area", type=float, default=100.0, help="square metres on a paved road at least")
    parser.add_argument("--cache", help="keep the measurement in this JSON file and reuse it (thresholds only)")
    parser.add_argument("--check", action="store_true", help="compare with the committed table, write nothing")
    parser.add_argument("--report", type=int, default=0, help="print the N textures nearest the threshold")
    parser.add_argument("--texture", action="append", default=[], help="print this texture's numbers")
    args = parser.parse_args()

    key = {"margin": args.margin, "height": args.height}
    cached = None
    if args.cache and Path(args.cache).exists():
        cached = json.loads(Path(args.cache).read_text(encoding="utf-8"))
        if cached.get("key") != key:
            cached = None
    if cached is None:
        links, result = measure(args.content, args.margin, args.height)
        if args.cache:
            Path(args.cache).write_text(json.dumps({"key": key, "links": links, "result": result}), encoding="utf-8")
    else:
        links, result = cached["links"], cached["result"]
    names = sorted(t for t, entry in result.items() if is_road(entry, args))
    print(f"{links} car path links, {len(result)} textures with upward faces, {len(names)} road textures")
    for tex in args.texture:
        entry = result.get(tex.lower())
        print("  " + (describe(tex.lower(), entry, names) if entry else f"{tex.lower()}: no upward faces in the world"))
    if args.report:
        ranked = sorted((t for t, e in result.items() if e[1] >= args.min_area / 4),
                        key=lambda t: abs(result[t][1] / result[t][0] - args.share))
        for tex in ranked[:args.report]:
            print("  " + describe(tex, result[tex], names))
    text = write(names, args)
    if args.check:
        current = OUTPUT.read_text(encoding="utf-8") if OUTPUT.exists() else ""
        if current != text:
            print(f"{OUTPUT.relative_to(ROOT)} differs from the measurement")
            return 1
        print(f"{OUTPUT.relative_to(ROOT)} matches")
        return 0
    OUTPUT.write_text(text, encoding="utf-8", newline="\n")
    print(f"wrote {OUTPUT.relative_to(ROOT)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
