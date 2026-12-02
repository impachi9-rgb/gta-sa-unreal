"""Imports converted ped models (content/peds/<model>.glb) as skeletal meshes.

Run with the Python commandlet and SA_CONTENT_ROOT=<converted content> in the environment;
SA_PED_MODELS lists the models (default "player,fam1"), each imported to /Game/Peds/<model>.
With SA_PED_MATERIALS_ONLY=1 it only rebuilds M_GtaPed and M_GtaPed_Alpha.
player.glb holds only the player's placeholder geometry (a few centimetres): SA builds CJ's
body from clothing parts at run time (CClothesBuilder), which is not ported yet.
M_GtaPed_Alpha (the same, alpha-blended by a "Fade" scalar) is rebuilt with it for peds that
fade in or out. Its materials are reparented to M_GtaPed, which lights them as RenderWare does for peds:
ambient plus one directional light (SetLightColoursForPedsCarsAndObjects, sa::EntityLighting)
plus the ped's extra directional lights of CPointLights (the component's custom primitive data,
36 floats: per light colour then at, SaBootstrapPointLights.cpp), surface ambient and diffuse 1,
per pixel instead of per vertex, in the game's byte colour space, with the same linear fog as
the world.
"""
import json
from pathlib import Path
import sys

import unreal

# The commandlet runs the script by path; its sibling modules are not on sys.path.
sys.path.insert(0, str(Path(__file__).resolve().parent))
import ue_texture_colour  # noqa: E402

PEDS = "/Game/Peds"
PED_MATERIAL = "/Game/SaMaterials/Peds/M_GtaPed"
# The same lighting, alpha-blended: CVisibilityPlugins::RenderFadingClump draws a ped whose clump
# alpha is below 255 (a new ped fading in, CPed::ProcessControl 0x5E8E49) with the material
# alpha times the clump alpha. The host gives the clump alpha / 255 as the scalar "Fade".
PED_ALPHA_MATERIAL = "/Game/SaMaterials/Peds/M_GtaPed_Alpha"
WORLD_PARAMETERS = "/Game/SaMaterials/World/MPC_GtaWorld"


def content_root():
    # The commandlet command line splits quoted paths with spaces; use the environment.
    import os
    value = os.environ.get("SA_CONTENT_ROOT")
    if not value:
        raise RuntimeError("Set SA_CONTENT_ROOT to the converted content folder")
    return value


# RenderWare D3D9 lighting with surface ambient and diffuse 1: material colour times
# (ambient + directional * max(N . -at, 0)), saturated, times the texture; all in the
# game's byte space (textures and colours come in linear, so they go back to sRGB first).
# Fog as the world shader: RenderWare linear table fog from FogStart to FarClip.
PED_SHADER = """
float3 TexS = saturate(Tex.rgb);
TexS = select(TexS <= 0.0031308, TexS * 12.92, 1.055 * pow(TexS, 1.0 / 2.4) - 0.055);
float3 ColS = saturate(Colour.rgb);
ColS = select(ColS <= 0.0031308, ColS * 12.92, 1.055 * pow(ColS, 1.0 / 2.4) - 0.055);
float3 N = normalize(Normal);
float Facing = max(dot(N, -LightAt.xyz), 0.0);
float3 Sum = Ambient.rgb + Directional.rgb * Facing;
// CPointLights' extra directional lights (Light::AddAnExtraDirectionalLight): six lights of six
// floats (colour, at in Unreal axes) in the component's custom primitive data, zero when off.
float4 P[9] = {E0, E1, E2, E3, E4, E5, E6, E7, E8};
for (int Slot = 0; Slot < 6; ++Slot)
{
    int B = Slot * 6;
    float3 C = float3(P[B >> 2][B & 3], P[(B + 1) >> 2][(B + 1) & 3], P[(B + 2) >> 2][(B + 2) & 3]);
    float3 A = float3(P[(B + 3) >> 2][(B + 3) & 3], P[(B + 4) >> 2][(B + 4) & 3], P[(B + 5) >> 2][(B + 5) & 3]);
    Sum += C * max(dot(N, -A), 0.0);
}
float3 Light = saturate(ColS * Sum);
float3 Result = saturate(TexS * Light);
float FogFactor = saturate((FarClip - Depth) / max(FarClip - FogStart, 1e-4));
Result = lerp(saturate(FogColour.rgb), Result, FogFactor);
return Result;
"""


def connect(source, output, target, target_input):
    if not unreal.MaterialEditingLibrary.connect_material_expressions(source, output, target, target_input):
        raise RuntimeError(f"Could not connect {output} to {target_input}")


def ped_parameters():
    """MPC_GtaWorld with the ped light parameters the host writes every frame."""
    collection = unreal.EditorAssetLibrary.load_asset(WORLD_PARAMETERS)
    vectors = list(collection.get_editor_property("vector_parameters"))
    present = {str(vector.get_editor_property("parameter_name")) for vector in vectors}
    added = False
    for name in ("PedAmbient", "PedDirectional", "PedLightAt"):
        if name in present:
            continue
        vector = unreal.CollectionVectorParameter()
        vector.set_editor_property("parameter_name", name)
        vector.set_editor_property("default_value", unreal.LinearColor(0, 0, 0, 0))
        vectors.append(vector)
        added = True
    if added:
        collection.set_editor_property("vector_parameters", vectors)
        unreal.EditorAssetLibrary.save_loaded_asset(collection, False)
    return collection


def ped_material(path=PED_MATERIAL, fading=False):
    """Creates M_GtaPed (or with fading M_GtaPed_Alpha), or rebuilds its graph when it exists."""
    lib = unreal.MaterialEditingLibrary
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        material = unreal.EditorAssetLibrary.load_asset(path)
        lib.delete_all_material_expressions(material)
    else:
        folder, name = path.rsplit("/", 1)
        material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            name, folder, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    if fading:
        material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    material.set_editor_property("used_with_skeletal_mesh", True)
    collection = ped_parameters()
    texture = lib.create_material_expression(material, unreal.MaterialExpressionTextureSampleParameter2D, -900, -200)
    texture.set_editor_property("parameter_name", "BaseColorTexture")
    texture.set_editor_property("texture", unreal.load_asset("/Engine/EngineResources/WhiteSquareTexture"))
    colour = lib.create_material_expression(material, unreal.MaterialExpressionVectorParameter, -900, 50)
    colour.set_editor_property("parameter_name", "BaseColorFactor")
    colour.set_editor_property("default_value", unreal.LinearColor(1, 1, 1, 1))
    normal = lib.create_material_expression(material, unreal.MaterialExpressionVertexNormalWS, -900, 200)
    # PixelDepth is the view-space depth in centimetres; GTA works in metres.
    pixel_depth = lib.create_material_expression(material, unreal.MaterialExpressionPixelDepth, -900, 300)
    metres = lib.create_material_expression(material, unreal.MaterialExpressionDivide, -750, 300)
    metres.set_editor_property("const_b", 100.0)
    connect(pixel_depth, "", metres, "A")
    shader = lib.create_material_expression(material, unreal.MaterialExpressionCustom, -400, 100)
    shader.set_editor_property("code", PED_SHADER)
    shader.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    names = ("Tex", "Colour", "Normal", "Ambient", "Directional", "LightAt", "Depth", "FogStart", "FarClip",
             "FogColour") + tuple(f"E{i}" for i in range(9))
    inputs = []
    for input_name in names:
        item = unreal.CustomInput()
        item.set_editor_property("input_name", input_name)
        inputs.append(item)
    shader.set_editor_property("inputs", inputs)
    connect(texture, "RGBA", shader, "Tex")
    connect(colour, "RGBA", shader, "Colour")
    connect(normal, "", shader, "Normal")
    connect(metres, "", shader, "Depth")
    for i in range(9):
        # Custom primitive data 4i..4i+3 (UPrimitiveComponent::SetCustomPrimitiveDataVector4).
        extra = lib.create_material_expression(material, unreal.MaterialExpressionVectorParameter, -1200, -400 + 100 * i)
        extra.set_editor_property("parameter_name", f"PointLights{i}")
        extra.set_editor_property("default_value", unreal.LinearColor(0, 0, 0, 0))
        extra.set_editor_property("use_custom_primitive_data", True)
        extra.set_editor_property("primitive_data_index", 4 * i)
        connect(extra, "RGBA", shader, f"E{i}")
    for row, (input_name, parameter_name) in enumerate((
            ("Ambient", "PedAmbient"), ("Directional", "PedDirectional"), ("LightAt", "PedLightAt"),
            ("FogStart", "FogStart"), ("FarClip", "FarClip"), ("FogColour", "FogColour"))):
        parameter = lib.create_material_expression(material, unreal.MaterialExpressionCollectionParameter,
                                                   -900, 450 + 100 * row)
        parameter.set_editor_property("collection", collection)
        parameter.set_editor_property("parameter_name", parameter_name)
        connect(parameter, "", shader, input_name)
    lib.connect_material_property(shader, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    if fading:
        # Opacity = texture alpha x material alpha x Fade (the clump alpha / 255).
        fade = lib.create_material_expression(material, unreal.MaterialExpressionScalarParameter, -900, -350)
        fade.set_editor_property("parameter_name", "Fade")
        fade.set_editor_property("default_value", 1.0)
        texture_alpha = lib.create_material_expression(material, unreal.MaterialExpressionMultiply, -600, -300)
        connect(texture, "A", texture_alpha, "A")
        connect(colour, "A", texture_alpha, "B")
        opacity = lib.create_material_expression(material, unreal.MaterialExpressionMultiply, -400, -300)
        connect(texture_alpha, "", opacity, "A")
        connect(fade, "", opacity, "B")
        lib.connect_material_property(opacity, "", unreal.MaterialProperty.MP_OPACITY)
    lib.recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material, False)
    return material


def import_model(project, model, parent):
    destination = f"{PEDS}/{'Player' if model == 'player' else model}"
    if unreal.EditorAssetLibrary.list_assets(destination, recursive=True):
        return None  # already imported; the shared material was rebuilt above
    source = Path(content_root()) / "peds" / f"{model}.glb"
    task = unreal.AssetImportTask()
    for name, value in {"filename": str(source), "destination_path": destination,
                        "automated": True, "replace_existing": False, "save": True}.items():
        task.set_editor_property(name, value)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    objects = list(task.get_editor_property("imported_object_paths"))
    meshes = []
    for name in objects:
        asset = unreal.EditorAssetLibrary.load_asset(name)
        if isinstance(asset, unreal.SkeletalMesh):
            meshes.append(name)
        if ue_texture_colour.apply_texture(asset):
            # Interchange's normal-map detection on a colour texture (bug 163).
            unreal.EditorAssetLibrary.save_loaded_asset(asset, False)
        if isinstance(asset, unreal.MaterialInstanceConstant):
            unreal.MaterialEditingLibrary.set_material_instance_parent(asset, parent)
            unreal.EditorAssetLibrary.save_loaded_asset(asset, False)
    if len(meshes) != 1:
        raise RuntimeError(f"Expected one skeletal mesh from {source}, got {meshes}")
    return {"source": str(source), "mesh": meshes[0], "objects": objects}


def main():
    import os
    project = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
    parent = ped_material()
    ped_material(PED_ALPHA_MATERIAL, fading=True)
    if os.environ.get("SA_PED_MATERIALS_ONLY"):
        return  # only M_GtaPed and M_GtaPed_Alpha rebuilt (no model imported)
    result_path = project / "references/ped-import-result.json"
    results = json.loads(result_path.read_text(encoding="utf-8")) if result_path.exists() else {}
    if "mesh" in results:
        results = {"player": results}  # the first, single-model layout
    for model in os.environ.get("SA_PED_MODELS", "player,fam1").split(","):
        imported = import_model(project, model.strip(), parent)
        if imported:
            results[model.strip()] = imported
    result_path.write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8")


main()
