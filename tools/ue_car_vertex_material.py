"""Creates /Game/SaMaterials/Peds/M_GtaCarVertex and M_GtaCarVertex_Alpha, the materials of
vehicles lit per vertex on the GPU (opaque and alpha-blended materials of the model).

Run with the Python commandlet: UnrealEditor-Cmd SaUnreal.uproject -run=pythonscript
-script=tools/ue_car_vertex_material.py -unattended -nop4 -NullRHI (the script path must have
no spaces: copy the script to such a folder first).

The material draws what CCustomCarEnvMapPipeline::CustomPipeRenderCB (0x5D9900) hands to
fixed-function Direct3D 9 (sa::CarEnvMap, docs/notes/car-envmap.ru.md):

- vertex stage, as D3D lights a vertex with the D3DMATERIAL9 of 0x5DA790: the material colour
  times (ambient lights * surface ambient * (1 + light 1's ambient) + surface diffuse *
  (directional * max(N . -at, 0) + the extra directional lights of CPointLights, the same way, +
  light 1's diffuse * max(N . L, 0))), clamped; on a material with a highlight the extra light
  RenderWare gave Direct3D index 1 is left out (g_GameLight took its place,
  docs/notes/point-lights.ru.md); light 1 is
  g_GameLight (ambient 0.75, diffuse 0.25, specular 0.65), on for materials with a specular
  highlight; its specular is spec * 0.65 * (N . H) ^ power with H = normalise(L + (0, 0, -1))
  in view space (D3DRS_LOCALVIEWER off), clamped; both are interpolated across the triangle;
- stage 1 coordinates: EnvCam takes the view-space normal through the texture transform
  (scale, the translation in the third row, projected: divided by the normal's z per pixel),
  EnvWave UV set 1 plus the scroll;
- no culling: CVehicle::SetupRender draws both sides of the vehicle's triangles;
- pixel stage: texture * diffuse, then the wave blended in by its alpha (BLENDFACTORALPHA) or
  the camera reflection added times its grey (MULTIPLYADD), then + specular, then the world's
  linear fog; the result stays in the display's byte space (tools/ue_display_space.py).

The executable draws a vehicle's alpha atomics with the same pipeline and lights: CVisibilityPlugins
only sorts them and blends them (docs/notes/vehicle-lighting.ru.md). M_GtaCarVertex_Alpha is the
same graph, translucent: its opacity is the texture's alpha times the material colour's (the
D3DMATERIAL9 diffuse alpha of 0x5DA790, the lit vertex's alpha), and it reads the second UV set
from UV 3, because UV 1 and 2 of those sections keep the night colour pair of M_GtaWorld_Alpha,
the material older hosts draw them with.

M_GtaCarVertex_AlphaTest is the alpha graph, masked: the executable keeps z writes on for a
vehicle's alpha atomics (nothing in CRenderer::RenderOneNonRoad 0x553260 or
CVisibilityPlugins::RenderAlphaAtomics 0x733E90 turns them off), while a translucent Unreal
material writes no depth and, two-sided, draws a BMX tyre's inner faces over the outer ones
(docs/bugs.ru.md, 34). The host gives it the materials whose alpha has one bit (a DXT1 texture,
the colour's alpha 255), for which blending with z writes is an alpha test. The reference is
CRenderer::RenderEverythingBarRoads's 140 (0x553AA0, outside); the pixels that pass it are
opaque, as M_GtaWorld_AlphaTest's (the renderer is deferred only, ADR 0159: no MSAA, no alpha to
coverage; the anti-aliasing smooths the edges). The other alpha materials (glass) stay translucent.

The host sets per vehicle: LightAmbient, LightDirectional, LightAt, GameLight (xyz the light's
direction, Unreal axes), ExtraColour0..5 (rgb, alpha 1 when the light is on), ExtraAt0..5 and
ExtraSkip (x: the slot at Direct3D index 1, -1 for none) when CVehicle::SetupLighting changes them; per material: SurfaceProps
(ambient, diffuse), Specular (spec, power, on), EnvParams (camera grey, wave alpha, camera
mode), EnvTexture; and per frame EnvTransform (scale x, scale y, u, v).
"""
import unreal

MATERIAL = "/Game/SaMaterials/Peds/M_GtaCarVertex"
ALPHA_MATERIAL = "/Game/SaMaterials/Peds/M_GtaCarVertex_Alpha"
TEST_MATERIAL = "/Game/SaMaterials/Peds/M_GtaCarVertex_AlphaTest"
ALPHA_REFERENCE = 140.0 / 255.0
COVERAGE_SHADER = "return Alpha >= Reference ? Reference + Alpha * (1.0 - Reference) : 0.0;"
WORLD_PARAMETERS = "/Game/SaMaterials/World/MPC_GtaWorld"

# Vertex stage: the lit colour in the game's byte space (colours come in linear) and the
# specular grey in alpha.
VERTEX_SHADER = """
float3 ColS = saturate(Colour.rgb);
ColS = select(ColS <= 0.0031308, ColS * 12.92, 1.055 * pow(ColS, 1.0 / 2.4) - 0.055);
float Length = length(Normal);
float3 N = Length > 0.0 ? Normal / Length : float3(0.0, 0.0, 0.0);
float3 Ma = ColS * Ambient.rgb * Surface.x;
float3 Md = ColS * Surface.y;
float AmbientSum = 1.0;
float3 Diffuse = Directional.rgb * max(dot(N, -LightAt.xyz), 0.0);
// CPointLights' extra directional lights (Light::AddAnExtraDirectionalLight), diffuse only; on a
// material with a highlight g_GameLight takes Direct3D light 1 and the extra light that had it.
float Skip = Specular.z > 0.5 ? Extra.x : -1.0;
float4 ExtraColours[6] = {Colour0, Colour1, Colour2, Colour3, Colour4, Colour5};
float4 ExtraAts[6] = {At0, At1, At2, At3, At4, At5};
for (int Slot = 0; Slot < 6; ++Slot)
{
    if (ExtraColours[Slot].a > 0.5 && abs((float)Slot - Skip) > 0.5)
    {
        Diffuse += ExtraColours[Slot].rgb * max(dot(N, -ExtraAts[Slot].xyz), 0.0);
    }
}
float Shine = 0.0;
if (Specular.z > 0.5)
{
    float Towards = dot(N, -GameLight.xyz);
    AmbientSum += 0.75;
    Diffuse += 0.25 * max(Towards, 0.0);
    float3 Half = float3(0.0, 0.0, -1.0) - GameLightView;
    float HalfLength = length(Half);
    float ViewLength = length(NormalView);
    if (Towards > 0.0 && HalfLength > 0.0 && ViewLength > 0.0)
    {
        float Facing = dot(NormalView / ViewLength, Half / HalfLength);
        if (Facing > 0.0)
        {
            Shine = saturate(Specular.x * 0.65 * pow(Facing, Specular.y));
        }
    }
}
return float4(saturate(Ma * AmbientSum + Md * Diffuse), Shine);
"""

# Vertex stage: stage 1's coordinates before the projection divide.
ENV_SHADER = """
if (Params.z > 0.5)
{
    return float3(NormalView.x * Transform.x + NormalView.z * Transform.z,
        NormalView.y * Transform.y + NormalView.z * Transform.w, NormalView.z);
}
return float3(Uv.x + Transform.z, Uv.y + Transform.w, 1.0);
"""

# Pixel stage: D3DTTFF_PROJECTED divides by the last coordinate.
ENV_UV_SHADER = """
float Q = abs(Uvq.z) < 1e-6 ? 1e-6 : Uvq.z;
return Uvq.xy / Q;
"""

# Pixel stage: the texture stages, the specular add, fog; display bytes out.
PIXEL_SHADER = """
float3 TexS = saturate(Tex.rgb);
TexS = select(TexS <= 0.0031308, TexS * 12.92, 1.055 * pow(TexS, 1.0 / 2.4) - 0.055);
float3 EnvS = saturate(Env.rgb);
EnvS = select(EnvS <= 0.0031308, EnvS * 12.92, 1.055 * pow(EnvS, 1.0 / 2.4) - 0.055);
float3 Result = saturate(TexS * saturate(Light.rgb));
Result = lerp(Result, EnvS, saturate(Params.y));
Result = saturate(Result + EnvS * saturate(Params.x));
Result = saturate(Result + saturate(Light.a));
float FogFactor = saturate((FarClip - Depth) / max(FarClip - FogStart, 1e-4));
Result = lerp(saturate(FogColour.rgb), Result, FogFactor);
return Result;
"""


def connect(source, output, target, target_input):
    if not unreal.MaterialEditingLibrary.connect_material_expressions(source, output, target, target_input):
        raise RuntimeError(f"Could not connect {output} to {target_input}")


def custom(lib, material, code, names, x, y, output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3):
    node = lib.create_material_expression(material, unreal.MaterialExpressionCustom, x, y)
    node.set_editor_property("code", code)
    node.set_editor_property("output_type", output_type)
    inputs = []
    for input_name in names:
        item = unreal.CustomInput()
        item.set_editor_property("input_name", input_name)
        inputs.append(item)
    node.set_editor_property("inputs", inputs)
    return node


def vector_parameter(lib, material, name, default, x, y):
    node = lib.create_material_expression(material, unreal.MaterialExpressionVectorParameter, x, y)
    node.set_editor_property("parameter_name", name)
    node.set_editor_property("default_value", default)
    return node


def to_view(lib, material, source, output, x, y):
    node = lib.create_material_expression(material, unreal.MaterialExpressionTransform, x, y)
    node.set_editor_property("transform_source_type", unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD)
    node.set_editor_property("transform_type", unreal.MaterialVectorCoordTransform.TRANSFORM_VIEW)
    connect(source, output, node, "")
    return node


def build(path, blended, tested=False):
    lib = unreal.MaterialEditingLibrary
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        material = unreal.EditorAssetLibrary.load_asset(path)
        lib.delete_all_material_expressions(material)
    else:
        folder, name = path.rsplit("/", 1)
        material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            name, folder, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED if tested else
                                 unreal.BlendMode.BLEND_TRANSLUCENT if blended else unreal.BlendMode.BLEND_OPAQUE)
    if tested:
        material.set_editor_property("opacity_mask_clip_value", ALPHA_REFERENCE)
        # Deferred only (ADR 0159): alpha to coverage is a forward + MSAA feature (MaterialTemplate.ush,
        # MATERIALBLENDING_MASKED_USING_COVERAGE needs FORWARD_SHADING), so the mask is a plain alpha
        # test and the anti-aliasing smooths its edges. Off, so a re-run clears the old flag.
        material.set_editor_property("use_alpha_to_coverage", False)
    # CVehicle::SetupRender (0x6D64F0) sets rwRENDERSTATECULLMODE to rwCULLMODECULLNONE for the
    # whole vehicle (CVehicle::ResetAfterRender restores back-face culling): both sides of every
    # triangle are drawn, lit with the same vertex normal. The BMX tyres face inwards and are
    # seen only that way (docs/bugs.ru.md, 34). The lighting runs in the vertex stage, so the
    # back faces are not relit with a flipped normal.
    material.set_editor_property("two_sided", True)
    collection = unreal.EditorAssetLibrary.load_asset(WORLD_PARAMETERS)
    white = unreal.load_asset("/Engine/EngineResources/WhiteSquareTexture")

    colour = vector_parameter(lib, material, "BaseColorFactor", unreal.LinearColor(1, 1, 1, 1), -1500, -100)
    ambient = vector_parameter(lib, material, "LightAmbient", unreal.LinearColor(1, 1, 1, 0), -1500, 50)
    directional = vector_parameter(lib, material, "LightDirectional", unreal.LinearColor(0, 0, 0, 0), -1500, 200)
    light_at = vector_parameter(lib, material, "LightAt", unreal.LinearColor(0, 0, -1, 0), -1500, 350)
    surface = vector_parameter(lib, material, "SurfaceProps", unreal.LinearColor(1, 1, 0, 0), -1500, 500)
    game_light = vector_parameter(lib, material, "GameLight", unreal.LinearColor(0, 0, -1, 0), -1500, 650)
    specular = vector_parameter(lib, material, "Specular", unreal.LinearColor(0, 0, 0, 0), -1500, 800)
    env_transform = vector_parameter(lib, material, "EnvTransform", unreal.LinearColor(1, 1, 0, 0), -1500, 950)
    env_params = vector_parameter(lib, material, "EnvParams", unreal.LinearColor(0, 0, 0, 0), -1500, 1100)
    normal = lib.create_material_expression(material, unreal.MaterialExpressionVertexNormalWS, -1500, 1250)
    normal_view = to_view(lib, material, normal, "", -1250, 1250)
    game_light_view = to_view(lib, material, game_light, "RGB", -1250, 650)

    extra_names = tuple(f"Colour{i}" for i in range(6)) + tuple(f"At{i}" for i in range(6)) + ("Extra",)
    lit = custom(lib, material, VERTEX_SHADER, ("Colour", "Normal", "NormalView", "Ambient", "Directional", "LightAt",
                                                "Surface", "GameLight", "GameLightView", "Specular") + extra_names,
                 -950, 200, unreal.CustomMaterialOutputType.CMOT_FLOAT4)
    for i in range(6):
        connect(vector_parameter(lib, material, f"ExtraColour{i}", unreal.LinearColor(0, 0, 0, 0), -1800, -400 + 100 * i),
                "RGBA", lit, f"Colour{i}")
        connect(vector_parameter(lib, material, f"ExtraAt{i}", unreal.LinearColor(0, 0, -1, 0), -1800, 250 + 100 * i),
                "RGBA", lit, f"At{i}")
    connect(vector_parameter(lib, material, "ExtraSkip", unreal.LinearColor(-1, 0, 0, 0), -1800, 900), "RGBA", lit, "Extra")
    connect(colour, "RGBA", lit, "Colour")
    connect(normal, "", lit, "Normal")
    connect(normal_view, "", lit, "NormalView")
    connect(ambient, "RGBA", lit, "Ambient")
    connect(directional, "RGBA", lit, "Directional")
    connect(light_at, "RGBA", lit, "LightAt")
    connect(surface, "RGBA", lit, "Surface")
    connect(game_light, "RGBA", lit, "GameLight")
    connect(game_light_view, "", lit, "GameLightView")
    connect(specular, "RGBA", lit, "Specular")
    # Computed in the vertex shader and interpolated, as fixed-function lighting is.
    interpolator = lib.create_material_expression(material, unreal.MaterialExpressionVertexInterpolator, -700, 200)
    connect(lit, "", interpolator, "VS")

    uv1 = lib.create_material_expression(material, unreal.MaterialExpressionTextureCoordinate, -1250, 1400)
    uv1.set_editor_property("coordinate_index", 3 if blended else 1)
    env = custom(lib, material, ENV_SHADER, ("NormalView", "Uv", "Transform", "Params"), -950, 1000)
    connect(normal_view, "", env, "NormalView")
    connect(uv1, "", env, "Uv")
    connect(env_transform, "RGBA", env, "Transform")
    connect(env_params, "RGBA", env, "Params")
    env_interpolator = lib.create_material_expression(material, unreal.MaterialExpressionVertexInterpolator, -700, 1000)
    connect(env, "", env_interpolator, "VS")
    env_uv = custom(lib, material, ENV_UV_SHADER, ("Uvq",), -500, 1000, unreal.CustomMaterialOutputType.CMOT_FLOAT2)
    connect(env_interpolator, "PS", env_uv, "Uvq")
    env_texture = lib.create_material_expression(material, unreal.MaterialExpressionTextureSampleParameter2D, -300, 900)
    env_texture.set_editor_property("parameter_name", "EnvTexture")
    env_texture.set_editor_property("texture", white)
    connect(env_uv, "", env_texture, "UVs")

    texture = lib.create_material_expression(material, unreal.MaterialExpressionTextureSampleParameter2D, -900, -300)
    texture.set_editor_property("parameter_name", "BaseColorTexture")
    texture.set_editor_property("texture", white)
    pixel_depth = lib.create_material_expression(material, unreal.MaterialExpressionPixelDepth, -900, 450)
    metres = lib.create_material_expression(material, unreal.MaterialExpressionDivide, -750, 450)
    metres.set_editor_property("const_b", 100.0)
    connect(pixel_depth, "", metres, "A")
    shader = custom(lib, material, PIXEL_SHADER, ("Tex", "Light", "Env", "Params", "Depth", "FogStart", "FarClip",
                                                  "FogColour"), 0, 100)
    connect(texture, "RGBA", shader, "Tex")
    connect(interpolator, "PS", shader, "Light")
    connect(env_texture, "RGBA", shader, "Env")
    connect(env_params, "RGBA", shader, "Params")
    connect(metres, "", shader, "Depth")
    for row, name in enumerate(("FogStart", "FarClip", "FogColour")):
        parameter = lib.create_material_expression(material, unreal.MaterialExpressionCollectionParameter,
                                                   -900, 600 + 100 * row)
        parameter.set_editor_property("collection", collection)
        parameter.set_editor_property("parameter_name", name)
        connect(parameter, "", shader, name)
    lib.connect_material_property(shader, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    if blended:
        # Stage 0's alpha: texture alpha times the lit vertex's (the material colour's) alpha.
        tex_alpha = lib.create_material_expression(material, unreal.MaterialExpressionComponentMask, -300, -450)
        colour_alpha = lib.create_material_expression(material, unreal.MaterialExpressionComponentMask, -300, -350)
        for mask in (tex_alpha, colour_alpha):
            for channel, selected in (("r", False), ("g", False), ("b", False), ("a", True)):
                mask.set_editor_property(channel, selected)
        connect(texture, "RGBA", tex_alpha, "")
        connect(colour, "RGBA", colour_alpha, "")
        opacity = lib.create_material_expression(material, unreal.MaterialExpressionMultiply, -100, -400)
        connect(tex_alpha, "", opacity, "A")
        connect(colour_alpha, "", opacity, "B")
        if tested:
            coverage = lib.create_material_expression(material, unreal.MaterialExpressionCustom, 100, -400)
            coverage.set_editor_property("code", COVERAGE_SHADER)
            coverage.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT1)
            inputs = []
            for input_name in ("Alpha", "Reference"):
                item = unreal.CustomInput()
                item.set_editor_property("input_name", input_name)
                inputs.append(item)
            coverage.set_editor_property("inputs", inputs)
            reference = lib.create_material_expression(material, unreal.MaterialExpressionConstant, -100, -300)
            reference.set_editor_property("r", ALPHA_REFERENCE)
            connect(opacity, "", coverage, "Alpha")
            connect(reference, "", coverage, "Reference")
            lib.connect_material_property(coverage, "", unreal.MaterialProperty.MP_OPACITY_MASK)
        else:
            lib.connect_material_property(opacity, "", unreal.MaterialProperty.MP_OPACITY)
    lib.recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material, False)
    unreal.log(f"{path} saved")


def main():
    build(MATERIAL, False)
    build(ALPHA_MATERIAL, True)
    build(TEST_MATERIAL, True, tested=True)


main()
