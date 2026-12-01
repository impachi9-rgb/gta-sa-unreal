"""Dithers the last post process pass to the 8-bit output (bug 156, sky and fog banding).

The sky (M_GtaSky) is already a per-pixel float gradient, and Unreal's tonemapper dithers for the
8-bit back buffer (Config/DefaultEngine.ini, docs/notes/sky-dither.ru.md). But
M_GtaColourFilter (CPostEffects::ColourFilter, after tonemapping) scales those already quantized
bytes again (by up to two times at sunset and in fog), and its result is quantized to 8 bits
with no noise: the steps of the gradient come back as bands. This script ends the filter's custom
node with a triangular noise of +-1 step of 8 bits (two hashed uniform values per pixel, changing
every frame), as skygrad.asi rounds the sky stochastically, so every 8-bit step is broken up. The noise is fixed on the screen (it changed every frame at
first, and the sky shimmered at high frame rates).
Deviation from the executable (which shows the bands): the noise covers the whole frame and has
zero mean, so average colours do not change. It is idempotent.

The noise is scaled by the collection parameter OutputDither of MPC_GtaWorld (1 by default); the
game sets it to 0 with -SaNoOutputDither, the executable's undithered 8-bit output. The script
adds the parameter and the filter's input for it when they are missing.

    UnrealEditor-Cmd SaUnreal.uproject -run=pythonscript -script=tools/ue_sky_dither.py -unattended -nosplash -nullrhi
"""
import unreal

FILTER_MATERIAL = "/Game/SaMaterials/World/M_GtaColourFilter"
WORLD_PARAMETERS = "/Game/SaMaterials/World/MPC_GtaWorld"
DITHER_PARAMETER = "OutputDither"
UNSCALED = "(DitherA + DitherB - 1.0) / 255.0"
SCALED = "Dither * (DitherA + DitherB - 1.0) / 255.0"
MARK = "// SaDither"
DITHER = """
// SaDither: triangular noise of +-1 step of the 8-bit output (bug 156, tools/ue_sky_dither.py).
// The pattern is fixed on the screen: a noise that changes every frame shimmers at high FPS.
float2 DitherPixel = Parameters.SvPosition.xy;
float DitherA = frac(sin(dot(DitherPixel, float2(12.9898, 78.233))) * 43758.5453);
float DitherB = frac(sin(dot(DitherPixel, float2(39.3468, 11.1351))) * 24634.6345);
"""


def ensure_collection_parameter():
    collection = unreal.EditorAssetLibrary.load_asset(WORLD_PARAMETERS)
    if not collection:
        raise RuntimeError(f"{WORLD_PARAMETERS} is missing")
    scalars = list(collection.get_editor_property("scalar_parameters"))
    if any(str(p.get_editor_property("parameter_name")) == DITHER_PARAMETER for p in scalars):
        return collection
    scalar = unreal.CollectionScalarParameter()
    scalar.set_editor_property("parameter_name", DITHER_PARAMETER)
    scalar.set_editor_property("default_value", 1.0)
    scalars.append(scalar)
    collection.set_editor_property("scalar_parameters", scalars)
    unreal.EditorAssetLibrary.save_loaded_asset(collection, False)
    unreal.log(f"Sky dither: {WORLD_PARAMETERS} has {DITHER_PARAMETER} (1)")
    return collection


def ensure_dither_input(material, node, collection):
    """Adds the custom node's input Dither, fed by the collection parameter."""
    items = list(node.get_editor_property("inputs"))
    if any(str(i.get_editor_property("input_name")) == "Dither" for i in items):
        return
    item = unreal.CustomInput()
    item.set_editor_property("input_name", "Dither")
    items.append(item)
    node.set_editor_property("inputs", items)
    library = unreal.MaterialEditingLibrary
    parameter = library.create_material_expression(material, unreal.MaterialExpressionCollectionParameter, -700, 400)
    parameter.set_editor_property("collection", collection)
    parameter.set_editor_property("parameter_name", DITHER_PARAMETER)
    if not library.connect_material_expressions(parameter, "", node, "Dither"):
        raise RuntimeError("could not connect OutputDither to the filter")
    unreal.log(f"Sky dither: {FILTER_MATERIAL} reads {DITHER_PARAMETER}")


def main():
    collection = ensure_collection_parameter()
    material = unreal.EditorAssetLibrary.load_asset(FILTER_MATERIAL)
    if not material:
        raise RuntimeError(f"{FILTER_MATERIAL} is missing")
    library = unreal.MaterialEditingLibrary
    nodes = [node for node in library.get_material_expressions(material) if isinstance(node, unreal.MaterialExpressionCustom)] \
        if hasattr(library, "get_material_expressions") else []
    if not nodes:
        # Older Python API: walk the node connected to emissive colour.
        node = library.get_material_property_input_node(material, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
        nodes = [node] if isinstance(node, unreal.MaterialExpressionCustom) else []
    if not nodes:
        raise RuntimeError(f"no custom node in {FILTER_MATERIAL}")
    for node in nodes:
        code = str(node.get_editor_property("code"))
        # The first version changed the noise every frame; at hundreds of FPS the sky shimmered.
        moving = "Parameters.SvPosition.xy + float(View.StateFrameIndexMod8) * float2(47.0, 17.0)"
        if moving in code:
            node.set_editor_property("code", code.replace(moving, "Parameters.SvPosition.xy"))
            unreal.log(f"Sky dither: {FILTER_MATERIAL} noise made still")
            continue
        if MARK in code:
            ensure_dither_input(material, node, collection)
            if UNSCALED in code and SCALED not in code:
                node.set_editor_property("code", code.replace(UNSCALED, SCALED))
                unreal.log(f"Sky dither: {FILTER_MATERIAL} noise scaled by {DITHER_PARAMETER}")
            else:
                unreal.log(f"Sky dither: {FILTER_MATERIAL} already dithered")
            continue
        last = code.rstrip().rfind("return ")
        if last < 0:
            raise RuntimeError("no return in the filter's code")
        expression = code[last + len("return "):].rstrip().rstrip(";")
        # Scaled from the start: one run on a fresh filter gives the graph that the earlier runs
        # (the noise first, its OutputDither scale later) left in Content/.
        code = code[:last] + DITHER + f"return saturate({expression} + {SCALED});\n"
        node.set_editor_property("code", code)
        ensure_dither_input(material, node, collection)
        unreal.log(f"Sky dither: {FILTER_MATERIAL} ends with +-1/255 triangular noise scaled by {DITHER_PARAMETER}")
    library.recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material, False)


main()
