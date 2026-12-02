"""Draws world geometry without prelight with prelight 0, as RenderWare does (bug 323).

Some world models carry no prelit colours: their DFF geometry has no rpGEOMETRYPRELIT, so the
converted glb has neither COLOR_0 nor _NIGHT_COLOR (CJ's house: the plant bowl Plant_Pot_21, the
books and magazines GB_novels05, the plate and cup GB_platedirty04; 2026-12-02). RenderWare draws
such a geometry with a zero vertex colour: what lights it is the fixed-function light the
pipeline sets (the timecycle ambient, Light::SetAmbientColours; the world shader adds it with
SaLit, tools/ue_world_unlit.py).

The world materials (tools/ue_world_import.py) read the day prelight from the vertex colours and
the night prelight from UV channels 1 and 2, which tools/world_glb.py fills only from a colour
source. Without one the static mesh has no vertex colours (Unreal reads white) and no UV1/UV2 of
ours: the build's generated lightmap UVs land in UV1 and UV2 does not exist. By day such a prop
was drawn full bright; towards night the material blended in the lightmap coordinates as the
night colour: garish magenta and green props (bug 323), with the alpha of the alpha-tested
parents taken from a lightmap coordinate as well. The vehicle glass, also unprelit, already gets
colour (0, 0, 0, 1) and night (0, 0), (0, 1) from the host (SaVehicle.cpp).

This script
  1. gives the world parents and their lit copies (tools/ue_lit_materials.py) a scalar parameter
     SaPrelight (default 1) in their shader node, before the ambient is added:
         Prelit = HasPrelight > 0.5 ? Prelit : float4(0.0, 0.0, 0.0, 1.0);
  2. sets SaPrelight = 0 on the material instances of the imported meshes whose glTF material is
     drawn only by primitives without a colour source (a material shared with prelit primitives
     of the same model is listed, not changed).
The fading copies of the instances (SaWorldStreamer, CopyParameterOverrides) take the parameter
with the others. It is idempotent and reads the content directory without changing it. Run in
the main checkout (it changes Content/):

    tools\\run_content_scripts.ps1 "ue_world_no_prelight.py --audit"
    tools\\run_content_scripts.ps1 ue_world_no_prelight.py

Script arguments (after the script name):
    --dry-run   report what would change, save nothing
    --audit     read only: fail (a LogPython error line) when a world parent lacks the parameter
                or an instance of an unprelit material draws with SaPrelight 1
    --restore   SaPrelight back to 1 on every instance (the parameter stays, default 1)
SA_CONTENT_ROOT (environment or ~/.sa-unreal/paths.json) names the converted content.
"""
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from sa_paths import lookup as sa_lookup  # noqa: E402
from world_glb import read_glb, visible_document  # noqa: E402

ROOT = "/Game/SaMaterials/World"
PARENTS = ("M_GtaWorld", "M_GtaWorld_Alpha", "M_GtaWorld_AlphaTest", "M_GtaWorld_AlphaTestOpaque",
           "M_GtaWorld_Additive")
SUFFIXES = ("", "_Lit", "_Lit_TwoSided")
PARAMETER = "SaPrelight"
INPUT = "HasPrelight"
# The ambient line of WORLD_SHADER, before (ue_world_import.py) and after tools/ue_world_unlit.py.
ANCHOR = "Prelit.rgb = saturate(Prelit.rgb + Ambient.rgb"
LINE = "Prelit = HasPrelight > 0.5 ? Prelit : float4(0.0, 0.0, 0.0, 1.0);\n"
MP = unreal.MaterialProperty
OUTPUTS = (MP.MP_EMISSIVE_COLOR, MP.MP_BASE_COLOR, MP.MP_OPACITY, MP.MP_OPACITY_MASK)


def lib():
    return unreal.MaterialEditingLibrary


def prelight_nodes(material):
    """The world shader nodes (Custom, with the ambient line) feeding the material's outputs."""
    seen = []
    pending = [lib().get_material_property_input_node(material, output) for output in OUTPUTS]
    while pending:
        node = pending.pop()
        if node is None or node in seen:
            continue
        seen.append(node)
        pending.extend(lib().get_inputs_for_material_expression(material, node))
    return [node for node in seen if isinstance(node, unreal.MaterialExpressionCustom) and
            ANCHOR in str(node.get_editor_property("code"))]


def patch_material(material, path, dry):
    """'' when the material already reads the parameter, else what was (or would be) changed."""
    nodes = prelight_nodes(material)
    if not nodes:
        return f"{path}: no world shader node (no ambient line), skipped"
    todo = [node for node in nodes if INPUT not in str(node.get_editor_property("code"))]
    if not todo:
        return ""
    if dry:
        return f"{path}: {len(todo)} shader node(s) would read {PARAMETER} (dry run)"
    for node in todo:
        code = str(node.get_editor_property("code"))
        at = code.index(ANCHOR)
        node.set_editor_property("code", code[:at] + LINE + code[at:])
        inputs = list(node.get_editor_property("inputs"))
        item = unreal.CustomInput()
        item.set_editor_property("input_name", INPUT)
        inputs.append(item)
        node.set_editor_property("inputs", inputs)
        x = node.get_editor_property("material_expression_editor_x")
        y = node.get_editor_property("material_expression_editor_y")
        scalar = lib().create_material_expression(material, unreal.MaterialExpressionScalarParameter, x - 500, y + 1400)
        scalar.set_editor_property("parameter_name", PARAMETER)
        scalar.set_editor_property("default_value", 1.0)
        if not lib().connect_material_expressions(scalar, "", node, INPUT):
            raise RuntimeError(f"{path}: could not connect {PARAMETER}")
    lib().recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material, False)
    return f"{path}: {len(todo)} shader node(s) read {PARAMETER}"


def materials_without_prelight(path):
    """(material names drawn only by visible primitives without a colour source, names drawn by both).

    Only the primitives the world import keeps count (world_glb.visible_document): the collision,
    breakable and damaged meshes of a glb have no colours and are not imported.
    """
    document, _ = read_glb(path)
    try:
        visible, _, render_nodes = visible_document(document)
    except ValueError:
        return set(), set()
    materials = visible.get("materials", [])
    nodes = visible.get("nodes", [])
    with_colour, without = set(), set()
    for mesh_index in sorted({nodes[index]["mesh"] for index in render_nodes}):
        for primitive in visible["meshes"][mesh_index].get("primitives", []):
            index = primitive.get("material")
            if index is None or index >= len(materials):
                continue
            attributes = primitive.get("attributes", {})
            has = "COLOR_0" in attributes or "_NIGHT_COLOR" in attributes
            (with_colour if has else without).add(materials[index].get("name", ""))
    return without - with_colour, without & with_colour


def registry_meshes():
    project = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
    meshes = {}
    for line in (project / "Content/World/WorldRegistry.txt").read_text(encoding="utf-8").splitlines():
        fields = line.split("\t")
        if len(fields) == 3:
            meshes[fields[1].split("/")[-1].split(".")[0].lower()] = fields[1]
    return meshes


def main():
    args = [arg.lower() for arg in sys.argv[1:]]
    audit = "--audit" in args
    dry = audit or "--dry-run" in args
    restore = "--restore" in args
    problems = []

    patched = 0
    for parent in PARENTS:
        for suffix in SUFFIXES:
            path = f"{ROOT}/{parent}{suffix}"
            if not unreal.EditorAssetLibrary.does_asset_exist(path):
                continue
            line = patch_material(unreal.EditorAssetLibrary.load_asset(path), path, dry)
            if not line:
                continue
            if "skipped" in line:
                unreal.log_warning(f"World no prelight: {line}")
                continue
            patched += 1
            if audit:
                problems.append(f"{path} does not read {PARAMETER}")
            else:
                unreal.log(f"World no prelight: {line}")

    value = 1.0 if restore else 0.0
    content = Path(sa_lookup("SA_CONTENT_ROOT"))
    meshes = registry_meshes()
    changed, models, mixed, missing = 0, 0, [], []
    for glb in sorted((content / "objects").rglob("*.glb")):
        names, both = materials_without_prelight(glb)
        if both:
            mixed.append(f"{glb.stem}:{','.join(sorted(both))}")
        if not names:
            continue
        mesh_path = meshes.get(glb.stem.lower())
        if mesh_path is None:
            missing.append(glb.stem)
            continue
        models += 1
        mesh = unreal.EditorAssetLibrary.load_asset(mesh_path)
        if mesh is None:
            missing.append(glb.stem)
            continue
        for slot in mesh.get_editor_property("static_materials"):
            instance = slot.get_editor_property("material_interface")
            if str(slot.get_editor_property("material_slot_name")) not in names or \
                    not isinstance(instance, unreal.MaterialInstanceConstant):
                continue
            # A parent without the parameter (not patched yet) reads 0 here: compare overrides.
            overridden = [item for item in instance.get_editor_property("scalar_parameter_values")
                          if str(item.parameter_info.name) == PARAMETER]
            current = overridden[0].parameter_value if overridden else 1.0
            if current == value:
                continue
            changed += 1
            if audit:
                if len(problems) < 40:
                    problems.append(f"{glb.stem}/{slot.get_editor_property('material_slot_name')}: "
                                    f"{instance.get_path_name()} draws {PARAMETER} = {current}")
                continue
            if dry:
                continue
            lib().set_material_instance_scalar_parameter_value(instance, PARAMETER, value)
            lib().update_material_instance(instance)
            unreal.EditorAssetLibrary.save_loaded_asset(instance, False)

    verb = "would be set" if dry else "set"
    unreal.log(f"World no prelight: {models} models without prelight; {changed} material instance(s) "
               f"{verb} to {PARAMETER} = {value}; {patched} material(s) {'to patch' if dry else 'patched'}")
    if mixed:
        unreal.log_warning(f"World no prelight: materials shared by prelit and unprelit primitives (left as they "
                           f"are): {'; '.join(mixed[:40])}")
    if missing:
        unreal.log_warning(f"World no prelight: {len(missing)} unprelit models have no imported mesh: "
                           f"{', '.join(missing[:40])}")
    if audit:
        if problems:
            for problem in problems:
                unreal.log_error(f"World no prelight audit: {problem}")
            unreal.log_error(f"World no prelight audit: FAILED ({patched} material(s), {changed} instance(s); "
                             f"run tools/ue_world_no_prelight.py)")
        else:
            unreal.log("World no prelight audit: passed")


main()
