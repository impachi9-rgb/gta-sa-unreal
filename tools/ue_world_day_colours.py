"""Reads the world's day vertex colours as the linear values the glTF import stored.

The converted models keep the day prelight in COLOR_0 as linear light (the converter decodes the
DFF's sRGB bytes) and the glTF import writes those linear values into the static mesh's vertex
colours. The world shader took them for the game's bytes, so every prelight below white came out
darker than in the executable: byte 76 (0.30) was drawn as 0.07. White stayed white, which is
why bright walls matched the original while the ground beside them was three times darker. The
night colours travel as bytes in TEXCOORD_1/2 (tools/world_glb.py) and were right.

This script makes the world materials encode the day colour back to the game's bytes before the
day/night blend. The vertex colours are 8-bit, so the darkest day colours lose precision (a step
of 1/255 in linear light is about 13 byte levels near black); carrying the day bytes in two more
UV channels at import would be exact and needs the world re-imported. Run through the editor's
Python commandlet; it is idempotent:

    UnrealEditor-Cmd SaUnreal.uproject -run=pythonscript -script=tools/ue_world_day_colours.py -unattended -nosplash -nullrhi
"""
import unreal

MATERIALS = [
    "/Game/SaMaterials/World/M_GtaWorld",
    "/Game/SaMaterials/World/M_GtaWorld_Alpha",
    "/Game/SaMaterials/World/M_GtaWorld_AlphaTest",
    # A copy of M_GtaWorld_Alpha the world importer makes before this script runs
    # (tools/ue_world_blend_modes.py); absent from an import made before bug 183.
    "/Game/SaMaterials/World/M_GtaWorld_AlphaTestOpaque",
    "/Game/SaMaterials/World/M_GtaWorld_Additive",
]
OLD = "float4 Prelit = lerp(float4(Day, DayAlpha), float4(NightRG, NightBA), saturate(Balance));"
NEW = ("float3 DayS = saturate(Day);\n"
       "DayS = select(DayS <= 0.0031308, DayS * 12.92, 1.055 * pow(DayS, 1.0 / 2.4) - 0.055);\n"
       "float4 Prelit = lerp(float4(DayS, DayAlpha), float4(NightRG, NightBA), saturate(Balance));")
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


def main():
    for path in MATERIALS:
        if not unreal.EditorAssetLibrary.does_asset_exist(path):
            unreal.log_warning(f"World day colours: {path} is missing.")
            continue
        material = unreal.EditorAssetLibrary.load_asset(path)
        changed = 0
        for node in custom_nodes(material):
            code = str(node.get_editor_property("code"))
            if OLD in code:
                node.set_editor_property("code", code.replace(OLD, NEW))
                changed += 1
        if changed:
            unreal.MaterialEditingLibrary.recompile_material(material)
            unreal.EditorAssetLibrary.save_loaded_asset(material, False)
        unreal.log(f"World day colours: {path}: {changed} custom nodes changed.")


if __name__ == "__main__":
    main()
