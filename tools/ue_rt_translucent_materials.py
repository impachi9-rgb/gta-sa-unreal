"""Makes the lit translucent copies the ray-traced reflections draw car glass and the water with
(ADR 0197, docs/notes/ray-tracing.ru.md stage 3b, Source/SaUnreal/Private/SaReflections.h).

The blended car material and the water surface are unlit (their colour C, the executable's, goes to
Emissive), so Lumen's reflections cannot fall on them. Lumen reflects on a translucent surface
only through its front-layer translucency reflections, which need the material to be lit with
"Surface ForwardShading" and to allow the front layer (Material.cpp,
UMaterial::IsTranslucencyWritingFrontLayerTransparency). This script adds, next to each parent
and without touching it, one copy that the host takes while the reflections run:

    /Game/SaMaterials/Peds/M_GtaCarVertex_Alpha_Fresnel_Lit
                                                     from M_GtaCarVertex_Alpha (car glass, every
                                                     blended car material; the default, ADR 0198)
    /Game/SaMaterials/Peds/M_GtaCarVertex_Alpha_Lit   the same at the executable's strength
                                                     (-SaReflectionsGlassExe, ADR 0197)
    /Game/SaMaterials/Water/M_GtaWater_Lit           from M_GtaWater (the water surface; the
                                                     fog layers and the sea floor keep theirs)

In a copy:

    Emissive  = C (1 - F) A / A'   (C: the executable's colour, fog, the car's env map gated as below)
    Opacity   = A' = A + (1 - A) F (A: the parent's opacity)
    BaseColor = 0, Metallic 0   (nothing of the sun's diffuse: the glass and the water keep their
                                 colour whatever the sun does)
    Specular  = ReflectionSurface.r x Reflections
    Roughness = lerp(1, ReflectionSurface.g, Reflections)
    shading DefaultLit, translucency lighting Surface ForwardShading (TLM_SurfacePerPixelLighting),
    Allow Front Layer Translucency; blend mode, opacity, sidedness and fogging as the parent.

F is the share of the reflection the engine adds at this angle (UE's EnvBRDFApprox for the copy's
Specular and Roughness, against the vertex normal) times Reflections. Unreal draws a translucent
surface as lerp(behind, Emissive + F x reflection, Opacity); the executable's lerp(behind, C, A)
with the reflection simply added saturated the sea toward the horizon (F near 1 at grazing angles:
the sky on top of the sea's own colour). With A' and the colour above the result is
F x reflection + (1 - F) x lerp(behind, C, A) up to the opacity's factor A' on the reflection
(which is 1 where F is large): the reflection replaces its share of the executable's blend.

The Fresnel copy of the glass (ADR 0198) blends premultiplied (BLEND_AlphaComposite: the pixel is
Emissive + F x reflection + behind x (1 - Opacity), BasePassPixelShader.usf), with the same opacity
A' and the colour already multiplied by it, C (1 - F) A. The pixel is then exactly
F x reflection + (1 - F) x lerp(behind, C, A): the reflection at its full Fresnel weight, not scaled
down by the opacity A' (which made glass of opacity 0.3 reflect a third of its F head on). The
host gives it glass's F0 0.04 (sa::reflections::GlassSurface, GlassStrength::Physical).

ReflectionSurface is a vector parameter (default (0, 1, 0, 0): no reflection), the host's
sa::reflections::CarSurface for car materials, sa::reflections::WaterSurface for the water;
Reflections is MPC_GtaSun's scalar (tools/ue_lit_materials.py makes it), 1 while the reflections
run. The car copy also gates its own env map as the opaque car copies do: the env strengths
(EnvParams.xy into the pixel stage) times (1 - ReflectionSurface.b x Reflections), so a reflecting
pane never shows both. With Reflections 0, F is 0 and a copy draws C with opacity A, as its parent.

Plain nodes plus one Custom node with scalar arithmetic (HLSL 2021-safe, bug 338).

Needs M_GtaCarVertex_Alpha (tools/ue_car_vertex_material.py), M_GtaWater (tools/ue_water_materials.py)
and MPC_GtaSun with Reflections (tools/ue_lit_materials.py). Run in the main checkout (it adds
assets to Content/; it never changes the parents):

    tools\\run_content_scripts.ps1 ue_rt_translucent_materials.py

Script arguments (after the script name):
    --dry-run   load and report what would be made, save nothing
    --remove    delete the copies (switch back: the host logs that they are not cooked and draws
                the glass and the water as the executable)
    --only=<name>  only the copies whose asset name contains <name> (e.g. --only=Fresnel: add the
                glass's Fresnel copy without remaking the others)
It is idempotent: an existing copy is deleted and made again from the current parent.
"""
import sys

import unreal

PEDS = "/Game/SaMaterials/Peds"
WATER = "/Game/SaMaterials/Water"
COLLECTION = "/Game/SaMaterials/MPC_GtaSun"
REFLECTIONS = "Reflections"
SURFACE = "ReflectionSurface"
# (parent, copy, the parent has the car pixel stage whose env map is gated, premultiplied blend)
COPIES = [
    (f"{PEDS}/M_GtaCarVertex_Alpha", f"{PEDS}/M_GtaCarVertex_Alpha_Fresnel_Lit", True, True),
    (f"{PEDS}/M_GtaCarVertex_Alpha", f"{PEDS}/M_GtaCarVertex_Alpha_Lit", True, False),
    (f"{WATER}/M_GtaWater", f"{WATER}/M_GtaWater_Lit", False, False),
]
# The engine's weight of the reflection it adds (ForwardLightingCommon.ush,
# GetImageBasedReflectionLighting: EnvBRDFApprox of BRDF.ush with F0 = 0.08 x Specular for a
# non-metal and F90 = saturate(50 F0)), times Reflections. Scalars only (bug 338).
FRESNEL_SHADER = ("float n = saturate(abs(NoV)); float f0 = 0.08 * Spec; float f90 = saturate(50.0 * f0); "
                  "float r0 = Rough * -1.0 + 1.0; float r1 = Rough * -0.0275 + 0.0425; "
                  "float r2 = Rough * -0.572 + 1.04; float r3 = Rough * 0.022 - 0.04; "
                  "float a004 = min(r0 * r0, exp2(-9.28 * n)) * r0 + r1; "
                  "return saturate(f0 * (-1.04 * a004 + r2) + f90 * (1.04 * a004 + r3)) * On;")
# A translucent surface ends as lerp(behind, Emissive + reflection, Opacity) (BasePassPixelShader.usf,
# MATERIALBLENDING_TRANSLUCENT): the reflection is added to the colour and both are scaled by the
# opacity. What is wanted is F x reflection + (1 - F) x (the executable's blend of C over what is
# behind): opacity A' = A + (1 - A) F, colour C (1 - F) A / A'.
OPACITY_SHADER = "return A + (1.0 - A) * F;"
COLOUR_SHADER = "return C * ((1.0 - F) * A / max(A + (1.0 - A) * F, 0.0001));"
# The same colour premultiplied by A' for BLEND_AlphaComposite (ADR 0198).
COLOUR_PREMULTIPLIED_SHADER = "return C * ((1.0 - F) * A);"
ENV_GATE_SHADER =("return float4(Params.x * (1.0 - Replace * On), Params.y * (1.0 - Replace * On), "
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


def custom(material, code, output_type, names, x, y):
    node = lib().create_material_expression(material, unreal.MaterialExpressionCustom, x, y)
    node.set_editor_property("code", code)
    node.set_editor_property("output_type", output_type)
    inputs = []
    for input_name in names:
        item = unreal.CustomInput()
        item.set_editor_property("input_name", input_name)
        inputs.append(item)
    node.set_editor_property("inputs", inputs)
    return node


def property_source(material, prop):
    """The node and output name wired into a material property (None when the default is used)."""
    node = lib().get_material_property_input_node(material, prop)
    if node is None:
        return None, ""
    return node, str(lib().get_material_property_input_node_output_name(material, prop))


def conserve(material, surface, on, x, y, premultiplied):
    """The colour and opacity reweighted by the reflection's share F (FRESNEL_SHADER, COLOUR_SHADER)."""
    emissive, emissive_output = property_source(material, MP.MP_EMISSIVE_COLOR)
    opacity, opacity_output = property_source(material, MP.MP_OPACITY)
    if opacity is None:
        opacity = lib().create_material_expression(material, unreal.MaterialExpressionConstant, x, y + 700)
        opacity.set_editor_property("r", 1.0)
    camera = lib().create_material_expression(material, unreal.MaterialExpressionCameraVectorWS, x, y + 400)
    normal = lib().create_material_expression(material, unreal.MaterialExpressionVertexNormalWS, x, y + 500)
    nov = lib().create_material_expression(material, unreal.MaterialExpressionDotProduct, x + 200, y + 450)
    connect(camera, "", nov, "A")
    connect(normal, "", nov, "B")
    fresnel = custom(material, FRESNEL_SHADER, unreal.CustomMaterialOutputType.CMOT_FLOAT1,
                     ("NoV", "Spec", "Rough", "On"), x + 400, y + 450)
    connect(nov, "", fresnel, "NoV")
    connect(mask(material, surface, "RGBA", "r", x + 200, y + 550), "", fresnel, "Spec")
    connect(mask(material, surface, "RGBA", "g", x + 200, y + 650), "", fresnel, "Rough")
    connect(on, "", fresnel, "On")
    colour = custom(material, COLOUR_PREMULTIPLIED_SHADER if premultiplied else COLOUR_SHADER,
                    unreal.CustomMaterialOutputType.CMOT_FLOAT3, ("C", "A", "F"), x + 650, y + 400)
    connect(emissive, emissive_output, colour, "C")
    connect(opacity, opacity_output, colour, "A")
    connect(fresnel, "", colour, "F")
    blended = custom(material, OPACITY_SHADER, unreal.CustomMaterialOutputType.CMOT_FLOAT1, ("A", "F"), x + 650, y + 550)
    connect(opacity, opacity_output, blended, "A")
    connect(fresnel, "", blended, "F")
    lib().connect_material_property(colour, "", MP.MP_EMISSIVE_COLOR)
    lib().connect_material_property(blended, "", MP.MP_OPACITY)


def light(material, car, premultiplied):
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
    conserve(material, surface, on, x, y, premultiplied)
    lib().connect_material_property(zero, "", MP.MP_BASE_COLOR)
    lib().connect_material_property(zero, "", MP.MP_METALLIC)
    lib().connect_material_property(specular, "", MP.MP_SPECULAR)
    lib().connect_material_property(rough, "", MP.MP_ROUGHNESS)
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    material.set_editor_property("translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    material.set_editor_property("allow_front_layer_translucency", True)
    if premultiplied:
        material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ALPHA_COMPOSITE)


def check_collection():
    if not unreal.EditorAssetLibrary.does_asset_exist(COLLECTION):
        raise RuntimeError(f"{COLLECTION} is missing: run tools/ue_lit_materials.py first")
    collection = unreal.EditorAssetLibrary.load_asset(COLLECTION)
    names = {str(p.get_editor_property("parameter_name")) for p in collection.get_editor_property("scalar_parameters")}
    if REFLECTIONS not in names:
        raise RuntimeError(f"{COLLECTION} has no {REFLECTIONS}: run tools/ue_lit_materials.py first (ADR 0184)")


def make(parent, target, car, premultiplied, dry):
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
                   f"(two-sided {source.get_editor_property('two_sided')}, env map gated {car}, "
                   f"premultiplied {premultiplied})")
        return 0
    if exists and not unreal.EditorAssetLibrary.delete_asset(target):
        raise RuntimeError(f"could not delete {target}")
    copy = unreal.EditorAssetLibrary.duplicate_asset(parent, target)
    if copy is None:
        raise RuntimeError(f"could not duplicate {parent}")
    light(copy, car, premultiplied)
    errors = lib().recompile_material(copy)
    if errors:
        raise RuntimeError(f"{target}: {errors}")
    unreal.EditorAssetLibrary.save_loaded_asset(copy, False)
    unreal.log(f"RT translucent materials: {target} saved")
    return 1


def main():
    arguments = sys.argv[1:]
    only = next((a.split("=", 1)[1] for a in arguments if a.startswith("--only=")), "")
    copies = [c for c in COPIES if only in c[1].rsplit("/", 1)[-1]]
    if not copies:
        raise RuntimeError(f"--only={only} matches no copy")
    if "--remove" in arguments:
        for _, target, _, _ in copies:
            if unreal.EditorAssetLibrary.does_asset_exist(target):
                unreal.EditorAssetLibrary.delete_asset(target)
                unreal.log(f"RT translucent materials: {target} deleted")
        return
    dry = "--dry-run" in arguments
    check_collection()
    made = sum(make(parent, target, car, premultiplied, dry) for parent, target, car, premultiplied in copies)
    unreal.log(f"RT translucent materials: {'dry run, nothing saved' if dry else f'{made} copies saved'}")


main()
