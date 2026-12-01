"""Blends the draw-last world materials whose transparency is the prelight's vertex alpha (bug 92).

RenderWare's D3D9 instancing turns vertex alpha on for a geometry whose prelit colours have an
alpha below 255, whatever the texture; CVisibilityPlugins draws a draw-last atomic in the alpha
list, with the depth write off for an IDE noZBufferWrite model and with alpha test reference 100
otherwise (tools/ue_world_blend_modes.py). The converter marks a glTF material BLEND only for a
texture with alpha, so a draw-last model like WS_floodbeams (the floodlight beams of the San
Fierro construction site: a white DXT1 texture, prelight alpha up to 76) was imported opaque and
drawn as a white sheet. This script finds, in the user's converted content, the draw-last models
with an opaque glTF material on a primitive whose COLOR_0 alpha is below one, and reparents that
material's instance on the model's imported mesh:

    noZBufferWrite      -> /Game/SaMaterials/World/M_GtaWorld_Alpha      (blended, no depth write)
    drawLast otherwise  -> /Game/SaMaterials/World/M_GtaWorld_AlphaTest  (alpha test 100/255)

Models that are not draw-last with such vertex alpha (terrain blends) are listed, not changed:
the exe draws them in the opaque lists with blending on, which no parent here reproduces.

Run in the main checkout through the editor's Python commandlet (it changes Content/); it is
idempotent and reads the content directory without modifying it:
    set SA_CONTENT_ROOT=<converted content> (or ~/.sa-unreal/paths.json, tools/sa_paths.py)
    UnrealEditor-Cmd SaUnreal.uproject -run=pythonscript -script=tools/ue_world_vertex_alpha.py -unattended -nosplash -nullrhi
"""
import json
import os
from pathlib import Path
import struct
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from sa_paths import lookup as sa_lookup  # noqa: E402

ALPHA = "/Game/SaMaterials/World/M_GtaWorld_Alpha"
ALPHA_TEST = "/Game/SaMaterials/World/M_GtaWorld_AlphaTest"
DEFAULT_CONTENT = sa_lookup("SA_CONTENT_ROOT")


def read_glb(path):
    data = path.read_bytes()
    length = struct.unpack_from("<I", data, 12)[0]
    document = json.loads(data[20:20 + length])
    binary_offset = 20 + length + 8
    return document, data, binary_offset


def vertex_alpha_materials(path):
    """(root flags, names of opaque materials drawn with prelight alpha below one)."""
    document, data, offset = read_glb(path)
    flags = []
    for node in document.get("nodes", []):
        gtasa = (node.get("extras") or {}).get("gtasa") or {}
        if gtasa.get("role") == "root":
            flags = gtasa.get("flags", [])
    materials = document.get("materials", [])
    accessors = document.get("accessors", [])
    views = document.get("bufferViews", [])
    found = set()
    for mesh in document.get("meshes", []):
        for primitive in mesh.get("primitives", []):
            index = primitive.get("material")
            colour = primitive.get("attributes", {}).get("COLOR_0")
            if index is None or colour is None or materials[index].get("alphaMode") in ("BLEND", "MASK"):
                continue
            accessor = accessors[colour]
            if accessor["type"] != "VEC4":
                continue
            view = views[accessor["bufferView"]]
            kind = {5121: "B", 5123: "H", 5126: "f"}[accessor["componentType"]]
            size = struct.calcsize("<" + kind)
            stride = view.get("byteStride") or size * 4
            start = offset + view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
            full = {"B": 255, "H": 65535, "f": 1.0}[kind]
            lowest = min(struct.unpack_from("<" + kind, data, start + i * stride + 3 * size)[0]
                         for i in range(accessor["count"]))
            if lowest < full:
                found.add(materials[index].get("name", ""))
    return flags, found


def main():
    content = Path(DEFAULT_CONTENT)
    project = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
    registry = (project / "Content/World/WorldRegistry.txt").read_text(encoding="utf-8").splitlines()
    meshes = {}
    for line in registry:
        fields = line.split("\t")
        if len(fields) == 3:
            meshes[fields[1].split("/")[-1].split(".")[0].lower()] = fields[1]
    glbs = {p.stem.lower(): p for p in (content / "objects").rglob("*.glb")}
    alpha = unreal.EditorAssetLibrary.load_asset(ALPHA)
    tested = unreal.EditorAssetLibrary.load_asset(ALPHA_TEST)
    if alpha is None or tested is None:
        raise RuntimeError("M_GtaWorld_Alpha or M_GtaWorld_AlphaTest is missing (tools/ue_world_blend_modes.py)")
    changed, skipped, listed = [], [], []
    for name, glb in sorted(glbs.items()):
        flags, names = vertex_alpha_materials(glb)
        if not names:
            continue
        if "drawLast" not in flags:
            listed.append(name)
            continue
        mesh_path = meshes.get(name)
        if mesh_path is None:
            skipped.append(name)
            continue
        target = alpha if "noZBufferWrite" in flags else tested
        mesh = unreal.EditorAssetLibrary.load_asset(mesh_path)
        for slot in mesh.get_editor_property("static_materials"):
            slot_name = str(slot.get_editor_property("material_slot_name"))
            instance = slot.get_editor_property("material_interface")
            if slot_name not in names or not isinstance(instance, unreal.MaterialInstanceConstant):
                continue
            parent = instance.get_editor_property("parent")
            if parent is not None and parent.get_path_name().split(".")[0] in (ALPHA, ALPHA_TEST, "/Game/SaMaterials/World/M_GtaWorld_Additive"):
                continue
            unreal.MaterialEditingLibrary.set_material_instance_parent(instance, target)
            unreal.MaterialEditingLibrary.update_material_instance(instance)
            unreal.EditorAssetLibrary.save_loaded_asset(instance, False)
            changed.append(f"{name}:{slot_name}")
    unreal.log(f"vertex alpha: {len(changed)} material instances reparented: {', '.join(changed)}")
    if skipped:
        unreal.log_warning(f"vertex alpha: no imported mesh for {', '.join(skipped)}")
    unreal.log(f"vertex alpha: {len(listed)} models that are not draw-last have prelight alpha (not changed)")


main()
