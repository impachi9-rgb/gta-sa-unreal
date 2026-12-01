"""Turns the timecycle ambient off for world geometry that RenderWare draws unlit (colour survey).

The building pipelines of gta_sa.exe (CCustomBuildingDNPipeline::CustomPipeRenderCB 0x5D6480,
CCustomBuildingPipeline::CustomPipeRenderCB 0x5D77D0) read D3DRS_LIGHTING, which the atomic
pipeline's default lighting callback set before them: lighting is on only for a geometry with
rpGEOMETRYLIGHT. A lit geometry's prelit colour gets the ambient light (Light::SetAmbientColours,
the timecycle ambient) added by fixed-function lighting; an unlit one is drawn with its prelit
colour alone. The converter writes `"lit": false` in a mesh's extras for a geometry without the
flag (995 world models: terrain of the countryside and desert, road pieces, details), but the
world materials added the ambient to every vertex: the countryside at night came out about three
times brighter than the original (colour survey, docs/notes/colour-survey.ru.md), and by day a
little brighter.

This script
  1. gives the four world materials a scalar parameter SaLit (default 1) that multiplies the
     ambient in their shader node: `Prelit.rgb = saturate(Prelit.rgb + Ambient.rgb * Lit);`
  2. sets SaLit = 0 on the material instances of the imported meshes whose glTF meshes are all
     unlit (a material shared by a lit and an unlit mesh of one model is listed, not changed).
The fading copies of the instances (SaWorldStreamer, CopyParameterOverrides) take the parameter
with the others. It is idempotent. Run in the main checkout (it changes Content/):

    set SA_CONTENT_ROOT=<converted content> (or ~/.sa-unreal/paths.json, tools/sa_paths.py)
    UnrealEditor-Cmd SaUnreal.uproject -run=pythonscript -script=tools/ue_world_unlit.py -unattended -nosplash -nullrhi

-SaWorldUnlit=restore (in the script arguments) puts SaLit back to 1 on every instance it set.
"""
import json
import os
from pathlib import Path
import struct
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from sa_paths import lookup as sa_lookup  # noqa: E402

MATERIALS = [
    "/Game/SaMaterials/World/M_GtaWorld",
    "/Game/SaMaterials/World/M_GtaWorld_Alpha",
    "/Game/SaMaterials/World/M_GtaWorld_AlphaTest",
    "/Game/SaMaterials/World/M_GtaWorld_Additive",
]
OLD = "Prelit.rgb = saturate(Prelit.rgb + Ambient.rgb);"
NEW = "Prelit.rgb = saturate(Prelit.rgb + Ambient.rgb * Lit);"
PARAMETER = "SaLit"
DEFAULT_CONTENT = sa_lookup("SA_CONTENT_ROOT")
OUTPUTS = [unreal.MaterialProperty.MP_EMISSIVE_COLOR, unreal.MaterialProperty.MP_OPACITY,
           unreal.MaterialProperty.MP_OPACITY_MASK]


def custom_nodes(material):
    library = unreal.MaterialEditingLibrary
    seen = []
    pending = [library.get_material_property_input_node(material, output) for output in OUTPUTS]
    while pending:
        node = pending.pop()
        if node is None or node in seen:
            continue
        seen.append(node)
        pending.extend(library.get_inputs_for_material_expression(material, node))
    return [node for node in seen if isinstance(node, unreal.MaterialExpressionCustom)]


def update_material(path):
    library = unreal.MaterialEditingLibrary
    material = unreal.EditorAssetLibrary.load_asset(path)
    if material is None:
        unreal.log_warning(f"World unlit: {path} is missing.")
        return
    changed = 0
    for node in custom_nodes(material):
        code = str(node.get_editor_property("code"))
        if NEW in code or OLD not in code:
            continue
        node.set_editor_property("code", code.replace(OLD, NEW))
        inputs = list(node.get_editor_property("inputs"))
        item = unreal.CustomInput()
        item.set_editor_property("input_name", "Lit")
        inputs.append(item)
        node.set_editor_property("inputs", inputs)
        scalar = library.create_material_expression(material, unreal.MaterialExpressionScalarParameter, -900, 1400)
        scalar.set_editor_property("parameter_name", PARAMETER)
        scalar.set_editor_property("default_value", 1.0)
        if not library.connect_material_expressions(scalar, "", node, "Lit"):
            raise RuntimeError(f"Could not connect {PARAMETER} in {path}")
        changed += 1
    if changed:
        library.recompile_material(material)
        unreal.EditorAssetLibrary.save_loaded_asset(material, False)
    unreal.log(f"World unlit: {path}: {changed} shader nodes changed.")


def unlit_materials(path):
    """(material names drawn only by unlit meshes, names drawn by both) of one model."""
    data = path.read_bytes()
    length = struct.unpack_from("<I", data, 12)[0]
    document = json.loads(data[20:20 + length])
    materials = document.get("materials", [])
    lit, unlit = set(), set()
    for mesh in document.get("meshes", []):
        flag = ((mesh.get("extras") or {}).get("gtasa") or {}).get("lit", True)
        for primitive in mesh.get("primitives", []):
            index = primitive.get("material")
            if index is None or "COLOR_0" not in primitive.get("attributes", {}):
                continue
            (lit if flag else unlit).add(materials[index].get("name", ""))
    return unlit - lit, unlit & lit


def main():
    restore = any(arg.lower() == "-saworldunlit=restore" for arg in sys.argv[1:])
    if not restore:
        for path in MATERIALS:
            update_material(path)
    content = Path(DEFAULT_CONTENT)
    project = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
    meshes = {}
    for line in (project / "Content/World/WorldRegistry.txt").read_text(encoding="utf-8").splitlines():
        fields = line.split("\t")
        if len(fields) == 3:
            meshes[fields[1].split("/")[-1].split(".")[0].lower()] = fields[1]
    library = unreal.MaterialEditingLibrary
    changed, mixed, missing = 0, [], []
    value = 1.0 if restore else 0.0
    for glb in sorted((content / "objects").rglob("*.glb")):
        names, both = unlit_materials(glb)
        if both:
            mixed.append(f"{glb.stem}:{','.join(sorted(both))}")
        if not names:
            continue
        mesh_path = meshes.get(glb.stem.lower())
        if mesh_path is None:
            missing.append(glb.stem)
            continue
        mesh = unreal.EditorAssetLibrary.load_asset(mesh_path)
        for slot in mesh.get_editor_property("static_materials"):
            instance = slot.get_editor_property("material_interface")
            if str(slot.get_editor_property("material_slot_name")) not in names or \
                    not isinstance(instance, unreal.MaterialInstanceConstant):
                continue
            current = library.get_material_instance_scalar_parameter_value(instance, PARAMETER)
            if current == value:
                continue
            library.set_material_instance_scalar_parameter_value(instance, PARAMETER, value)
            library.update_material_instance(instance)
            unreal.EditorAssetLibrary.save_loaded_asset(instance, False)
            changed += 1
    unreal.log(f"World unlit: {changed} material instances set to {PARAMETER} = {value}.")
    if mixed:
        unreal.log_warning(f"World unlit: materials shared by lit and unlit meshes (left lit): {'; '.join(mixed)}")
    if missing:
        unreal.log_warning(f"World unlit: {len(missing)} unlit models have no imported mesh: {', '.join(missing[:40])}")


main()
