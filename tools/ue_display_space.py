"""Moves the scene colour into the display's byte space, as D3D9 has it.

RenderWare writes texture x colour x light to the frame buffer in the display's encoding, so the
executable's alpha blending and its multisample resolve both average encoded bytes. The port's
materials decoded their result to linear light for Unreal's scene colour; a multisample resolve
of linear light lets a bright background win over a dark road, which turned the sub-pixel gaps
between ground models into continuous light lines (docs/notes/seams-aa.ru.md).

This script makes every scene material leave its result encoded (it removes the final sRGB
decode of the material's custom node) and creates M_GtaDisplayDecode, a post process material
that decodes the resolved frame (after the translucency Unreal composites after depth of field,
before bloom and the tonemapper). The game mode adds that
material to the level's post process volume when it exists (ASaBootstrapGameMode::BeginPlay), so
both halves are switched together. Run through the editor's Python commandlet; it is idempotent:

    UnrealEditor-Cmd SaUnreal.uproject -run=pythonscript -script=tools/ue_display_space.py -unattended -nosplash -nullrhi
"""
import re

import unreal

SCENE_MATERIALS = [
    "/Game/SaMaterials/World/M_GtaWorld",
    "/Game/SaMaterials/World/M_GtaWorld_Alpha",
    "/Game/SaMaterials/World/M_GtaWorld_AlphaTest",
    "/Game/SaMaterials/World/M_GtaWorld_Additive",
    "/Game/SaMaterials/World/M_GtaSky",
    "/Game/SaMaterials/Peds/M_GtaPed",
    "/Game/SaMaterials/Peds/M_GtaPedVertex",
    "/Game/SaMaterials/Peds/M_GtaCarVertex",
    "/Game/SaMaterials/Peds/M_GtaCarVertex_Alpha",
]
DECODE_MATERIAL = "/Game/SaMaterials/World/M_GtaDisplayDecode"
# "X = X <= 0.04045 ? X / 12.92 : pow((X + 0.055) / 1.055, 2.4);" and the same as a return.
ASSIGNED = re.compile(r"[ \t]*(\w+) = \1 <= 0\.04045 \? \1 / 12\.92 : pow\(\(\1 \+ 0\.055\) / 1\.055, 2\.4\);[ \t]*\r?\n?")
RETURNED = re.compile(r"return (\w+) <= 0\.04045 \? \1 / 12\.92 : pow\(\(\1 \+ 0\.055\) / 1\.055, 2\.4\);")
# CGamma::SetGamma (0x747200) loads pow((i + 1) / 256, exponent) into the gamma ramp, which acts
# on the encoded colour the display gets. The scene here is still encoded, so the exponent is
# applied before the decode; the host sets it from the menu brightness (sa::GammaExponent). The
# ramp's (i + 1) / 256 offset (less than 1/256) is not reproduced.
BRIGHTNESS = "BrightnessExponent"
BRIGHTNESS_DEFAULT = 0.85  # brightness 256, SetDefaultPreferences
DECODE_SHADER = """
float3 C = pow(saturate(Scene.rgb), Brightness);
return C <= 0.04045 ? C / 12.92 : pow((C + 0.055) / 1.055, 2.4);
"""
OUTPUTS = [unreal.MaterialProperty.MP_EMISSIVE_COLOR, unreal.MaterialProperty.MP_OPACITY,
           unreal.MaterialProperty.MP_OPACITY_MASK, unreal.MaterialProperty.MP_BASE_COLOR]


def encoded(code):
    code = ASSIGNED.sub("", code)
    return RETURNED.sub(r"return \1;", code)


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


def convert(path):
    """Returns the number of custom nodes whose final decode was removed."""
    if not unreal.EditorAssetLibrary.does_asset_exist(path):
        unreal.log_warning(f"Display space: {path} is missing.")
        return 0
    material = unreal.EditorAssetLibrary.load_asset(path)
    changed = 0
    for node in custom_nodes(material):
        code = str(node.get_editor_property("code"))
        result = encoded(code)
        if result != code:
            node.set_editor_property("code", result)
            changed += 1
    if changed:
        unreal.MaterialEditingLibrary.recompile_material(material)
        unreal.EditorAssetLibrary.save_loaded_asset(material, False)
    return changed


def decode_material():
    # After the translucency that Unreal composites after depth of field (its default pass for
    # translucent materials): decoding before it left the blended trees and glass encoded.
    location = unreal.BlendableLocation.BL_SCENE_COLOR_BEFORE_BLOOM
    library = unreal.MaterialEditingLibrary
    if unreal.EditorAssetLibrary.does_asset_exist(DECODE_MATERIAL):
        material = unreal.EditorAssetLibrary.load_asset(DECODE_MATERIAL)
        names = [str(name) for name in library.get_scalar_parameter_names(material)]
        if BRIGHTNESS in names:
            if material.get_editor_property("blendable_location") != location:
                material.set_editor_property("blendable_location", location)
                library.recompile_material(material)
                unreal.EditorAssetLibrary.save_loaded_asset(material, False)
            return False
        # An older decode without the brightness: the host loads it by path, nothing else
        # references it, so it is made again.
        if not unreal.EditorAssetLibrary.delete_asset(DECODE_MATERIAL):
            raise RuntimeError(f"Could not replace {DECODE_MATERIAL}")
    folder, name = DECODE_MATERIAL.rsplit("/", 1)
    material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        name, folder, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("material_domain", unreal.MaterialDomain.MD_POST_PROCESS)
    material.set_editor_property("blendable_location", location)
    scene = library.create_material_expression(material, unreal.MaterialExpressionSceneTexture, -700, 0)
    scene.set_editor_property("scene_texture_id", unreal.SceneTextureId.PPI_POST_PROCESS_INPUT0)
    shader = library.create_material_expression(material, unreal.MaterialExpressionCustom, -300, 0)
    shader.set_editor_property("code", DECODE_SHADER)
    shader.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    brightness = library.create_material_expression(material, unreal.MaterialExpressionScalarParameter, -700, 200)
    brightness.set_editor_property("parameter_name", BRIGHTNESS)
    brightness.set_editor_property("default_value", BRIGHTNESS_DEFAULT)
    inputs = []
    for name in ("Scene", "Brightness"):
        item = unreal.CustomInput()
        item.set_editor_property("input_name", name)
        inputs.append(item)
    shader.set_editor_property("inputs", inputs)
    if not library.connect_material_expressions(scene, "Color", shader, "Scene"):
        raise RuntimeError("Could not connect the scene colour")
    if not library.connect_material_expressions(brightness, "", shader, "Brightness"):
        raise RuntimeError("Could not connect the brightness")
    library.connect_material_property(shader, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    library.recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material, False)
    return True


def main():
    for path in SCENE_MATERIALS:
        unreal.log(f"Display space: {path}: {convert(path)} custom nodes now leave their result encoded.")
    unreal.log(f"Display space: {DECODE_MATERIAL} {'created' if decode_material() else 'exists, with ' + BRIGHTNESS}.")


if __name__ == "__main__":
    main()
