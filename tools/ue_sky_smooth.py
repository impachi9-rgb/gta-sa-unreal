"""Makes the sky's gradient smooth at its joints (bug 156, deviation from the executable).

CClouds::RenderSkyPolys (0x714650) draws the sky as straight segments: the bottom colour, a linear
ramp to the top colour up to a height of 0.5, then the top colour; below the horizon a linear ramp
to grey. M_GtaSky (tools/ue_world_scene.py) does the same per pixel. Where a linear ramp meets a
flat colour the slope of the gradient jumps, and the eye sees a band there (Mach bands) even when
the output is exact. This script replaces both linear ramps of M_GtaSky's custom node with a
smoothstep of the same ends: the same colours at the same heights, no kink at the joints.
Each smoothstep is blended with the linear ramp by the collection parameter SkySmooth of
MPC_GtaWorld (1 by default); the game sets it to 0 with -SaSkyLinear, the executable's linear
ramps. The script adds the parameter and the node's input for it when they are missing. It is
idempotent.

    UnrealEditor-Cmd SaUnreal.uproject -run=pythonscript -script=tools/ue_sky_smooth.py -unattended -nosplash -nullrhi
"""
import unreal

SKY_MATERIAL = "/Game/SaMaterials/World/M_GtaSky"
WORLD_PARAMETERS = "/Game/SaMaterials/World/MPC_GtaWorld"
SMOOTH_PARAMETER = "SkySmooth"
RAMPS = ["U / 0.5", "(-0.1 - U) / 0.2"]
# linear -> smoothstep (first version) -> smoothstep blended with linear by SkySmooth.
REPLACEMENTS = []
for ramp, ends in (("U / 0.5", "Bottom.rgb, Top.rgb"), ("(-0.1 - U) / 0.2", "Bottom.rgb, Grey.rgb")):
    smooth = f"lerp({ends}, smoothstep(0.0, 1.0, {ramp}))"
    keyed = f"lerp({ends}, lerp({ramp}, smoothstep(0.0, 1.0, {ramp}), Smooth))"
    REPLACEMENTS += [(smooth, keyed), (f"lerp({ends}, {ramp})", keyed)]


def ensure_smooth_input(material, node):
    collection = unreal.EditorAssetLibrary.load_asset(WORLD_PARAMETERS)
    if not collection:
        raise RuntimeError(f"{WORLD_PARAMETERS} is missing")
    scalars = list(collection.get_editor_property("scalar_parameters"))
    if not any(str(p.get_editor_property("parameter_name")) == SMOOTH_PARAMETER for p in scalars):
        scalar = unreal.CollectionScalarParameter()
        scalar.set_editor_property("parameter_name", SMOOTH_PARAMETER)
        scalar.set_editor_property("default_value", 1.0)
        scalars.append(scalar)
        collection.set_editor_property("scalar_parameters", scalars)
        unreal.EditorAssetLibrary.save_loaded_asset(collection, False)
        unreal.log(f"Sky smooth: {WORLD_PARAMETERS} has {SMOOTH_PARAMETER} (1)")
    items = list(node.get_editor_property("inputs"))
    if any(str(i.get_editor_property("input_name")) == "Smooth" for i in items):
        return False
    item = unreal.CustomInput()
    item.set_editor_property("input_name", "Smooth")
    items.append(item)
    node.set_editor_property("inputs", items)
    library = unreal.MaterialEditingLibrary
    parameter = library.create_material_expression(material, unreal.MaterialExpressionCollectionParameter, -700, 480)
    parameter.set_editor_property("collection", collection)
    parameter.set_editor_property("parameter_name", SMOOTH_PARAMETER)
    if not library.connect_material_expressions(parameter, "", node, "Smooth"):
        raise RuntimeError("could not connect SkySmooth to the sky")
    return True


def main():
    material = unreal.EditorAssetLibrary.load_asset(SKY_MATERIAL)
    if not material:
        raise RuntimeError(f"{SKY_MATERIAL} is missing")
    library = unreal.MaterialEditingLibrary
    node = library.get_material_property_input_node(material, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    if not isinstance(node, unreal.MaterialExpressionCustom):
        raise RuntimeError(f"the emissive input of {SKY_MATERIAL} is not a custom node")
    code = str(node.get_editor_property("code"))
    changed = 0
    for old, new in REPLACEMENTS:
        if old in code and new not in code:
            code = code.replace(old, new)
            changed += 1
    if ensure_smooth_input(material, node):
        changed += 1
    if changed:
        node.set_editor_property("code", code)
        library.recompile_material(material)
        unreal.EditorAssetLibrary.save_loaded_asset(material, False)
    unreal.log(f"Sky smooth: {changed} changes to {SKY_MATERIAL} (smoothstep ramps keyed by {SMOOTH_PARAMETER})"
               + ("" if changed else " (already done or code differs)"))


main()
