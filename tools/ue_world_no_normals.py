"""The Modern sun lights world geometry without normals as a level surface (bug 349).

docs/notes/sun-light.ru.md, "Геометрия без нормалей". Most world models carry no normals: their DFF
geometry has no rpGEOMETRYNORMALS, so the converted glb has no NORMAL attribute (13 319 of the 14 081
object glbs of the 1.0 US content, 2026-12-06; terrain, roads, buildings). Unreal's glTF importer
then follows the glTF rule and makes flat normals, one per triangle (GLTFMeshFactory.cpp,
GenerateFlatNormals). The executable never lights a building by a direction: CEntity::SetupLighting
(0x553DC0) turns the directional light on only for entities with bLightObject (objects), a
building is drawn with its prelight and the timecycle ambient only. Under the Modern sun (ADR 0155)
the lit copies of the world parents put C x k on BaseColor and Unreal's Lambert term multiplies it
by N.L of those flat normals: every triangle of a hill got its own brightness (hard facets on
fields and slopes, the original's are smooth).

This script
  1. gives the world parents and their lit copies (tools/ue_lit_materials.py) a scalar parameter
     SaNormals (default 1) as an input of their world shader node (unused there: it only keeps the
     parameter in the unlit parents, so that their instances can override it);
  2. wires the Normal of the lit copies of M_GtaWorld, M_GtaWorld_AlphaTest and
     M_GtaWorld_AlphaTestOpaque (ue_lit_materials.py does the same when it makes them again):
         Normal = lerp(TransformVector(World -> Tangent, (0, 0, 1)), (0, 0, 1), SaNormals)
     SaNormals 1 keeps the vertex normal; 0 makes the surface face up, so N.L is the same for every
     triangle and the host's light (normalised to a level surface) gives C in full light and
     C x (1 - k x shadow) in shadow: the sun only casts shadows on such geometry, as the
     executable gives it no direction at all;
  3. sets SaNormals = 0 on the material instances of the imported meshes whose glTF material is
     drawn only by primitives without NORMAL (a material shared with primitives with normals of
     the same model is listed, not changed).
The fading copies of the instances (SaWorldStreamer, CopyParameterOverrides) and the host's lit
copies (SaSunLight, CopyParameters) take the parameter with the others. Nothing changes with the
sun off: the unlit parents ignore it. It is idempotent and reads the content directory without
changing it. Run in the main checkout (it changes Content/), before tools/ue_lit_materials.py in
setup_content.ps1's order; on a Content/ that already has the lit copies it patches them too:

    tools\\run_content_scripts.ps1 "ue_world_no_normals.py --dry-run"
    tools\\run_content_scripts.ps1 ue_world_no_normals.py

Script arguments (after the script name):
    --dry-run   report what would change, save nothing
    --audit     read only: fail (a LogPython error line) when a world material lacks the parameter
                or the Normal, or an instance of a material without normals draws with SaNormals 1
    --restore   SaNormals back to 1 on every instance (the parameter and the Normal stay, default 1)
    --only=a,b  only these models (glb names, case ignored), for a trial on a few models
SA_CONTENT_ROOT (environment or ~/.sa-unreal/paths.json) names the converted content.
"""
from pathlib import Path
import sys
import time

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from sa_paths import lookup as sa_lookup  # noqa: E402
from world_glb import read_glb, visible_document  # noqa: E402

ROOT = "/Game/SaMaterials/World"
PARENTS = ("M_GtaWorld", "M_GtaWorld_Alpha", "M_GtaWorld_AlphaTest", "M_GtaWorld_AlphaTestOpaque",
           "M_GtaWorld_Additive")
SUFFIXES = ("", "_Lit", "_Lit_TwoSided")
# The lit copies whose Normal is wired (ue_lit_materials.py: LIT world parents).
LIT_WORLD = ("M_GtaWorld", "M_GtaWorld_AlphaTest", "M_GtaWorld_AlphaTestOpaque")
PARAMETER = "SaNormals"
INPUT = "HasNormals"
# The ambient line of WORLD_SHADER (ue_world_import.py, tools/ue_world_unlit.py).
ANCHOR = "Prelit.rgb = saturate(Prelit.rgb + Ambient.rgb"
MP = unreal.MaterialProperty
OUTPUTS = (MP.MP_EMISSIVE_COLOR, MP.MP_BASE_COLOR, MP.MP_OPACITY, MP.MP_OPACITY_MASK)


def lib():
    return unreal.MaterialEditingLibrary


def reachable(material):
    seen = []
    pending = [lib().get_material_property_input_node(material, output) for output in OUTPUTS]
    while pending:
        node = pending.pop()
        if node is None or node in seen:
            continue
        seen.append(node)
        pending.extend(lib().get_inputs_for_material_expression(material, node))
    return seen


def shader_nodes(material):
    return [node for node in reachable(material) if isinstance(node, unreal.MaterialExpressionCustom) and
            ANCHOR in str(node.get_editor_property("code"))]


def has_input(node):
    return any(str(item.get_editor_property("input_name")) == INPUT for item in node.get_editor_property("inputs"))


def wire_normal(material):
    """Normal = lerp(world up in tangent space, (0, 0, 1), SaNormals); ue_lit_materials.py has a copy."""
    nodes = shader_nodes(material)
    x = nodes[0].get_editor_property("material_expression_editor_x") if nodes else 0
    y = (nodes[0].get_editor_property("material_expression_editor_y") if nodes else 0) + 1800
    scalar = lib().create_material_expression(material, unreal.MaterialExpressionScalarParameter, x, y)
    scalar.set_editor_property("parameter_name", PARAMETER)
    scalar.set_editor_property("default_value", 1.0)
    up = lib().create_material_expression(material, unreal.MaterialExpressionConstant3Vector, x, y + 150)
    up.set_editor_property("constant", unreal.LinearColor(0.0, 0.0, 1.0, 0.0))
    to_tangent = lib().create_material_expression(material, unreal.MaterialExpressionTransform, x + 250, y + 150)
    to_tangent.set_editor_property("transform_source_type",
                                   unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD)
    to_tangent.set_editor_property("transform_type", unreal.MaterialVectorCoordTransform.TRANSFORM_TANGENT)
    vertex = lib().create_material_expression(material, unreal.MaterialExpressionConstant3Vector, x + 250, y + 300)
    vertex.set_editor_property("constant", unreal.LinearColor(0.0, 0.0, 1.0, 0.0))
    blend = lib().create_material_expression(material, unreal.MaterialExpressionLinearInterpolate, x + 500, y + 150)
    if not lib().connect_material_expressions(up, "", to_tangent, ""):
        raise RuntimeError(f"{material.get_path_name()}: could not connect the up vector")
    for source, pin in ((to_tangent, "A"), (vertex, "B"), (scalar, "Alpha")):
        if not lib().connect_material_expressions(source, "", blend, pin):
            raise RuntimeError(f"{material.get_path_name()}: could not connect the normal's {pin}")
    if not lib().connect_material_property(blend, "", MP.MP_NORMAL):
        raise RuntimeError(f"{material.get_path_name()}: could not connect Normal")
    material.set_editor_property("tangent_space_normal", True)


def patch_material(material, path, lit, dry):
    """'' when nothing is missing, else what was (or would be) changed."""
    nodes = shader_nodes(material)
    if not nodes:
        return f"{path}: no world shader node (no ambient line), skipped"
    todo = [node for node in nodes if not has_input(node)]
    wire = lit and lib().get_material_property_input_node(material, MP.MP_NORMAL) is None
    if not todo and not wire:
        return ""
    what = f"{len(todo)} shader node(s) read {PARAMETER}" + (", Normal wired" if wire else "")
    if dry:
        return f"{path}: {what} (dry run)"
    for node in todo:
        inputs = list(node.get_editor_property("inputs"))
        item = unreal.CustomInput()
        item.set_editor_property("input_name", INPUT)
        inputs.append(item)
        node.set_editor_property("inputs", inputs)
        x = node.get_editor_property("material_expression_editor_x")
        y = node.get_editor_property("material_expression_editor_y")
        scalar = lib().create_material_expression(material, unreal.MaterialExpressionScalarParameter, x - 500, y + 1550)
        scalar.set_editor_property("parameter_name", PARAMETER)
        scalar.set_editor_property("default_value", 1.0)
        if not lib().connect_material_expressions(scalar, "", node, INPUT):
            raise RuntimeError(f"{path}: could not connect {PARAMETER}")
    if wire:
        wire_normal(material)
    errors = lib().recompile_material(material)
    if errors:
        raise RuntimeError(f"{path}: {errors}")
    unreal.EditorAssetLibrary.save_loaded_asset(material, False)
    return f"{path}: {what}"


def materials_without_normals(path):
    """(material names drawn only by visible primitives without NORMAL, names drawn by both)."""
    document, _ = read_glb(path)
    try:
        visible, _, render_nodes = visible_document(document)
    except ValueError:
        return set(), set()
    materials = visible.get("materials", [])
    nodes = visible.get("nodes", [])
    with_normals, without = set(), set()
    for mesh_index in sorted({nodes[index]["mesh"] for index in render_nodes}):
        for primitive in visible["meshes"][mesh_index].get("primitives", []):
            index = primitive.get("material")
            if index is None or index >= len(materials):
                continue
            has = "NORMAL" in primitive.get("attributes", {})
            (with_normals if has else without).add(materials[index].get("name", ""))
    return without - with_normals, without & with_normals


def registry_meshes():
    project = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
    meshes = {}
    for line in (project / "Content/World/WorldRegistry.txt").read_text(encoding="utf-8").splitlines():
        fields = line.split("\t")
        if len(fields) == 3:
            meshes[fields[1].split("/")[-1].split(".")[0].lower()] = fields[1]
    return meshes


def main():
    started = time.time()
    raw = sys.argv[1:]
    args = [arg.lower() for arg in raw]
    audit = "--audit" in args
    dry = audit or "--dry-run" in args
    restore = "--restore" in args
    only = set()
    for arg in args:
        if arg.startswith("--only="):
            only = {name.strip() for name in arg[len("--only="):].split(",") if name.strip()}
    problems = []

    patched = 0
    for parent in PARENTS:
        for suffix in SUFFIXES:
            path = f"{ROOT}/{parent}{suffix}"
            if not unreal.EditorAssetLibrary.does_asset_exist(path):
                continue
            lit = suffix != "" and parent in LIT_WORLD
            line = patch_material(unreal.EditorAssetLibrary.load_asset(path), path, lit, dry)
            if not line:
                continue
            if "skipped" in line:
                unreal.log_warning(f"World no normals: {line}")
                continue
            patched += 1
            if audit:
                problems.append(line)
            else:
                unreal.log(f"World no normals: {line}")

    value = 1.0 if restore else 0.0
    content = Path(sa_lookup("SA_CONTENT_ROOT"))
    meshes = registry_meshes()
    changed, models, mixed, missing = 0, 0, [], []
    for glb in sorted((content / "objects").rglob("*.glb")):
        if only and glb.stem.lower() not in only:
            continue
        names, both = materials_without_normals(glb)
        if both:
            mixed.append(f"{glb.stem}:{','.join(sorted(both))}")
        if not names:
            continue
        mesh_path = meshes.get(glb.stem.lower())
        if mesh_path is None:
            missing.append(glb.stem)
            continue
        mesh = unreal.EditorAssetLibrary.load_asset(mesh_path)
        if mesh is None:
            missing.append(glb.stem)
            continue
        models += 1
        for slot in mesh.get_editor_property("static_materials"):
            instance = slot.get_editor_property("material_interface")
            if str(slot.get_editor_property("material_slot_name")) not in names or \
                    not isinstance(instance, unreal.MaterialInstanceConstant):
                continue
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
    unreal.log(f"World no normals: {models} models without normals; {changed} material instance(s) "
               f"{verb} to {PARAMETER} = {value}; {patched} material(s) {'to patch' if dry else 'patched'}; "
               f"{time.time() - started:.0f} s")
    if mixed:
        unreal.log_warning(f"World no normals: {len(mixed)} models share a material between primitives with and "
                           f"without normals (left as they are): {'; '.join(mixed[:40])}")
    if missing:
        unreal.log_warning(f"World no normals: {len(missing)} models without normals have no imported mesh: "
                           f"{', '.join(missing[:40])}")
    if audit:
        if problems:
            for problem in problems:
                unreal.log_error(f"World no normals audit: {problem}")
            unreal.log_error(f"World no normals audit: FAILED ({patched} material(s), {changed} instance(s); "
                             f"run tools/ue_world_no_normals.py)")
        else:
            unreal.log("World no normals audit: passed")


main()
