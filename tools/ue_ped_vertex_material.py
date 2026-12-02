"""Creates /Game/SaMaterials/Peds/M_GtaPedVertex, the material of CJ's CPU-skinned body.

Run with the Python commandlet: UnrealEditor-Cmd SaUnreal.uproject -run=pythonscript
-script=tools/ue_ped_vertex_material.py. RenderWare's D3D9 skin pipeline lights ped vertices
(ambient plus one directional light, times the material colour, clamped: sa::LightPedVertex);
the host writes that colour into the vertex colours each frame, in the game's byte space. The
pixel is the texture times the interpolated colour, then the world's linear fog, as M_GtaPed
does it per pixel.

The same run builds the two variants for the alpha-textured parts of a held weapon (bug 266,
the brass knuckles): CVisibilityPlugins::RenderWeaponPedsForPC (0x732F30) draws the weapon clump
lit like the ped, with z test and z writes on, fog on, SRCALPHA / INVSRCALPHA and alpha test
reference 20. A translucent Unreal material writes no depth, so the default variant is masked at
20/255, as M_GtaWorld_AlphaTest (ADR 0032, ADR 0133; deferred only since ADR 0159, so without the
forward renderer's alpha to coverage):
  M_GtaPedVertex_AlphaTest  masked, clip 20/255 (the default)
  M_GtaPedVertex_Alpha      translucent, blended by the texture alpha, no depth
                            (-SaWeaponAlphaBlend)
"""
import unreal

MATERIAL = "/Game/SaMaterials/Peds/M_GtaPedVertex"
ALPHA_TEST = "/Game/SaMaterials/Peds/M_GtaPedVertex_AlphaTest"
ALPHA = "/Game/SaMaterials/Peds/M_GtaPedVertex_Alpha"
WEAPON_ALPHA_REFERENCE = 20.0 / 255.0  # RenderWeaponPedsForPC: ALPHATESTFUNCTIONREF (0x1E) = 20
COVERAGE_SHADER = "return Alpha >= Reference ? Reference + Alpha * (1.0 - Reference) : 0.0;"
WORLD_PARAMETERS = "/Game/SaMaterials/World/MPC_GtaWorld"

# Textures come in linear and go back to the game's sRGB bytes; the vertex colour holds bytes
# already (the host writes FColor without conversion, and Unreal reads vertex colours raw).
SHADER = """
float3 TexS = saturate(Tex.rgb);
TexS = select(TexS <= 0.0031308, TexS * 12.92, 1.055 * pow(TexS, 1.0 / 2.4) - 0.055);
float3 Result = saturate(TexS * saturate(Light.rgb));
float FogFactor = saturate((FarClip - Depth) / max(FarClip - FogStart, 1e-4));
Result = lerp(saturate(FogColour.rgb), Result, FogFactor);
return Result;
"""


def connect(source, output, target, target_input):
    if not unreal.MaterialEditingLibrary.connect_material_expressions(source, output, target, target_input):
        raise RuntimeError(f"Could not connect {output} to {target_input}")


def build(path, blend=None):
    """blend: None (opaque), "tested" (masked at the weapon reference) or "translucent"."""
    lib = unreal.MaterialEditingLibrary
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        material = unreal.EditorAssetLibrary.load_asset(path)
        lib.delete_all_material_expressions(material)
    else:
        folder, name = path.rsplit("/", 1)
        material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            name, folder, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    if blend == "tested":
        material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
        material.set_editor_property("opacity_mask_clip_value", WEAPON_ALPHA_REFERENCE)
        # Deferred only (ADR 0159): alpha to coverage is a forward + MSAA feature (MaterialTemplate.ush,
        # MATERIALBLENDING_MASKED_USING_COVERAGE needs FORWARD_SHADING), so the mask is a plain alpha
        # test and the anti-aliasing smooths its edges. Off, so a re-run clears the old flag.
        material.set_editor_property("use_alpha_to_coverage", False)
    elif blend == "translucent":
        material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    else:
        material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    collection = unreal.EditorAssetLibrary.load_asset(WORLD_PARAMETERS)
    texture = lib.create_material_expression(material, unreal.MaterialExpressionTextureSampleParameter2D, -900, -200)
    texture.set_editor_property("parameter_name", "BaseColorTexture")
    texture.set_editor_property("texture", unreal.load_asset("/Engine/EngineResources/WhiteSquareTexture"))
    vertex = lib.create_material_expression(material, unreal.MaterialExpressionVertexColor, -900, 50)
    pixel_depth = lib.create_material_expression(material, unreal.MaterialExpressionPixelDepth, -900, 300)
    metres = lib.create_material_expression(material, unreal.MaterialExpressionDivide, -750, 300)
    metres.set_editor_property("const_b", 100.0)
    connect(pixel_depth, "", metres, "A")
    shader = lib.create_material_expression(material, unreal.MaterialExpressionCustom, -400, 100)
    shader.set_editor_property("code", SHADER)
    shader.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    inputs = []
    for input_name in ("Tex", "Light", "Depth", "FogStart", "FarClip", "FogColour"):
        item = unreal.CustomInput()
        item.set_editor_property("input_name", input_name)
        inputs.append(item)
    shader.set_editor_property("inputs", inputs)
    connect(texture, "RGBA", shader, "Tex")
    connect(vertex, "", shader, "Light")
    connect(metres, "", shader, "Depth")
    for row, name in enumerate(("FogStart", "FarClip", "FogColour")):
        parameter = lib.create_material_expression(material, unreal.MaterialExpressionCollectionParameter,
                                                   -900, 450 + 100 * row)
        parameter.set_editor_property("collection", collection)
        parameter.set_editor_property("parameter_name", name)
        connect(parameter, "", shader, name)
    lib.connect_material_property(shader, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    if blend == "translucent":
        # The texture alpha (the weapon's material colour is white and the lit vertex alpha 255).
        lib.connect_material_property(texture, "A", unreal.MaterialProperty.MP_OPACITY)
    elif blend == "tested":
        # Against the clip value this mask is the executable's test, alpha >= reference (the
        # forward era's alpha to coverage read its excess as the share of MSAA samples).
        coverage = lib.create_material_expression(material, unreal.MaterialExpressionCustom, -400, 400)
        coverage.set_editor_property("code", COVERAGE_SHADER)
        coverage.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT1)
        inputs = []
        for input_name in ("Alpha", "Reference"):
            item = unreal.CustomInput()
            item.set_editor_property("input_name", input_name)
            inputs.append(item)
        coverage.set_editor_property("inputs", inputs)
        reference = lib.create_material_expression(material, unreal.MaterialExpressionConstant, -600, 500)
        reference.set_editor_property("r", WEAPON_ALPHA_REFERENCE)
        connect(texture, "A", coverage, "Alpha")
        connect(reference, "", coverage, "Reference")
        lib.connect_material_property(coverage, "", unreal.MaterialProperty.MP_OPACITY_MASK)
    lib.recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material, False)
    unreal.log(f"{path.rsplit('/', 1)[1]} saved")


def main():
    build(MATERIAL)
    build(ALPHA_TEST, "tested")
    build(ALPHA, "translucent")


main()
