"""Makes the materials the coronas are drawn with (Source/SaUnreal/Private/SaBootstrapCoronas.cpp).

CCoronas::Render (0x6FAEC0) draws its sprites with source and destination blend ONE, the depth
test on and no depth write, and the lens flares of the sun and the headlights with the depth test
off. The fog of the particle material (RenderWare's linear table fog) is left out: a sun corona at
0.95 of the far clip would otherwise take the fog colour. From the additive particle material
(tools/ue_fx_materials.py, source alpha over one: the coronas' vertex alpha is 255):

    /Game/SaMaterials/Fx/M_GtaCorona          no fog
    /Game/SaMaterials/Fx/M_GtaCorona_Overlay  no fog, no depth test (the lens flares)

The host falls back to M_GtaFx_Additive when these are missing and logs it. Run through the
editor's Python commandlet in the main checkout after tools/ue_fx_materials.py (it changes
Content/); it is idempotent:
    UnrealEditor-Cmd SaUnreal.uproject -run=pythonscript -script=tools/ue_corona_materials.py -unattended -nosplash -nullrhi
"""
import unreal

SOURCE = "/Game/SaMaterials/Fx/M_GtaFx_Additive"
TARGETS = [("/Game/SaMaterials/Fx/M_GtaCorona", False), ("/Game/SaMaterials/Fx/M_GtaCorona_Overlay", True)]
FOG = "Result = lerp(saturate(FogColour.rgb), Result, FogFactor);"
NO_FOG = "// CCoronas::Render: no fog."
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
    if not unreal.EditorAssetLibrary.does_asset_exist(SOURCE):
        raise RuntimeError(f"{SOURCE} is missing: run tools/ue_fx_materials.py first")
    for target, overlay in TARGETS:
        if unreal.EditorAssetLibrary.does_asset_exist(target):
            material = unreal.EditorAssetLibrary.load_asset(target)
        else:
            material = unreal.EditorAssetLibrary.duplicate_asset(SOURCE, target)
        if material is None:
            raise RuntimeError(f"Could not make {target} from {SOURCE}")
        found = 0
        for node in custom_nodes(material):
            code = str(node.get_editor_property("code"))
            if FOG in code:
                node.set_editor_property("code", code.replace(FOG, NO_FOG))
                found += 1
            elif NO_FOG in code:
                found += 1
        if not found:
            raise RuntimeError(f"{target}: the shader's fog line was not found")
        material.set_editor_property("disable_depth_test", overlay)
        unreal.MaterialEditingLibrary.recompile_material(material)
        unreal.EditorAssetLibrary.save_loaded_asset(material, False)
        unreal.log(f"{target}: no fog{', no depth test' if overlay else ''}")


main()
