"""Lists the world models whose opaque glTF materials are drawn with prelight (vertex) alpha below one.

CCustomBuildingDNPipeline::CustomPipeRenderCB (0x5D6480) and CCustomBuildingPipeline turn alpha
blending on per mesh with RwD3D9RenderStateVertexAlphaEnable(instance->vertexAlpha || material
alpha != 255), whatever list the entity is drawn in; CRenderer::RenderRoads (0x553A10) draws the
road models first with FOGENABLE, VERTEXALPHAENABLE and back-face culling. The converter marks a
glTF material BLEND only for a texture with alpha, so such a mesh is imported opaque. Read-only:
reads the converted content, writes a CSV (bug 150, docs/notes/dawn-colours.ru.md).

    python tools/world_vertex_alpha_report.py --csv build/vertex-alpha.csv
    python tools/world_vertex_alpha_report.py --roads-only

Per primitive: the share of vertices with alpha below 255 and the lowest alpha (bytes). A model is
a road when its glTF root extras carry the "road" flag (the model-info flag RenderRoads tests).
"""
from __future__ import annotations

import argparse
import csv
import json
from pathlib import Path
import struct
from sa_paths import lookup as sa_lookup  # noqa: E402

DEFAULT_CONTENT = sa_lookup("SA_CONTENT_ROOT")


def read_glb(path: Path):
    data = path.read_bytes()
    length = struct.unpack_from("<I", data, 12)[0]
    return json.loads(data[20:20 + length]), data, 20 + length + 8


def read_accessor(document, data, offset, accessor_index, component):
    """Component `component` of every element (scalars: component 0)."""
    accessor = document["accessors"][accessor_index]
    width = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[accessor["type"]]
    view = document["bufferViews"][accessor["bufferView"]]
    kind = {5121: "B", 5123: "H", 5125: "I", 5126: "f"}[accessor["componentType"]]
    size = struct.calcsize("<" + kind)
    stride = view.get("byteStride") or size * width
    start = offset + view.get("byteOffset", 0) + accessor.get("byteOffset", 0) + component * size
    return [struct.unpack_from("<" + kind, data, start + i * stride)[0] for i in range(accessor["count"])]


def alpha_bytes(document, data, offset, primitive):
    """Prelight alpha (0..255) of the vertices the primitive's triangles use."""
    colour = primitive["attributes"]["COLOR_0"]
    accessor = document["accessors"][colour]
    if accessor["type"] != "VEC4":
        return []
    scale = {5121: 1.0, 5123: 255.0 / 65535.0, 5126: 255.0}[accessor["componentType"]]
    alphas = read_accessor(document, data, offset, colour, 3)
    used = range(len(alphas))
    if "indices" in primitive:
        used = sorted(set(read_accessor(document, data, offset, primitive["indices"], 0)))
    return [round(alphas[i] * scale) for i in used]


def scan(path: Path):
    document, data, offset = read_glb(path)
    flags = []
    for node in document.get("nodes", []):
        gtasa = (node.get("extras") or {}).get("gtasa") or {}
        if gtasa.get("role") == "root":
            flags = gtasa.get("flags", [])
    materials = document.get("materials", [])
    rows = []
    for mesh in document.get("meshes", []):
        for primitive in mesh.get("primitives", []):
            index = primitive.get("material")
            colour = primitive.get("attributes", {}).get("COLOR_0")
            if index is None or colour is None:
                continue
            material = materials[index]
            if material.get("name", "").startswith("collision"):
                continue
            mode = material.get("alphaMode", "OPAQUE")
            alphas = alpha_bytes(document, data, offset, primitive)
            low = [a for a in alphas if a < 255]
            if low:
                rows.append((material.get("name", ""), mode, len(alphas), len(low), min(low)))
    return flags, rows


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--content", default=DEFAULT_CONTENT)
    ap.add_argument("--csv", default="")
    ap.add_argument("--roads-only", action="store_true")
    args = ap.parse_args()
    out = []
    models = set()
    roads = set()
    for glb in sorted(Path(args.content, "objects").rglob("*.glb")):
        flags, rows = scan(glb)
        road = "road" in flags
        for name, mode, count, low, lowest in rows:
            if mode != "OPAQUE" or (args.roads_only and not road):
                continue
            out.append([glb.parent.name, glb.stem, "road" if road else "", " ".join(flags), name, count, low, lowest])
            models.add(glb.stem)
            if road:
                roads.add(glb.stem)
    print(f"{len(out)} opaque primitives with vertex alpha below 255 in {len(models)} models "
          f"({len(roads)} of them roads)")
    for row in sorted(out, key=lambda r: -r[6])[:25]:
        print("  " + "  ".join(str(v) for v in row))
    if args.csv:
        Path(args.csv).parent.mkdir(parents=True, exist_ok=True)
        with open(args.csv, "w", newline="", encoding="utf-8") as f:
            w = csv.writer(f)
            w.writerow(["folder", "model", "road", "flags", "material", "vertices", "below255", "lowest"])
            w.writerows(out)


if __name__ == "__main__":
    main()
