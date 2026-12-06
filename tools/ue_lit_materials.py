"""Makes the lit copies of the world, ped and car materials for the Modern sun (ADR 0155).

docs/notes/sun-light.ru.md, Source/SaUnreal/Private/SaSunLight.h. The port's materials are unlit:
the executable's colour C (texture x prelight or the CPU/vertex-shader light, then the fog, in the
game's display bytes) goes to Emissive. A directional light changes nothing on them. This script
adds, next to each unlit parent and without touching it, two copies that the host swaps in while
the option is on:

    <parent>_Lit           MSM_DEFAULT_LIT, one-sided
    <parent>_Lit_TwoSided  the same, two-sided (world instances override two-sidedness,
                           ue_world_import.py; a dynamic instance cannot, so the host picks the
                           copy by the instance's sidedness)

In a lit copy the colour is split by the share k of MPC_GtaSun.SunShare (the host sets it; its
default 0 leaves the copy drawing C alone):

    Emissive  = C x (1 - k)
    BaseColor = C x k          Specular 0, Roughness 1, Metallic 0

so a surface in full light (the host normalises the light to a level surface) draws C, and one in
shadow C x (1 - k x shadow amount). In the copies' shadow pass the far-clip test of their opacity
(the Custom nodes with a Depth input under Opacity Mask / Opacity) takes depth 0: there PixelDepth
is the light's depth, and fog-limited far clips (100 m in the rain) would cut the casters. The same
depth goes to them in ray tracing (Ray Tracing Quality Switch; the ray-traced sun shadows of ADR
0180 run the copies' any-hit shaders with the hit's camera depth).

Ray-traced reflections (ADR 0184, docs/notes/ray-tracing.ru.md stage 2, SaReflections.h) need a
Specular and a Roughness on the copies; with the option off both keep the values above (no
reflection; nothing else changes, the sun has no specular):

    world copies   Specular  = ReflectRoad x WetRoadSurface.r
                   Roughness = lerp(1, WetRoadSurface.g, ReflectRoad)
                   (ReflectRoad: a scalar parameter, default 0, the host sets 1 on the copies of road
                   textures; WetRoadSurface: MPC_GtaSun, the host's sa::reflections::WetRoadSurface,
                   (0, 1) while the reflections do not run)
    car copies     Specular  = ReflectionSurface.r x Reflections
                   Roughness = lerp(1, ReflectionSurface.g, Reflections)
                   the env map's strengths (EnvParams.xy into the pixel stage) times
                   (1 - ReflectionSurface.b x Reflections): a reflecting material leaves out its own
                   env map (ReflectionSurface: a vector parameter, default (0, 1, 0), the host's
                   sa::reflections::CarSurface; Reflections: MPC_GtaSun, 1 while they run)

Plain nodes plus one Custom node with scalar arithmetic only (HLSL 2021-safe, bug 338).

LIT parents get the split. SHADOW_ONLY parents (the blended world material) stay unlit in their
copy and only cast, as masked by their opacity: forward translucency takes no dynamic shadows, but
tree leaves drawn blended should still cast. M_GtaWorld_Additive, the sky, FX, water, the blended
ped and car materials and the ped shadow materials get no copy (the ped shadows are off with the
option; nothing to light).

Run in the main checkout (it adds assets to Content/; it never changes the unlit parents):

    tools\\run_content_scripts.ps1 ue_lit_materials.py

Script arguments (after the script name):
    --dry-run           load and report what would be made, save nothing (needs no write access)
    --scan-instances    with --dry-run: also count the material instances under /Game per parent
                        and sidedness, and the ones whose blend mode or clip value override the
                        parent (the host keeps those unlit); loads every instance, slow
    --remove            delete the copies and MPC_GtaSun (switch back; the host then logs that
                        they are not cooked and draws everything unlit)
It is idempotent: an existing copy is deleted and made again from the current parent.
"""
import sys

import unreal

WORLD = "/Game/SaMaterials/World"
PEDS = "/Game/SaMaterials/Peds"
COLLECTION = "/Game/SaMaterials/MPC_GtaSun"
SHARE = "SunShare"
REFLECTIONS = "Reflections"        # MPC_GtaSun scalar: 1 while ray-traced reflections run (ADR 0184)
WET_ROADS = "WetRoadSurface"       # MPC_GtaSun vector: (specular, roughness) of a wet road
ROAD = "ReflectRoad"               # world copies' scalar: the host sets 1 on road textures
CAR_SURFACE = "ReflectionSurface"  # car copies' vector: (specular, roughness, replaces the env map)
# The pixel stage of M_GtaCarVertex (tools/ue_car_vertex_material.py): its env strengths, gated.
ENV_GATE_SHADER = ("return float4(Params.x * (1.0 - Replace * On), Params.y * (1.0 - Replace * On), "
                   "Params.z, Params.w);")
LIT = [
    f"{WORLD}/M_GtaWorld",
    f"{WORLD}/M_GtaWorld_AlphaTest",
    f"{WORLD}/M_GtaWorld_AlphaTestOpaque",
    f"{PEDS}/M_GtaPed",
    f"{PEDS}/M_GtaPedVertex",
    f"{PEDS}/M_GtaPedVertex_AlphaTest",
    f"{PEDS}/M_GtaCarVertex",
    f"{PEDS}/M_GtaCarVertex_AlphaTest",
]
SHADOW_ONLY = [
    f"{WORLD}/M_GtaWorld_Alpha",
]
WORLD_REFLECTS = {f"{WORLD}/M_GtaWorld", f"{WORLD}/M_GtaWorld_AlphaTest", f"{WORLD}/M_GtaWorld_AlphaTestOpaque"}
NORMALS = "SaNormals"               # world parents' scalar: 0 on geometry without normals (bug 349)
CAR_REFLECTS = {f"{PEDS}/M_GtaCarVertex", f"{PEDS}/M_GtaCarVertex_AlphaTest"}
SUFFIXES = (("_Lit", False), ("_Lit_TwoSided", True))
MP = unreal.MaterialProperty


def lib():
    return unreal.MaterialEditingLibrary


def connect(source, output, target, target_input):
    if not lib().connect_material_expressions(source, output, target, target_input):
        raise RuntimeError(f"could not connect {source.get_name()}.{output} to {target.get_name()}.{target_input}")


def subgraph(material, prop):
    """Every expression feeding a material property."""
    seen = []
    pending = [lib().get_material_property_input_node(material, prop)]
    while pending:
        node = pending.pop()
        if node is None or node in seen:
            continue
        seen.append(node)
        pending.extend(lib().get_inputs_for_material_expression(material, node))
    return seen


def depth_clips(material):
    """(custom node, index of its Depth input, node feeding it) under the opacity of a material."""
    found = []
    for prop in (MP.MP_OPACITY_MASK, MP.MP_OPACITY):
        for node in subgraph(material, prop):
            if not isinstance(node, unreal.MaterialExpressionCustom):
                continue
            names = [str(item.get_editor_property("input_name")) for item in node.get_editor_property("inputs")]
            if "Depth" not in names:
                continue
            index = names.index("Depth")
            sources = lib().get_inputs_for_material_expression(material, node)
            source = sources[index] if index < len(sources) else None
            if all(entry[0] is not node for entry in found):
                found.append((node, index, source))
    return found


def describe(path):
    if not unreal.EditorAssetLibrary.does_asset_exist(path):
        return None, f"{path}: missing (made by another tools/ue_*.py; nothing to copy)"
    material = unreal.EditorAssetLibrary.load_asset(path)
    if material is None:
        return None, f"{path}: missing"
    emissive = lib().get_material_property_input_node(material, MP.MP_EMISSIVE_COLOR)
    output = lib().get_material_property_input_node_output_name(material, MP.MP_EMISSIVE_COLOR)
    clips = depth_clips(material)
    text = (f"{path}: shading {material.get_editor_property('shading_model')}, blend {material.get_editor_property('blend_mode')}, "
            f"two-sided {material.get_editor_property('two_sided')}, emissive from "
            f"{emissive.get_class().get_name() if emissive else None} '{output}', "
            f"{len(clips)} far-clip Custom node(s) under the opacity "
            f"({', '.join((s.get_class().get_name() if s else 'nothing') for _, _, s in clips)})")
    return material, text


def connect_named(source, target, names):
    """Connects to the first of the input names the editor accepts (a pin's display name may differ
    from its property name: RayTraced is shown as "Ray Traced")."""
    for name in names:
        if lib().connect_material_expressions(source, "", target, name):
            return
    raise RuntimeError(f"could not connect {source.get_name()} to {target.get_name()} ({' / '.join(names)})")


def shadow_pass_depth(material, clips):
    """Feeds 0 to the Depth of each far-clip node in the shadow pass (Shadow Pass Switch) and in ray
    tracing (Ray Tracing Quality Switch, ADR 0180): a ray-traced shadow runs the copy's any-hit
    shader with the hit's camera depth (RayTracingMaterialHitShaders.usf), so without it a caster
    behind the fog-limited far clip would cut itself out of the shadow, as in the shadow pass."""
    for node, index, source in clips:
        if source is None:
            continue
        x = node.get_editor_property("material_expression_editor_x")
        y = node.get_editor_property("material_expression_editor_y")
        switch = lib().create_material_expression(material, unreal.MaterialExpressionShadowReplace, x - 450, y + 150)
        zero = lib().create_material_expression(material, unreal.MaterialExpressionConstant, x - 650, y + 250)
        zero.set_editor_property("r", 0.0)
        connect(source, "", switch, "Default")
        connect(zero, "", switch, "Shadow")
        traced = lib().create_material_expression(material, unreal.MaterialExpressionRayTracingQualitySwitch, x - 250, y + 150)
        connect_named(switch, traced, ("Normal",))
        connect_named(zero, traced, ("RayTraced", "Ray Traced"))
        connect(traced, "", node, "Depth")


def mask(material, source, output, channel, x, y):
    node = lib().create_material_expression(material, unreal.MaterialExpressionComponentMask, x, y)
    for name in ("r", "g", "b", "a"):
        node.set_editor_property(name, name == channel)
    connect(source, output, node, "")
    return node


def collection_parameter(material, name, x, y):
    node = lib().create_material_expression(material, unreal.MaterialExpressionCollectionParameter, x, y)
    node.set_editor_property("collection", unreal.EditorAssetLibrary.load_asset(COLLECTION))
    node.set_editor_property("parameter_name", name)
    return node


def gated_surface(material, gate, surface, surface_output, x, y):
    """Specular = surface.r x gate, Roughness = lerp(1, surface.g, gate)."""
    specular = lib().create_material_expression(material, unreal.MaterialExpressionMultiply, x + 400, y)
    connect(mask(material, surface, surface_output, "r", x + 200, y), "", specular, "A")
    connect(gate, "", specular, "B")
    one = lib().create_material_expression(material, unreal.MaterialExpressionConstant, x + 200, y + 200)
    one.set_editor_property("r", 1.0)
    rough = lib().create_material_expression(material, unreal.MaterialExpressionLinearInterpolate, x + 400, y + 150)
    connect(one, "", rough, "A")
    connect(mask(material, surface, surface_output, "g", x + 200, y + 100), "", rough, "B")
    connect(gate, "", rough, "Alpha")
    return specular, rough


def road_surface(material, x, y):
    """World copies: a road's copy reflects as the host's wet road surface says (ADR 0184)."""
    road = lib().create_material_expression(material, unreal.MaterialExpressionScalarParameter, x, y)
    road.set_editor_property("parameter_name", ROAD)
    road.set_editor_property("default_value", 0.0)
    wet = collection_parameter(material, WET_ROADS, x, y + 150)
    return gated_surface(material, road, wet, "", x, y)


def pixel_stage(material):
    """The car material's pixel stage: the Custom node with the inputs Tex and Params."""
    for node in subgraph(material, MP.MP_EMISSIVE_COLOR):
        if isinstance(node, unreal.MaterialExpressionCustom):
            names = [str(item.get_editor_property("input_name")) for item in node.get_editor_property("inputs")]
            if "Tex" in names and "Params" in names:
                return node
    raise RuntimeError(f"{material.get_path_name()}: no pixel stage Custom node (Tex, Params) under Emissive")


def car_surface(material, x, y):
    """Car copies: the host's ReflectionSurface while the reflections run, and the env map gated
    off where the reflection replaces it (ADR 0184: never both)."""
    surface = lib().create_material_expression(material, unreal.MaterialExpressionVectorParameter, x, y)
    surface.set_editor_property("parameter_name", CAR_SURFACE)
    surface.set_editor_property("default_value", unreal.LinearColor(0, 1, 0, 0))
    on = collection_parameter(material, REFLECTIONS, x, y + 150)
    specular, rough = gated_surface(material, on, surface, "RGBA", x, y)
    pixel = pixel_stage(material)
    px = pixel.get_editor_property("material_expression_editor_x")
    py = pixel.get_editor_property("material_expression_editor_y")
    # The same parameter as the env stage's node: one value for both.
    params = lib().create_material_expression(material, unreal.MaterialExpressionVectorParameter, px - 650, py + 600)
    params.set_editor_property("parameter_name", "EnvParams")
    params.set_editor_property("default_value", unreal.LinearColor(0, 0, 0, 0))
    gate = lib().create_material_expression(material, unreal.MaterialExpressionCustom, px - 350, py + 600)
    gate.set_editor_property("code", ENV_GATE_SHADER)
    gate.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT4)
    inputs = []
    for input_name in ("Params", "Replace", "On"):
        item = unreal.CustomInput()
        item.set_editor_property("input_name", input_name)
        inputs.append(item)
    gate.set_editor_property("inputs", inputs)
    connect(params, "RGBA", gate, "Params")
    connect(mask(material, surface, "RGBA", "b", px - 550, py + 750), "", gate, "Replace")
    connect(on, "", gate, "On")
    connect(gate, "", pixel, "Params")
    return specular, rough


def split(material, path):
    """Emissive C (1 - k), BaseColor C k; Specular and Roughness for the reflections (none when off)."""
    emissive = lib().get_material_property_input_node(material, MP.MP_EMISSIVE_COLOR)
    output = lib().get_material_property_input_node_output_name(material, MP.MP_EMISSIVE_COLOR)
    if emissive is None:
        raise RuntimeError(f"{material.get_path_name()} has nothing on Emissive")
    x = emissive.get_editor_property("material_expression_editor_x") + 250
    y = emissive.get_editor_property("material_expression_editor_y")
    share = collection_parameter(material, SHARE, x, y + 250)
    keep = lib().create_material_expression(material, unreal.MaterialExpressionOneMinus, x + 200, y + 250)
    connect(share, "", keep, "")
    glow = lib().create_material_expression(material, unreal.MaterialExpressionMultiply, x + 400, y)
    connect(emissive, output, glow, "A")
    connect(keep, "", glow, "B")
    diffuse = lib().create_material_expression(material, unreal.MaterialExpressionMultiply, x + 400, y + 150)
    connect(emissive, output, diffuse, "A")
    connect(share, "", diffuse, "B")
    zero = lib().create_material_expression(material, unreal.MaterialExpressionConstant, x + 400, y + 400)
    zero.set_editor_property("r", 0.0)
    if path in WORLD_REFLECTS:
        specular, rough = road_surface(material, x, y + 650)
    elif path in CAR_REFLECTS:
        specular, rough = car_surface(material, x, y + 650)
    else:
        specular = zero
        rough = lib().create_material_expression(material, unreal.MaterialExpressionConstant, x + 400, y + 500)
        rough.set_editor_property("r", 1.0)
    lib().connect_material_property(glow, "", MP.MP_EMISSIVE_COLOR)
    lib().connect_material_property(diffuse, "", MP.MP_BASE_COLOR)
    lib().connect_material_property(specular, "", MP.MP_SPECULAR)
    lib().connect_material_property(zero, "", MP.MP_METALLIC)
    lib().connect_material_property(rough, "", MP.MP_ROUGHNESS)
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)


def level_normal(material):
    """Normal = lerp(world up in tangent space, (0, 0, 1), SaNormals) on a world copy whose parent has
    the parameter (tools/ue_world_no_normals.py, bug 349): geometry without normals (SaNormals 0 on its
    instances) faces up for the sun instead of the importer's flat per-triangle normals. A copy of a
    parent without the parameter keeps the vertex normal (logged)."""
    names = []
    pending = [lib().get_material_property_input_node(material, MP.MP_EMISSIVE_COLOR)]
    seen = []
    while pending:
        node = pending.pop()
        if node is None or node in seen:
            continue
        seen.append(node)
        if isinstance(node, unreal.MaterialExpressionScalarParameter):
            names.append(str(node.get_editor_property("parameter_name")))
        pending.extend(lib().get_inputs_for_material_expression(material, node))
    if NORMALS not in names:
        unreal.log_warning(f"Lit materials: {material.get_path_name()} has no {NORMALS} "
                           f"(run tools/ue_world_no_normals.py): the sun keeps the importer's normals")
        return
    x, y = -1200, 1800
    scalar = lib().create_material_expression(material, unreal.MaterialExpressionScalarParameter, x, y)
    scalar.set_editor_property("parameter_name", NORMALS)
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
    connect(up, "", to_tangent, "")
    connect(to_tangent, "", blend, "A")
    connect(vertex, "", blend, "B")
    connect(scalar, "", blend, "Alpha")
    lib().connect_material_property(blend, "", MP.MP_NORMAL)


def collection_parameters():
    share = unreal.CollectionScalarParameter()
    share.set_editor_property("parameter_name", SHARE)
    share.set_editor_property("default_value", 0.0)
    on = unreal.CollectionScalarParameter()
    on.set_editor_property("parameter_name", REFLECTIONS)
    on.set_editor_property("default_value", 0.0)
    wet = unreal.CollectionVectorParameter()
    wet.set_editor_property("parameter_name", WET_ROADS)
    wet.set_editor_property("default_value", unreal.LinearColor(0, 1, 0, 0))
    return [share, on], [wet]


def ensure_collection(dry):
    """MPC_GtaSun with SunShare (ADR 0155), Reflections and WetRoadSurface (ADR 0184); an existing
    collection keeps its parameters and gets the missing ones."""
    scalars, vectors = collection_parameters()
    if unreal.EditorAssetLibrary.does_asset_exist(COLLECTION):
        collection = unreal.EditorAssetLibrary.load_asset(COLLECTION)
        have_scalars = list(collection.get_editor_property("scalar_parameters"))
        have_vectors = list(collection.get_editor_property("vector_parameters"))
        names = {str(p.get_editor_property("parameter_name")) for p in have_scalars + have_vectors}
        add_scalars = [p for p in scalars if str(p.get_editor_property("parameter_name")) not in names]
        add_vectors = [p for p in vectors if str(p.get_editor_property("parameter_name")) not in names]
        missing = [str(p.get_editor_property("parameter_name")) for p in add_scalars + add_vectors]
        if not missing:
            unreal.log(f"Lit materials: {COLLECTION} exists with every parameter")
            return
        if dry:
            unreal.log(f"Lit materials: would add {', '.join(missing)} to {COLLECTION}")
            return
        collection.set_editor_property("scalar_parameters", have_scalars + add_scalars)
        collection.set_editor_property("vector_parameters", have_vectors + add_vectors)
        unreal.EditorAssetLibrary.save_loaded_asset(collection, False)
        unreal.log(f"Lit materials: {', '.join(missing)} added to {COLLECTION}")
        return
    if dry:
        unreal.log(f"Lit materials: would create {COLLECTION} with {SHARE} = 0, {REFLECTIONS} = 0, "
                   f"{WET_ROADS} = (0, 1, 0, 0)")
        return
    folder, name = COLLECTION.rsplit("/", 1)
    collection = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        name, folder, unreal.MaterialParameterCollection, unreal.MaterialParameterCollectionFactoryNew())
    collection.set_editor_property("scalar_parameters", scalars)
    collection.set_editor_property("vector_parameters", vectors)
    unreal.EditorAssetLibrary.save_loaded_asset(collection, False)
    unreal.log(f"Lit materials: {COLLECTION} created")


def make(path, kind, dry):
    source, text = describe(path)
    unreal.log(f"Lit materials: {text}")
    if source is None:
        return 0
    made = 0
    for suffix, two_sided in SUFFIXES:
        target = path + suffix
        exists = unreal.EditorAssetLibrary.does_asset_exist(target)
        if dry:
            unreal.log(f"Lit materials: would {'replace' if exists else 'create'} {target} ({kind}, two-sided {two_sided})")
            continue
        if exists and not unreal.EditorAssetLibrary.delete_asset(target):
            raise RuntimeError(f"could not delete {target}")
        copy = unreal.EditorAssetLibrary.duplicate_asset(path, target)
        if copy is None:
            raise RuntimeError(f"could not duplicate {path}")
        copy.set_editor_property("two_sided", two_sided)
        shadow_pass_depth(copy, depth_clips(copy))
        if kind == "lit":
            split(copy, path)
            if path in WORLD_REFLECTS:
                level_normal(copy)
        else:
            copy.set_editor_property("cast_dynamic_shadow_as_masked", True)
        errors = lib().recompile_material(copy)
        if errors:
            raise RuntimeError(f"{target}: {errors}")
        unreal.EditorAssetLibrary.save_loaded_asset(copy, False)
        unreal.log(f"Lit materials: {target} saved")
        made += 1
    return made


def scan_instances():
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    query = unreal.ARFilter(class_paths=[unreal.TopLevelAssetPath("/Script/Engine", "MaterialInstanceConstant")],
                            package_paths=["/Game"], recursive_paths=True)
    parents = {p.rsplit("/", 1)[1] for p in LIT + SHADOW_ONLY}
    counts = {}
    overriding = {}
    for data in registry.get_assets(query):
        instance = data.get_asset()
        if instance is None:
            continue
        base = instance.get_base_material()
        name = base.get_name() if base else None
        if name not in parents:
            continue
        overrides = instance.get_editor_property("base_property_overrides")
        two_sided = overrides.get_editor_property("two_sided") if overrides.get_editor_property("override_two_sided") \
            else base.get_editor_property("two_sided")
        key = (name, bool(two_sided))
        counts[key] = counts.get(key, 0) + 1
        if overrides.get_editor_property("override_blend_mode") or overrides.get_editor_property("override_opacity_mask_clip_value"):
            overriding[name] = overriding.get(name, 0) + 1
    for (name, two_sided), count in sorted(counts.items()):
        unreal.log(f"Lit materials: {count} instances of {name}, two-sided {two_sided}")
    for name, count in sorted(overriding.items()):
        unreal.log_warning(f"Lit materials: {count} instances of {name} override blend mode or clip value (kept unlit)")


def remove():
    for path in LIT + SHADOW_ONLY:
        for suffix, _ in SUFFIXES:
            if unreal.EditorAssetLibrary.does_asset_exist(path + suffix):
                unreal.EditorAssetLibrary.delete_asset(path + suffix)
                unreal.log(f"Lit materials: {path + suffix} deleted")
    if unreal.EditorAssetLibrary.does_asset_exist(COLLECTION):
        unreal.EditorAssetLibrary.delete_asset(COLLECTION)
        unreal.log(f"Lit materials: {COLLECTION} deleted")


def main():
    arguments = sys.argv[1:]
    if "--remove" in arguments:
        remove()
        return
    dry = "--dry-run" in arguments
    ensure_collection(dry)
    made = 0
    for path in LIT:
        made += make(path, "lit", dry)
    for path in SHADOW_ONLY:
        made += make(path, "shadow", dry)
    if dry and "--scan-instances" in arguments:
        scan_instances()
    unreal.log(f"Lit materials: {'dry run, nothing saved' if dry else f'{made} copies saved'}")


main()
