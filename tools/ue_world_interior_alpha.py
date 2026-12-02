"""Makes the world parent draw-last models use in interiors (bug 324, FSaWorldStreamer::ApplyInteriorBlend).

CVisibilityPlugins::RenderEntity (0x732B40) tests a draw-last entity's alpha against 100 only while
CGame::currArea (0xB72914) is 0; in an interior the reference is 0, so the pixels blend by their
alpha with z writes on. The port draws draw-last alpha materials with the masked
M_GtaWorld_AlphaTest (tools/ue_world_blend_modes.py), which cannot blend: indoors every pixel above
100/255 was opaque (CJ's painted floor shadows, carlsshadfloor, came out pure black). The blended
M_GtaWorld_Alpha writes no depth and sorts per component, so a draw-last floor drew over the
draw-last table above it.

    /Game/SaMaterials/World/M_GtaWorld_AlphaDither

is a masked copy of M_GtaWorld_Alpha whose mask keeps a pixel where its alpha (texture x material x
prelight x fade, as M_GtaWorld_Alpha blends it) is above a noise moving with the temporal jitter (the
noise of FAR_CLIP_DITHER_SHADER, tools/ue_world_import.py): a share of the pixels equal to the alpha
is drawn, with depth, and the temporal anti-aliasing resolves it to that blend (a deviation: dithered
coverage instead of blending, docs/notes/world-render-bugs.ru.md, "Баг 324"). Without temporal
anti-aliasing the dither shows as a pattern. Without this material the host keeps the alpha test in
interiors and logs it once.

Run in the main checkout (it changes Content/), then cook; idempotent:
    tools\\run_content_scripts.ps1 ue_world_interior_alpha.py
"""
import unreal

ROOT = "/Game/SaMaterials/World"
ALPHA = f"{ROOT}/M_GtaWorld_Alpha"
DITHER = f"{ROOT}/M_GtaWorld_AlphaDither"
COVERAGE_SHADER = """
float2 P = Parameters.SvPosition.xy + View.TemporalAAParams.x * float2(47.0, 17.0);
float Noise = frac(52.9829189 * frac(dot(P, float2(0.06711056, 0.00583715))));
return Alpha > Noise ? 1.0 : 0.0;
"""


def main():
    lib = unreal.MaterialEditingLibrary
    assets = unreal.EditorAssetLibrary
    if assets.does_asset_exist(DITHER):
        assets.delete_asset(DITHER)
    material = assets.duplicate_asset(ALPHA, DITHER)
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    material.set_editor_property("opacity_mask_clip_value", 0.5)
    material.set_editor_property("use_alpha_to_coverage", False)
    amount = lib.get_material_property_input_node(material, unreal.MaterialProperty.MP_OPACITY)
    if amount is None:
        raise RuntimeError(f"{ALPHA} has no opacity input")
    coverage = lib.create_material_expression(material, unreal.MaterialExpressionCustom, 100, 400)
    coverage.set_editor_property("code", COVERAGE_SHADER)
    coverage.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    item = unreal.CustomInput()
    item.set_editor_property("input_name", "Alpha")
    coverage.set_editor_property("inputs", [item])
    if not lib.connect_material_expressions(amount, "", coverage, "Alpha"):
        raise RuntimeError("Could not connect the dithered coverage")
    lib.connect_material_property(coverage, "", unreal.MaterialProperty.MP_OPACITY_MASK)
    lib.recompile_material(material)
    assets.save_loaded_asset(material, False)
    unreal.log(f"{DITHER} saved")


main()
