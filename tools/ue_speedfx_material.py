"""Makes the post process material the SpeedFX host draws with (Source/SaUnreal/Private/SaBootstrapSpeedFx.cpp).

CPostEffects::SpeedFX (0x7030A0) draws up to five copies of the frame over the frame, each a
quad (a strip: triangles 0-1-2 and 1-2-3) whose corners sample slightly inside the frame copy,
white with alpha 36, source alpha over inverse source alpha. The material repeats that on the
display-encoded scene colour after tonemapping, before the colour filter (blendable priority -1;
M_GtaColourFilter has 0):

    /Game/SaMaterials/World/M_GtaSpeedFx   Count, Alpha, A0..A4 (u0 v0 u1 v1), B0..B4 (u2 v2 u3 v3)

The host adds an instance to the level's post process volumes; with Count 0 it draws nothing.
Run through the editor's Python commandlet in the main checkout (it changes Content/); it is
idempotent (an existing asset is kept):
    tools\\run_content_scripts.ps1 ue_speedfx_material.py
"""
import unreal

PATH = "/Game/SaMaterials/World/M_GtaSpeedFx"
PASSES = 5
SHADER = """
float2 S = UV;
float3 C = saturate(Scene.rgb);
float4 PA[5] = {A0, A1, A2, A3, A4};
float4 PB[5] = {B0, B1, B2, B3, B4};
for (int k = 0; k < 5; ++k)
{
    if (k >= (int)(Count + 0.5)) break;
    float2 t0 = PA[k].xy, t1 = PA[k].zw, t2 = PB[k].xy, t3 = PB[k].zw;
    // RwIm2D's strip: the top left triangle (0, 1, 2), then (1, 2, 3), each interpolated linearly.
    float2 T = (S.x + S.y <= 1.0) ? t0 + S.x * (t1 - t0) + S.y * (t2 - t0)
                                  : t3 + (1.0 - S.x) * (t2 - t3) + (1.0 - S.y) * (t1 - t3);
    float3 F = saturate(SceneTextureLookup(ViewportUVToBufferUV(T), 14, true).rgb);
    C = lerp(C, F, Alpha);
}
return C;
"""


def main():
    if unreal.EditorAssetLibrary.does_asset_exist(PATH):
        # Rebuilt each run: the material is derived from this script only.
        unreal.EditorAssetLibrary.delete_asset(PATH)
    library = unreal.MaterialEditingLibrary
    folder, name = PATH.rsplit("/", 1)
    material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        name, folder, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("material_domain", unreal.MaterialDomain.MD_POST_PROCESS)
    material.set_editor_property("blendable_location", unreal.BlendableLocation.BL_SCENE_COLOR_AFTER_TONEMAPPING)
    material.set_editor_property("blendable_priority", -1)
    shader = library.create_material_expression(material, unreal.MaterialExpressionCustom, -300, 0)
    shader.set_editor_property("code", SHADER)
    shader.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    names = ["Scene", "UV", "Count", "Alpha"] + [f"A{i}" for i in range(PASSES)] + [f"B{i}" for i in range(PASSES)]
    items = []
    for input_name in names:
        item = unreal.CustomInput()
        item.set_editor_property("input_name", input_name)
        items.append(item)
    shader.set_editor_property("inputs", items)
    y = 0

    def connect(expression, output, input_name):
        if not library.connect_material_expressions(expression, output, shader, input_name):
            raise RuntimeError(f"Could not connect {input_name}")

    scene = library.create_material_expression(material, unreal.MaterialExpressionSceneTexture, -800, y)
    scene.set_editor_property("scene_texture_id", unreal.SceneTextureId.PPI_POST_PROCESS_INPUT0)
    connect(scene, "Color", "Scene")
    y += 150
    screen = library.create_material_expression(material, unreal.MaterialExpressionScreenPosition, -800, y)
    connect(screen, "ViewportUV", "UV")
    for scalar, default in (("Count", 0.0), ("Alpha", 36.0 / 255.0)):
        y += 120
        p = library.create_material_expression(material, unreal.MaterialExpressionScalarParameter, -800, y)
        p.set_editor_property("parameter_name", scalar)
        p.set_editor_property("default_value", default)
        connect(p, "", scalar)
    for vector in [f"A{i}" for i in range(PASSES)] + [f"B{i}" for i in range(PASSES)]:
        y += 120
        p = library.create_material_expression(material, unreal.MaterialExpressionVectorParameter, -800, y)
        p.set_editor_property("parameter_name", vector)
        # RGBA: the shader reads each pass corner pair as a float4 (the default output is RGB).
        connect(p, "RGBA", vector)
    library.connect_material_property(shader, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    library.recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material, False)
    unreal.log(f"{PATH} made")


main()
