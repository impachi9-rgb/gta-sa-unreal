"""Makes the soft stencil shadow material (Source/SaUnreal/Private/SaBootstrapStencilShadows.cpp).

Not in the executable (bug 322, docs/adr/0173-soft-stencil-shadows.ru.md, graphics option
"Soft shadows"). CStencilShadows::RenderStencilShadows (0x7113B0) darkens the frame by
CRGBA(0, 0, 0, (strength * 50) >> 8) wherever the stencil counts a shadow volume, a hard edge.
With soft shadows the host's shade pass only resets the stencil, and this post process material
darkens the scene colour by the same alpha times a softened copy of that screen:

    /Game/SaMaterials/Shadows/M_GtaStencilShadow_Soft
        ShadowMask   the host's mask (1 where the stencil counted a volume), view pixels
        ShadowReach  per pixel, the nearest reach along the light of a volume face behind the
                     scene there (metres from the shadow mesh; 1000 where none)
        ShadeAlpha   the executable's alpha / 255
        PenumbraBase, PenumbraPerMetre  the penumbra's width in metres: base + per metre of reach
        PenumbraMaxPixels               its largest half width, in pixels at 1080 lines

Like a PCSS filter on the mask: a ring of taps finds the shadow's pixels near this one and the
mean of their reach (how far the shadow falls from its caster); the penumbra's width follows it,
projected to pixels at this pixel's depth; a disc of taps of that radius averages the mask. Taps
whose depth leaves this pixel's plane (from its depth gradient) are skipped, so the shadow does
not bleed across depth discontinuities. Pixels with only lit or only shadowed taps on the ring
keep the hard value (most of the screen: no disc).

Blendable location before depth of field: the scene colour in the same linear space the shade
pass darkened, but after the translucent pass (as RenderStencilShadows runs after the alpha
lists and the water in Game::RenderScene).

Run through the editor's Python commandlet in the main checkout (it changes Content/); it is
idempotent:
    tools\\run_content_scripts.ps1 ue_stencil_shadow_materials.py
"""
import unreal

PATH = "/Game/SaMaterials/Shadows/M_GtaStencilShadow_Soft"

SHADER = """
float2 Size = ResolvedView.ViewSizeAndInvSize.xy;
float2 Inv = ResolvedView.ViewSizeAndInvSize.zw;
int2 Last = int2(Size) - 1;
int2 P = clamp(int2(UV * Size), int2(0, 0), Last);
#define SA_Q(Q) clamp(Q, int2(0, 0), Last)
#define SA_DEPTH(Q) SceneTextureLookup(ViewportUVToBufferUV((float2(SA_Q(Q)) + 0.5) * Inv), 1, false).r
#define SA_MASK(Q) Mask.Load(int3(SA_Q(Q), 0)).r
#define SA_REACH(Q) Reach.Load(int3(SA_Q(Q), 0)).r
float3 C = Scene.rgb;
float Centre = SA_MASK(P);
float Z = SA_DEPTH(P);
// Pixels per centimetre at this depth; the radii are in pixels of the view.
float PixelsPerCm = ResolvedView.ViewToClip[0][0] * 0.5 * Size.x / max(Z, 1.0);
float MaxRadius = MaxPixels * Size.y / 1080.0;
// The depth plane through this pixel: the smaller one-sided difference on each axis.
float Zx1 = SA_DEPTH(P + int2(1, 0)), Zx0 = SA_DEPTH(P - int2(1, 0));
float Zy1 = SA_DEPTH(P + int2(0, 1)), Zy0 = SA_DEPTH(P - int2(0, 1));
float Gx = abs(Zx1 - Z) < abs(Z - Zx0) ? Zx1 - Z : Z - Zx0;
float Gy = abs(Zy1 - Z) < abs(Z - Zy0) ? Zy1 - Z : Z - Zy0;
float Tolerance = 0.01 * Z + 3.0;
// Blocker search: 12 taps on two rings at the widest radius.
float Search = min(MaxRadius, (Base + PerMetre * 10.0) * 100.0 * PixelsPerCm * 0.5);
float ReachSum = 0.0, ReachCount = 0.0, Lowest = Centre, Highest = Centre;
if (Centre > 0.5 && SA_REACH(P) < 999.0)
{
    ReachSum += SA_REACH(P);
    ReachCount += 1.0;
}
[unroll] for (int K = 0; K < 12; ++K)
{
    float A = K * 0.5235988;
    float2 D = float2(cos(A), sin(A)) * Search * ((K & 1) ? 0.5 : 1.0);
    int2 Q = P + int2(round(D));
    if (abs(SA_DEPTH(Q) - (Z + Gx * D.x + Gy * D.y)) > Tolerance)
    {
        continue;
    }
    float M = SA_MASK(Q);
    Lowest = min(Lowest, M);
    Highest = max(Highest, M);
    float R = SA_REACH(Q);
    if (M > 0.5 && R < 999.0)
    {
        ReachSum += R;
        ReachCount += 1.0;
    }
}
float Soft = Centre;
if (Highest > Lowest && ReachCount > 0.0)
{
    float Width = (Base + PerMetre * (ReachSum / ReachCount)) * 100.0;
    float Radius = min(MaxRadius, Width * PixelsPerCm * 0.5);
    if (Radius >= 0.75)
    {
        // 16 taps of a Vogel disc of that radius, the centre counted once more.
        float Sum = Centre, Count = 1.0;
        [unroll] for (int K = 0; K < 16; ++K)
        {
            float A = K * 2.3999632;
            float2 D = float2(cos(A), sin(A)) * Radius * sqrt((K + 0.5) / 16.0);
            int2 Q = P + int2(round(D));
            if (abs(SA_DEPTH(Q) - (Z + Gx * D.x + Gy * D.y)) > Tolerance)
            {
                continue;
            }
            Sum += SA_MASK(Q);
            Count += 1.0;
        }
        Soft = Sum / Count;
    }
}
#undef SA_Q
#undef SA_DEPTH
#undef SA_MASK
#undef SA_REACH
return C * (1.0 - Alpha * Soft);
"""


def main():
    lib = unreal.MaterialEditingLibrary
    if unreal.EditorAssetLibrary.does_asset_exist(PATH):
        material = unreal.EditorAssetLibrary.load_asset(PATH)
        lib.delete_all_material_expressions(material)
    else:
        folder, name = PATH.rsplit("/", 1)
        material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            name, folder, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("material_domain", unreal.MaterialDomain.MD_POST_PROCESS)
    material.set_editor_property("blendable_location", unreal.BlendableLocation.BL_SCENE_COLOR_BEFORE_DOF)
    shader = lib.create_material_expression(material, unreal.MaterialExpressionCustom, -300, 0)
    shader.set_editor_property("code", SHADER)
    shader.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    names = ["Scene", "Depth", "UV", "Mask", "Reach", "Alpha", "Base", "PerMetre", "MaxPixels"]
    items = []
    for input_name in names:
        item = unreal.CustomInput()
        item.set_editor_property("input_name", input_name)
        items.append(item)
    shader.set_editor_property("inputs", items)

    def connect(expression, output, input_name):
        if not lib.connect_material_expressions(expression, output, shader, input_name):
            raise RuntimeError(f"Could not connect {input_name}")

    y = 0
    scene = lib.create_material_expression(material, unreal.MaterialExpressionSceneTexture, -800, y)
    scene.set_editor_property("scene_texture_id", unreal.SceneTextureId.PPI_POST_PROCESS_INPUT0)
    connect(scene, "Color", "Scene")
    y += 150
    # The scene depth input makes the material read the depth texture SceneTextureLookup samples.
    depth = lib.create_material_expression(material, unreal.MaterialExpressionSceneTexture, -800, y)
    depth.set_editor_property("scene_texture_id", unreal.SceneTextureId.PPI_SCENE_DEPTH)
    connect(depth, "Color", "Depth")
    y += 150
    screen = lib.create_material_expression(material, unreal.MaterialExpressionScreenPosition, -800, y)
    connect(screen, "ViewportUV", "UV")
    for texture_name, input_name in (("ShadowMask", "Mask"), ("ShadowReach", "Reach")):
        y += 150
        texture = lib.create_material_expression(material, unreal.MaterialExpressionTextureObjectParameter, -800, y)
        texture.set_editor_property("parameter_name", texture_name)
        texture.set_editor_property("texture", unreal.load_asset("/Engine/EngineResources/Black"))
        texture.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
        connect(texture, "", input_name)
    for parameter, input_name, default in (("ShadeAlpha", "Alpha", 0.0), ("PenumbraBase", "Base", 0.02),
                                           ("PenumbraPerMetre", "PerMetre", 0.03), ("PenumbraMaxPixels", "MaxPixels", 16.0)):
        y += 120
        p = lib.create_material_expression(material, unreal.MaterialExpressionScalarParameter, -800, y)
        p.set_editor_property("parameter_name", parameter)
        p.set_editor_property("default_value", default)
        connect(p, "", input_name)
    lib.connect_material_property(shader, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    lib.recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material, False)
    unreal.log(f"{PATH} saved")


main()
