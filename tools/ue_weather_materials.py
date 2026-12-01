"""Makes the post process material the weather host draws the rain grain and the heat haze with
(Source/SaUnreal/Private/SaBootstrapWeatherFx.cpp, docs/notes/weather-fx.ru.md).

CPostEffects::Render draws, after the colour filter and the speed blur:
  - Grain(counter / 4): a 256 x 256 grey noise texture over the screen, white times the noise,
    source alpha over inverse source alpha, tiled (u up to 2 * width / 640, v by the aspect);
  - HeatHazeFX: up to 180 quads, each a rectangle of the frame copy (taken after the grain)
    drawn shifted over the frame, white with one alpha, source alpha over inverse source alpha.
The material repeats both on the display-encoded scene colour after tonemapping (blendable
priority 1, after M_GtaColourFilter's 0):

    /Game/SaMaterials/World/M_GtaWeatherPost
        GrainTex (texture), GrainAlpha, GrainScale (rg)
        HazeTex (texture: column k row 0 the screen rectangle x0 y0 x1 y1, row 1 the frame copy's
        rectangle u0 v0 u1 v1, both 0..1), HazeCount, HazeAlpha

The host adds an instance to the level's post process volumes; with GrainAlpha 0 and HazeCount 0
it changes nothing. Run in the main checkout (it changes Content/); the asset is rebuilt each run:
    tools\\run_content_scripts.ps1 ue_weather_materials.py
"""
import unreal

PATH = "/Game/SaMaterials/World/M_GtaWeatherPost"
SHADER = """
float2 S = UV;
float3 C = saturate(SceneTextureLookup(ViewportUVToBufferUV(S), 14, true).rgb);
float g = GrainTex.SampleLevel(GrainTexSampler, S * GrainScale.xy, 0).r;
C = lerp(C, float3(g, g, g), GrainAlpha);
float3 R = C;
int n = (int)(HazeCount + 0.5);
for (int k = 0; k < 180; ++k)
{
    if (k >= n) break;
    float4 d = HazeTex.Load(int3(k, 0, 0));
    float4 s = HazeTex.Load(int3(k, 1, 0));
    if (S.x >= d.x && S.x < d.z && S.y >= d.y && S.y < d.w)
    {
        float2 t = (S - d.xy) / max(d.zw - d.xy, float2(1e-6, 1e-6));
        float2 src = lerp(s.xy, s.zw, t);
        float3 F = saturate(SceneTextureLookup(ViewportUVToBufferUV(src), 14, true).rgb);
        float gs = GrainTex.SampleLevel(GrainTexSampler, src * GrainScale.xy, 0).r;
        F = lerp(F, float3(gs, gs, gs), GrainAlpha);
        R = lerp(R, F, HazeAlpha);
    }
}
return R;
"""


def main():
    if unreal.EditorAssetLibrary.does_asset_exist(PATH):
        unreal.EditorAssetLibrary.delete_asset(PATH)
    library = unreal.MaterialEditingLibrary
    folder, name = PATH.rsplit("/", 1)
    material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        name, folder, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("material_domain", unreal.MaterialDomain.MD_POST_PROCESS)
    material.set_editor_property("blendable_location", unreal.BlendableLocation.BL_SCENE_COLOR_AFTER_TONEMAPPING)
    material.set_editor_property("blendable_priority", 1)
    shader = library.create_material_expression(material, unreal.MaterialExpressionCustom, -300, 0)
    shader.set_editor_property("code", SHADER)
    shader.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    names = ["Scene", "UV", "GrainTex", "GrainAlpha", "GrainScale", "HazeTex", "HazeCount", "HazeAlpha"]
    items = []
    for input_name in names:
        item = unreal.CustomInput()
        item.set_editor_property("input_name", input_name)
        items.append(item)
    shader.set_editor_property("inputs", items)

    def connect(expression, output, input_name):
        if not library.connect_material_expressions(expression, output, shader, input_name):
            raise RuntimeError(f"Could not connect {input_name}")

    y = 0
    scene = library.create_material_expression(material, unreal.MaterialExpressionSceneTexture, -800, y)
    scene.set_editor_property("scene_texture_id", unreal.SceneTextureId.PPI_POST_PROCESS_INPUT0)
    connect(scene, "Color", "Scene")
    y += 150
    screen = library.create_material_expression(material, unreal.MaterialExpressionScreenPosition, -800, y)
    connect(screen, "ViewportUV", "UV")
    white = unreal.load_asset("/Engine/EngineResources/WhiteSquareTexture")
    for texture in ("GrainTex", "HazeTex"):
        y += 150
        p = library.create_material_expression(material, unreal.MaterialExpressionTextureObjectParameter, -800, y)
        p.set_editor_property("parameter_name", texture)
        if white:
            p.set_editor_property("texture", white)
        connect(p, "", texture)
    for scalar in ("GrainAlpha", "HazeCount", "HazeAlpha"):
        y += 120
        p = library.create_material_expression(material, unreal.MaterialExpressionScalarParameter, -800, y)
        p.set_editor_property("parameter_name", scalar)
        p.set_editor_property("default_value", 0.0)
        connect(p, "", scalar)
    y += 120
    p = library.create_material_expression(material, unreal.MaterialExpressionVectorParameter, -800, y)
    p.set_editor_property("parameter_name", "GrainScale")
    p.set_editor_property("default_value", unreal.LinearColor(1.0, 1.0, 0.0, 0.0))
    connect(p, "RGB", "GrainScale")
    library.connect_material_property(shader, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    library.recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material, False)
    unreal.log(f"{PATH} made")


main()
