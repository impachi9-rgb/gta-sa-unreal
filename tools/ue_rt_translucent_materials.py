"""Makes the lit translucent copies the ray-traced reflections draw car glass and the water with
(ADR 0197, docs/notes/ray-tracing.ru.md stage 3b, Source/SaUnreal/Private/SaReflections.h).

The blended car material and the water surface are unlit (their colour C, the executable's, goes to
Emissive), so Lumen's reflections cannot fall on them. Lumen reflects on a translucent surface
only through its front-layer translucency reflections, which need the material to be lit with
"Surface ForwardShading" and to allow the front layer (Material.cpp,
UMaterial::IsTranslucencyWritingFrontLayerTransparency). This script adds, next to each parent
and without touching it, one copy that the host takes while the reflections run:

    /Game/SaMaterials/Peds/M_GtaCarVertex_Alpha_Lit   from M_GtaCarVertex_Alpha (car glass,
                                                     every blended car material)
    /Game/SaMaterials/Water/M_GtaWater_Lit           from M_GtaWater (the water surface; the
                                                     fog layers and the sea floor keep theirs)

In a copy:

    Emissive  = C (unchanged: the executable's colour, fog, the car's env map gated as below)
    BaseColor = 0, Metallic 0   (nothing of the sun's diffuse: the glass and the water keep their
                                 colour whatever the sun does)
    Specular  = ReflectionSurface.r x Reflections
    Roughness = lerp(1, ReflectionSurface.g, Reflections)
    shading DefaultLit, translucency lighting Surface ForwardShading (TLM_SurfacePerPixelLighting),
    Allow Front Layer Translucency; blend mode, opacity, sidedness and fogging as the parent.

ReflectionSurface is a vector parameter (default (0, 1, 0, 0): no reflection), the host's
sa::reflections::CarSurface for car materials, sa::reflections::WaterSurface for the water;
Reflections is MPC_GtaSun's scalar (tools/ue_lit_materials.py makes it), 1 while the reflections
run. The car copy also gates its own env map as the opaque car copies do: the env strengths
(EnvParams.xy into the pixel stage) times (1 - ReflectionSurface.b x Reflections), so a reflecting
pane never shows both. With Reflections 0 a copy draws C alone, as its parent.

Plain nodes plus one Custom node with scalar arithmetic (HLSL 2021-safe, bug 338).

Needs M_GtaCarVertex_Alpha (tools/ue_car_vertex_material.py), M_GtaWater (tools/ue_water_materials.py)
and MPC_GtaSun with Reflections (tools/ue_lit_materials.py). Run in the main checkout (it adds
assets to Content/; it never changes the parents):

    tools\\run_content_scripts.ps1 ue_rt_translucent_materials.py

Script arguments (after the script name):
    --dry-run   load and report what would be made, save nothing
    --remove    delete the copies (switch back: the host logs that they are not cooked and draws
                the glass and the water as the executable)
It is idempotent: an existing copy is deleted and made again from the current parent.
"""
import sys

import unreal

PEDS = "/Game/SaMaterials/Peds"
WATER = "/Game/SaMaterials/Water"
COLLECTION = "/Game/SaMaterials/MPC_GtaSun"
REFLECTIONS = "Reflections"
SURFACE = "ReflectionSurface"
# (parent, copy, the parent has the car pixel stage whose env map is gated)
COPIES = [
    (f"{PEDS}/M_GtaCarVertex_Alpha", f"{PEDS}/M_GtaCarVertex_Alpha_Lit", True),
    (f"{WATER}/M_GtaWater", f"{WATER}/M_GtaWater_Lit", False),
]
ENV_GATE_SHADER = ("return float4(Params.x * (1.0 - Replace * On), Params.y * (1.0 - Replace * On), "
                   "Params.z, Params.w);")
MP = unreal.MaterialProperty


def lib():
    return unreal.MaterialEditingLibrary


def connect(source, output, target, target_input):
    if not lib().connect_material_expressions(source, output, target, target_input):
        raise RuntimeError(f"could not connect {source.get_name()}.{output} to {target.get_name()}.{target_input}")


def subgraph(material, prop):
    seen = []
    pending = [lib().get_material_property_input_node(material, prop)]
    while pending:
        node = pending.pop()
        if node is None or node in seen:
            continue
        seen.append(node)
        pending.extend(lib().get_inputs_for_material_expression(material, node))
    return seen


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


def pixel_stage(material):
    """The car material's pixel stage: the Custom node with the inputs Tex and Params."""
    for node in subgraph(material, MP.MP_EMISSIVE_COLOR):
        if isinstance(node, unreal.MaterialExpressionCustom):
            names = [str(item.get_editor_property("input_name")) for item in node.get_editor_property("inputs")]
            if "Tex" in names and "Params" in names:
                return node
    raise RuntimeError(f"{material.get_path_name()}: no pixel stage Custom node (Tex, Params) under Emissive")


def gate_env_map(material, surface, on):
    """The env strengths into the pixel stage times (1 - ReflectionSurface.b x Reflections)."""
    pixel = pixel_stage(material)
    px = pixel.get_editor_property("material_expression_editor_x")
    py = pixel.get_editor_property("material_expression_editor_y")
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


def light(material, car):
    emissive = lib().get_material_property_input_node(material, MP.MP_EMISSIVE_COLOR)
    if emissive is None:
        raise RuntimeError(f"{material.get_path_name()} has nothing on Emissive")
    x = emissive.get_editor_property("material_expression_editor_x") + 250
    y = emissive.get_editor_property("material_expression_editor_y") + 650
    surface = lib().create_material_expression(material, unreal.MaterialExpressionVectorParameter, x, y)
    surface.set_editor_property("parameter_name", SURFACE)
    surface.set_editor_property("default_value", unreal.LinearColor(0, 1, 0, 0))
    on = collection_parameter(material, REFLECTIONS, x, y + 150)
    specular = lib().create_material_expression(material, unreal.MaterialExpressionMultiply, x + 400, y)
    connect(mask(material, surface, "RGBA", "r", x + 200, y), "", specular, "A")
    connect(on, "", specular, "B")
    one = lib().create_material_expression(material, unreal.MaterialExpressionConstant, x + 200, y + 200)
    one.set_editor_property("r", 1.0)
    rough = lib().create_material_expression(material, unreal.MaterialExpressionLinearInterpolate, x + 400, y + 150)
    connect(one, "", rough, "A")
    connect(mask(material, surface, "RGBA", "g", x + 200, y + 100), "", rough, "B")
    connect(on, "", rough, "Alpha")
    zero = lib().create_material_expression(material, unreal.MaterialExpressionConstant, x + 400, y + 300)
    zero.set_editor_property("r", 0.0)
    if car:
        gate_env_map(material, surface, on)
    lib().connect_material_property(zero, "", MP.MP_BASE_COLOR)
    lib().connect_material_property(zero, "", MP.MP_METALLIC)
    lib().connect_material_property(specular, "", MP.MP_SPECULAR)
    lib().connect_material_property(rough, "", MP.MP_ROUGHNESS)
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    material.set_editor_property("translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    material.set_editor_property("allow_front_layer_translucency", True)


def check_collection():
    if not unreal.EditorAssetLibrary.does_asset_exist(COLLECTION):
        raise RuntimeError(f"{COLLECTION} is missing: run tools/ue_lit_materials.py first")
    collection = unreal.EditorAssetLibrary.load_asset(COLLECTION)
    names = {str(p.get_editor_property("parameter_name")) for p in collection.get_editor_property("scalar_parameters")}
    if REFLECTIONS not in names:
        raise RuntimeError(f"{COLLECTION} has no {REFLECTIONS}: run tools/ue_lit_materials.py first (ADR 0184)")


def make(parent, target, car, dry):
    if not unreal.EditorAssetLibrary.does_asset_exist(parent):
        raise RuntimeError(f"{parent} is missing (tools/ue_car_vertex_material.py, tools/ue_water_materials.py)")
    source = unreal.EditorAssetLibrary.load_asset(parent)
    blend = source.get_editor_property("blend_mode")
    if blend != unreal.BlendMode.BLEND_TRANSLUCENT:
        raise RuntimeError(f"{parent} is {blend}, not translucent")
    exists = unreal.EditorAssetLibrary.does_asset_exist(target)
    if dry:
        if car:
            pixel_stage(source)  # fails now rather than in the real run
        unreal.log(f"RT translucent materials: would {'replace' if exists else 'create'} {target} from {parent} "
                   f"(two-sided {source.get_editor_property('two_sided')}, env map gated {car})")
        return 0
    if exists and not unreal.EditorAssetLibrary.delete_asset(target):
        raise RuntimeError(f"could not delete {target}")
    copy = unreal.EditorAssetLibrary.duplicate_asset(parent, target)
    if copy is None:
        raise RuntimeError(f"could not duplicate {parent}")
    light(copy, car)
    errors = lib().recompile_material(copy)
    if errors:
        raise RuntimeError(f"{target}: {errors}")
    unreal.EditorAssetLibrary.save_loaded_asset(copy, False)
    unreal.log(f"RT translucent materials: {target} saved")
    return 1


def main():
    arguments = sys.argv[1:]
    if "--remove" in arguments:
        for _, target, _ in COPIES:
            if unreal.EditorAssetLibrary.does_asset_exist(target):
                unreal.EditorAssetLibrary.delete_asset(target)
                unreal.log(f"RT translucent materials: {target} deleted")
        return
    dry = "--dry-run" in arguments
    check_collection()
    made = sum(make(parent, target, car, dry) for parent, target, car in COPIES)
    unreal.log(f"RT translucent materials: {'dry run, nothing saved' if dry else f'{made} copies saved'}")


main()
