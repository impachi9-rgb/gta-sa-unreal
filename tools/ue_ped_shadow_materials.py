"""Creates the ped shadow materials the host draws with (Source/SaUnreal/Private/SaBootstrapPedShadows.cpp).

CShadows::RenderStoredShadows casts each stored shadow's quad onto the world's collision
triangles under it (CShadows::CastShadowEntityXY, 0x7086B0): triangles whose normal has |z| above
0.1 (0x858B1C) and that reach into the height from the shadow's position down by its z distance;
texture coordinates (0, 0) at position + front - side, (1, 0) at + front + side, (1, 1) at
- front + side (the clip keeps what lies inside the quad); no fog, no depth writes, clamped
linear texture. The render states of the type (CShadows::SetRenderModeForShadowType, 0x707460):

    M_GtaPedShadow_Blob      SHADOW_DEFAULT: source alpha over inverse source alpha; the vertex
                             colour and alpha are the shadow's intensity (shad_ped)
    M_GtaPedShadow_RealTime  SHADOW_INVCOLOR: the frame times one minus the source colour; the
                             texture is the shadow camera's inverted render of the ped

The host draws a box around each shadow with one of these: the material rebuilds the scene point
behind each pixel from the scene depth, keeps the box's back faces only (one fragment a pixel,
also with the camera inside the box), and applies the executable's clip and coordinates per pixel
instead of per triangle (a deviation: a triangle reaching into the height range is drawn whole in
the executable, here only its part inside the range). The real-time texture is the host's
orthographic depth capture of the ped (128 x 128, CShadowCamera::Create(7)). M_GtaPedShadow_Blur,
drawn by the host into a 64 x 64 target, does what CRealTimeShadow::Update does with it
(CRealTimeShadow::Create(true, 4, true)): CShadowCamera::RasterResample (0x706070) to 64 pixels
(bilinear at the corner shared by each 2 x 2 block: their mean), then four RasterBlur passes
(0x706170): each draws the raster onto the other at +1 / width and back at 0, which with D3D9's
pixel centres samples between two texels each time, together the kernel 1 8 28 56 70 56 28 8 1
/ 256 per axis. Then CShadowCamera::DrawBlurryRaster2 (0x706330, m_bDrawMoreBlur) multiplies
the result by the gradient raster (ZERO / SRCCOLOR, linear filter): CRealTimeShadowManager::Init
(0x7067C0) makes it 64 x 64 with MakeGradientRaster (0x705D20), row r holding the grey
ftol(128 + r * (64 - 128) / 64) = 128 - r (0x8D5218, 0x8D521C), so output row y samples between
rows y - 1 and y (clamped like the blur): (128.5 - y) / 255, 128 / 255 at row 0. The shadow is
two to four times lighter than without it, as the original's frame shows (bug 104). The 8-bit
rounding of each pass is not done (docs/notes/ped-shadows.ru.md). The border
texels of the capture count as empty (DrawBorderAroundTexture). Colours stay in the display's
byte space (tools/ue_display_space.py), as D3D9 blends them.

CastShadowEntityXY casts onto buildings only: pixels of peds (custom stencil 1, set by the host
on every ped mesh; r.CustomDepth=3) are left out, so a ped's shadow no longer darkens its own
body (bug 80). The host marks the cars a ped shadow's box reaches the same way (bug 248): the
executable casts these shadows from the sector's building list, never onto a vehicle.

Run through the editor's Python commandlet in the main checkout (it changes Content/); it is
idempotent:
    UnrealEditor-Cmd SaUnreal.uproject -run=pythonscript -script=tools/ue_ped_shadow_materials.py -unattended -nosplash -nullrhi
"""
import unreal

FOLDER = "/Game/SaMaterials/Shadows"
BLOB = f"{FOLDER}/M_GtaPedShadow_Blob"
REAL_TIME = f"{FOLDER}/M_GtaPedShadow_RealTime"
BLUR = f"{FOLDER}/M_GtaPedShadow_Blur"

# The scene point behind the pixel, the quad's coordinates and the executable's clip. Returns
# (u, v, inside, unused).
CLIP = """
float3 ScenePos = CameraPos + (WorldPos - CameraPos) * (SceneDepth / max(PixelDepth, 1e-3));
float3 Rel = ScenePos - Origin;
float U = 0.5 + 0.5 * dot(Rel, Side);
float V = 0.5 - 0.5 * dot(Rel, Front);
float3 Normal = normalize(cross(ddx(ScenePos), ddy(ScenePos)));
float Inside = Parameters.TwoSidedSign < 0.0 ? 1.0 : 0.0;
Inside *= select(and(Stencil > 0.5, Stencil < 1.5), 0.0, 1.0);
Inside *= (U >= 0.0 && U <= 1.0 && V >= 0.0 && V <= 1.0) ? 1.0 : 0.0;
Inside *= (Rel.z >= Range.x && Rel.z <= Range.y) ? 1.0 : 0.0;
Inside *= abs(Normal.z) > 0.1 ? 1.0 : 0.0;
return float4(U, V, Inside, 0.0);
"""

# Bug 248, "Overlapping shadows: Single" (ADR 0168): where a stencil shadow volume already
# darkened the pixel by the factor Shade (1 - its alpha), the ped shadow darkens only by what it
# adds beyond it, so the two together darken like the darker one alone. Mask is the host's copy of
# the stencil shadow's screen (1 inside a volume), read at the pixel. With Shade = 1 (the
# executable's stacking, the host's default) both formulas are the executable's.
STACK = """
float InStencil = Mask.Load(int3(int2(Parameters.SvPosition.xy - ResolvedView.ViewRectMin.xy), 0)).r;
float Stencil = InStencil > 0.5 ? max(Shade, 1e-3) : 1.0;
"""

# SHADOW_DEFAULT: texture times the intensity as colour and as alpha (CastShadowEntityXY's vertex
# colour, AffectColourWithLighting not applied). Returns (colour, opacity).
BLOB_SHADER = STACK + """
float4 T = Texture2DSampleLevel(Tex, TexSampler, saturate(Clip.xy), 0);
float Alpha = Clip.z * Intensity * T.a;
return float4(Intensity * T.rgb, max(0.0, 1.0 - (1.0 - Alpha) / Stencil));
"""

# SHADOW_INVCOLOR: the multiplier of the frame, one minus intensity times the blurred picture
# (the host's 64 px target, sampled linearly as rwFILTERLINEAR does).
REAL_TIME_SHADER = STACK + """
float Coverage = Texture2DSampleLevel(Tex, TexSampler, saturate(Clip.xy), 0).r;
return min(1.0, (1.0 - Clip.z * Intensity * Coverage) / Stencil);
"""

# RasterResample to 64 px and four RasterBlur passes of the 128 px depth capture: the output
# texel's coverage. Texels outside the raster clamp to its edge (rwTEXTUREADDRESSCLAMP).
BLUR_SHADER = """
int2 P = clamp(int2(floor(saturate(UV) * 64.0)), int2(0, 0), int2(63, 63));
const float W[9] = {1.0, 8.0, 28.0, 56.0, 70.0, 56.0, 28.0, 8.0, 1.0};
float Sum = 0.0;
for (int J = -4; J <= 4; ++J)
{
    for (int I = -4; I <= 4; ++I)
    {
        int2 T = clamp(P + int2(I, J), int2(0, 0), int2(63, 63));
        float Block = 0.0;
        for (int B = 0; B < 4; ++B)
        {
            int2 Q = T * 2 + int2(B % 2, B / 2);
            bool Border = Q.x == 0 || Q.y == 0 || Q.x == 127 || Q.y == 127;
            float Depth = Tex.Load(int3(Q, 0)).r;
            Block += (!Border && Depth < 100000.0) ? 0.25 : 0.0;
        }
        Sum += W[I + 4] * W[J + 4] * Block;
    }
}
// DrawBlurryRaster2: times MakeGradientRaster's row grey, sampled between rows P.y - 1 and P.y.
float Gradient = P.y == 0 ? 128.0 : 128.5 - float(P.y);
return Sum / 65536.0 * (Gradient / 255.0);
"""


def connect(source, output, target, target_input):
    if not unreal.MaterialEditingLibrary.connect_material_expressions(source, output, target, target_input):
        raise RuntimeError(f"Could not connect {output} to {target_input}")


def custom(material, code, output_type, names, x, y):
    node = unreal.MaterialEditingLibrary.create_material_expression(material, unreal.MaterialExpressionCustom, x, y)
    node.set_editor_property("code", code)
    node.set_editor_property("output_type", output_type)
    inputs = []
    for name in names:
        item = unreal.CustomInput()
        item.set_editor_property("input_name", name)
        inputs.append(item)
    node.set_editor_property("inputs", inputs)
    return node


def vector(material, name, x, y):
    node = unreal.MaterialEditingLibrary.create_material_expression(material, unreal.MaterialExpressionVectorParameter, x, y)
    node.set_editor_property("parameter_name", name)
    return node


def scalar(material, name, value, x, y):
    node = unreal.MaterialEditingLibrary.create_material_expression(material, unreal.MaterialExpressionScalarParameter, x, y)
    node.set_editor_property("parameter_name", name)
    node.set_editor_property("default_value", value)
    return node


def build(path, real_time):
    lib = unreal.MaterialEditingLibrary
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        material = unreal.EditorAssetLibrary.load_asset(path)
        lib.delete_all_material_expressions(material)
    else:
        folder, name = path.rsplit("/", 1)
        material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            name, folder, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MODULATE if real_time else unreal.BlendMode.BLEND_TRANSLUCENT)
    material.set_editor_property("two_sided", True)
    material.set_editor_property("disable_depth_test", True)
    for name, value in (("apply_fogging", False), ("use_translucency_vertex_fog", False), ("writes_velocity", False)):
        try:
            material.set_editor_property(name, value)
        except Exception as error:  # property names differ between engine versions
            unreal.log_warning(f"{path}: {name} not set ({error})")

    world = lib.create_material_expression(material, unreal.MaterialExpressionWorldPosition, -1400, -300)
    camera = lib.create_material_expression(material, unreal.MaterialExpressionCameraPositionWS, -1400, -200)
    scene_depth = lib.create_material_expression(material, unreal.MaterialExpressionSceneDepth, -1400, -100)
    pixel_depth = lib.create_material_expression(material, unreal.MaterialExpressionPixelDepth, -1400, 0)
    stencil = lib.create_material_expression(material, unreal.MaterialExpressionSceneTexture, -1400, 700)
    stencil.set_editor_property("scene_texture_id", unreal.SceneTextureId.PPI_CUSTOM_STENCIL)
    origin = vector(material, "ShadowOrigin", -1400, 100)
    side = vector(material, "ShadowSide", -1400, 250)
    front = vector(material, "ShadowFront", -1400, 400)
    height = vector(material, "ShadowRange", -1400, 550)
    clip = custom(material, CLIP, unreal.CustomMaterialOutputType.CMOT_FLOAT4,
                  ("WorldPos", "CameraPos", "SceneDepth", "PixelDepth", "Origin", "Side", "Front", "Range", "Stencil"),
                  -1000, 0)
    connect(world, "", clip, "WorldPos")
    connect(camera, "", clip, "CameraPos")
    connect(scene_depth, "", clip, "SceneDepth")
    connect(pixel_depth, "", clip, "PixelDepth")
    connect(origin, "", clip, "Origin")
    connect(side, "", clip, "Side")
    connect(front, "", clip, "Front")
    connect(height, "", clip, "Range")
    connect(stencil, "Color", clip, "Stencil")

    texture = lib.create_material_expression(material, unreal.MaterialExpressionTextureObjectParameter, -1000, 300)
    texture.set_editor_property("parameter_name", "ShadowTexture")
    texture.set_editor_property("texture", unreal.load_asset("/Engine/EngineResources/WhiteSquareTexture"))
    # shad_ped is loaded without the sRGB decode (byte space); the capture is a float depth.
    texture.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    intensity = scalar(material, "ShadowIntensity", 0.0, -1000, 450)
    mask = lib.create_material_expression(material, unreal.MaterialExpressionTextureObjectParameter, -1000, 550)
    mask.set_editor_property("parameter_name", "ShadowStackMask")
    mask.set_editor_property("texture", unreal.load_asset("/Engine/EngineResources/WhiteSquareTexture"))
    mask.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    shade = scalar(material, "StencilShade", 1.0, -1000, 700)
    names = ("Clip", "Tex", "Intensity", "Mask", "Shade")
    if real_time:
        shader = custom(material, REAL_TIME_SHADER, unreal.CustomMaterialOutputType.CMOT_FLOAT1, names, -600, 200)
    else:
        shader = custom(material, BLOB_SHADER, unreal.CustomMaterialOutputType.CMOT_FLOAT4, names, -600, 200)
    connect(clip, "", shader, "Clip")
    connect(texture, "", shader, "Tex")
    connect(intensity, "", shader, "Intensity")
    connect(mask, "", shader, "Mask")
    connect(shade, "", shader, "Shade")
    if real_time:
        lib.connect_material_property(shader, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    else:
        colour = lib.create_material_expression(material, unreal.MaterialExpressionComponentMask, -300, 150)
        colour.set_editor_property("r", True)
        colour.set_editor_property("g", True)
        colour.set_editor_property("b", True)
        colour.set_editor_property("a", False)
        connect(shader, "", colour, "")
        opacity = lib.create_material_expression(material, unreal.MaterialExpressionComponentMask, -300, 300)
        for channel in ("r", "g", "b"):
            opacity.set_editor_property(channel, False)
        opacity.set_editor_property("a", True)
        connect(shader, "", opacity, "")
        lib.connect_material_property(colour, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
        lib.connect_material_property(opacity, "", unreal.MaterialProperty.MP_OPACITY)
    lib.recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material, False)
    unreal.log(f"{path} saved")


def build_blur(path):
    """The resample and blur pass the host draws into each 64 px target (DrawMaterialToRenderTarget)."""
    lib = unreal.MaterialEditingLibrary
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        material = unreal.EditorAssetLibrary.load_asset(path)
        lib.delete_all_material_expressions(material)
    else:
        folder, name = path.rsplit("/", 1)
        material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            name, folder, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    uv = lib.create_material_expression(material, unreal.MaterialExpressionTextureCoordinate, -1000, 0)
    texture = lib.create_material_expression(material, unreal.MaterialExpressionTextureObjectParameter, -1000, 200)
    texture.set_editor_property("parameter_name", "Capture")
    texture.set_editor_property("texture", unreal.load_asset("/Engine/EngineResources/WhiteSquareTexture"))
    texture.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    shader = custom(material, BLUR_SHADER, unreal.CustomMaterialOutputType.CMOT_FLOAT1, ("UV", "Tex"), -600, 100)
    connect(uv, "", shader, "UV")
    connect(texture, "", shader, "Tex")
    lib.connect_material_property(shader, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    lib.recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material, False)
    unreal.log(f"{path} saved")


def main():
    build(BLOB, False)
    build(REAL_TIME, True)
    build_blur(BLUR)


main()
