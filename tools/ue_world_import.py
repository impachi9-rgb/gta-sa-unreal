import hashlib
import json
import os
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from coordinate_fixture import write_fixture
from world_glb import read_glb
import ue_world_blend_modes
import ue_texture_colour
import ue_world_texture_mips


def digest(path):
    with Path(path).open("rb") as source:
        return hashlib.file_digest(source, "sha256").hexdigest()


def asset_file(project, object_path):
    package = object_path.split(".", 1)[0]
    if not package.startswith("/Game/"):
        raise ValueError("Only project assets can be part of the world import cache")
    return project / "Content" / (package[6:] + ".uasset")


# Interchange glTF instances derive from engine plugin materials without the
# instanced-mesh usage, so cooked world batches would use the default material.
# Imported instances are reparented to project world materials that keep the
# glTF parameter names and shade like the SA building pipeline: unlit, texture
# times material colour times prelight, with prelight blended between day and
# night colours by DNBalance in the game's sRGB byte space (NVCPipelineProcess),
# plus the timecycle ambient as in the PC building pipeline (surface ambient 1) for a geometry
# with rpGEOMETRYLIGHT; SaLit = 0 on the instances of unlit ones (tools/ue_world_unlit.py).
GLTF_INSTANCE_ROOT = "/InterchangeAssets/gltf/MaterialInstances"
WORLD_MATERIAL_ROOT = "/Game/SaMaterials/World"
WORLD_PARAMETERS = "MPC_GtaWorld"
# Custom HLSL of every material must compile as HLSL 2021 (the ray tracing hit shaders, bug 338):
# a vector condition takes select() / and() / or(), never ?: or && (tools/ue_material_hlsl2021.py).
WORLD_SHADER = """
float3 TexS = saturate(Tex.rgb);
TexS = select(TexS <= 0.0031308, TexS * 12.92, 1.055 * pow(TexS, 1.0 / 2.4) - 0.055);
float3 ColS = saturate(Colour.rgb);
ColS = select(ColS <= 0.0031308, ColS * 12.92, 1.055 * pow(ColS, 1.0 / 2.4) - 0.055);
float4 Prelit = lerp(float4(Day, DayAlpha), float4(NightRG, NightBA), saturate(Balance));
Prelit.rgb = saturate(Prelit.rgb + Ambient.rgb * Lit);
float3 Result = saturate(TexS * ColS * Prelit.rgb);
// RenderWare D3D9 linear table fog: camera fogPlane .. farPlane over view depth, mixed in
// the frame buffer's byte space before alpha blending (alpha is not fogged).
float FogFactor = saturate((FarClip - Depth) / max(FarClip - FogStart, 1e-4));
Result = lerp(saturate(FogColour.rgb), Result, FogFactor);
return float4(Result, Tex.a * Colour.a * Prelit.a);
"""

# Pixels beyond the RenderWare far clip plane are clipped. Fade is the entity alpha
# CRenderer and CVisibilityPlugins choose (per-instance custom data 0, 1 when unset, 0 when
# the entity is not drawn). SA alpha-blends a fading entity; masked materials cannot
# blend, so opaque materials dither the fade with interleaved gradient noise.
FAR_CLIP_SHADER = "return Depth <= FarClip ? Fade : 0.0;"
# The noise moves with the temporal jitter index (View.TemporalAAParams.x, SceneRendering.cpp): 0
# without a temporal method (SMAA, FXAA, none), a still pattern; under TSR (the default, ADR 0159),
# TAA or DLAA each jitter frame sees another threshold and the temporal resolve averages the
# dither into a fade instead of fixed holes (ADR 0156).
FAR_CLIP_DITHER_SHADER = """
float2 P = Parameters.SvPosition.xy + View.TemporalAAParams.x * float2(47.0, 17.0);
float Noise = frac(52.9829189 * frac(dot(P, float2(0.06711056, 0.00583715))));
return Depth <= FarClip && Fade > Noise ? 1.0 : 0.0;
"""


def world_parameters():
    path = f"{WORLD_MATERIAL_ROOT}/{WORLD_PARAMETERS}"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        return unreal.EditorAssetLibrary.load_asset(path)
    collection = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        WORLD_PARAMETERS, WORLD_MATERIAL_ROOT, unreal.MaterialParameterCollection,
        unreal.MaterialParameterCollectionFactoryNew())
    balance = unreal.CollectionScalarParameter()
    balance.set_editor_property("parameter_name", "DNBalance")
    balance.set_editor_property("default_value", 0.0)
    scalars = [balance]
    # Metres, from CTimeCycle::m_CurrentColours; the defaults disable fog and clipping.
    for name, value in (("FogStart", 100000.0), ("FarClip", 100001.0)):
        scalar = unreal.CollectionScalarParameter()
        scalar.set_editor_property("parameter_name", name)
        scalar.set_editor_property("default_value", value)
        scalars.append(scalar)
    # Game byte colours / 255, written each frame from the timecycle.
    vectors = []
    for name in ("Ambient", "SkyTop", "SkyBottom", "BelowHorizon", "PostFx1", "PostFx2", "FogColour"):
        vector = unreal.CollectionVectorParameter()
        vector.set_editor_property("parameter_name", name)
        vector.set_editor_property("default_value", unreal.LinearColor(0, 0, 0, 0))
        vectors.append(vector)
    collection.set_editor_property("scalar_parameters", scalars)
    collection.set_editor_property("vector_parameters", vectors)
    unreal.EditorAssetLibrary.save_loaded_asset(collection, False)
    return collection


def connect(source, output, target, target_input):
    if not unreal.MaterialEditingLibrary.connect_material_expressions(source, output, target, target_input):
        raise RuntimeError(f"Could not connect {output} to {target_input}")


def world_material(name, blended, collection):
    path = f"{WORLD_MATERIAL_ROOT}/{name}"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        return unreal.EditorAssetLibrary.load_asset(path)
    library = unreal.MaterialEditingLibrary
    material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        name, WORLD_MATERIAL_ROOT, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    # SA draws alpha materials blended with a near-zero alpha test; a masked
    # clip would drop distant foliage once mip levels average its alpha down.
    # Opaque materials are masked only to clip pixels beyond the far clip plane.
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT if blended else unreal.BlendMode.BLEND_MASKED)
    material.set_editor_property("used_with_instanced_static_meshes", True)
    texture = library.create_material_expression(material, unreal.MaterialExpressionTextureSampleParameter2D, -900, -200)
    texture.set_editor_property("parameter_name", "BaseColorTexture")
    texture.set_editor_property("texture", unreal.load_asset("/Engine/EngineResources/WhiteSquareTexture"))
    colour = library.create_material_expression(material, unreal.MaterialExpressionVectorParameter, -900, 50)
    colour.set_editor_property("parameter_name", "BaseColorFactor")
    colour.set_editor_property("default_value", unreal.LinearColor(1, 1, 1, 1))
    day = library.create_material_expression(material, unreal.MaterialExpressionVertexColor, -900, 250)
    night = []
    for index in (1, 2):
        coordinate = library.create_material_expression(material, unreal.MaterialExpressionTextureCoordinate,
                                                        -900, 350 + 100 * index)
        coordinate.set_editor_property("coordinate_index", index)
        night.append(coordinate)
    balance = library.create_material_expression(material, unreal.MaterialExpressionCollectionParameter, -900, 650)
    balance.set_editor_property("collection", collection)
    balance.set_editor_property("parameter_name", "DNBalance")
    ambient = library.create_material_expression(material, unreal.MaterialExpressionCollectionParameter, -900, 750)
    ambient.set_editor_property("collection", collection)
    ambient.set_editor_property("parameter_name", "Ambient")
    fog = {}
    for row, name in enumerate(("FogStart", "FarClip", "FogColour")):
        parameter = library.create_material_expression(material, unreal.MaterialExpressionCollectionParameter,
                                                       -900, 850 + 100 * row)
        parameter.set_editor_property("collection", collection)
        parameter.set_editor_property("parameter_name", name)
        fog[name] = parameter
    lit = library.create_material_expression(material, unreal.MaterialExpressionScalarParameter, -900, 1400)
    lit.set_editor_property("parameter_name", "SaLit")
    lit.set_editor_property("default_value", 1.0)
    # PixelDepth is the view-space depth in centimetres; GTA works in metres.
    pixel_depth = library.create_material_expression(material, unreal.MaterialExpressionPixelDepth, -900, 1150)
    metres = library.create_material_expression(material, unreal.MaterialExpressionDivide, -700, 1150)
    metres.set_editor_property("const_b", 100.0)
    connect(pixel_depth, "", metres, "A")
    shader = library.create_material_expression(material, unreal.MaterialExpressionCustom, -400, 100)
    shader.set_editor_property("code", WORLD_SHADER)
    shader.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT4)
    inputs = []
    for input_name in ("Tex", "Colour", "Day", "DayAlpha", "NightRG", "NightBA", "Balance", "Ambient",
                       "Depth", "FogStart", "FarClip", "FogColour", "Lit"):
        item = unreal.CustomInput()
        item.set_editor_property("input_name", input_name)
        inputs.append(item)
    shader.set_editor_property("inputs", inputs)
    for source, output, target in ((texture, "RGBA", "Tex"), (colour, "RGBA", "Colour"), (day, "", "Day"),
                                   (day, "A", "DayAlpha"), (night[0], "", "NightRG"),
                                   (night[1], "", "NightBA"), (balance, "", "Balance"),
                                   (ambient, "", "Ambient"), (metres, "", "Depth"),
                                   (fog["FogStart"], "", "FogStart"), (fog["FarClip"], "", "FarClip"),
                                   (fog["FogColour"], "", "FogColour"), (lit, "", "Lit")):
        connect(source, output, shader, target)
    clip = library.create_material_expression(material, unreal.MaterialExpressionCustom, -400, 400)
    clip.set_editor_property("code", FAR_CLIP_SHADER if blended else FAR_CLIP_DITHER_SHADER)
    clip.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    clip_inputs = []
    for input_name in ("Depth", "FarClip", "Fade"):
        item = unreal.CustomInput()
        item.set_editor_property("input_name", input_name)
        clip_inputs.append(item)
    clip.set_editor_property("inputs", clip_inputs)
    fade = library.create_material_expression(material, unreal.MaterialExpressionPerInstanceCustomData, -700, 1250)
    fade.set_editor_property("data_index", 0)
    fade.set_editor_property("const_default_value", 1.0)
    connect(metres, "", clip, "Depth")
    connect(fog["FarClip"], "", clip, "FarClip")
    connect(fade, "", clip, "Fade")
    rgb = library.create_material_expression(material, unreal.MaterialExpressionComponentMask, -150, 50)
    for channel, selected in (("r", True), ("g", True), ("b", True), ("a", False)):
        rgb.set_editor_property(channel, selected)
    connect(shader, "", rgb, "")
    library.connect_material_property(rgb, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    if blended:
        alpha = library.create_material_expression(material, unreal.MaterialExpressionComponentMask, -150, 200)
        # A new component mask starts with R and G selected; opacity must be alpha alone.
        for channel, selected in (("r", False), ("g", False), ("b", False), ("a", True)):
            alpha.set_editor_property(channel, selected)
        connect(shader, "", alpha, "")
        clipped = library.create_material_expression(material, unreal.MaterialExpressionMultiply, -50, 300)
        connect(alpha, "", clipped, "A")
        connect(clip, "", clipped, "B")
        library.connect_material_property(clipped, "", unreal.MaterialProperty.MP_OPACITY)
    else:
        library.connect_material_property(clip, "", unreal.MaterialProperty.MP_OPACITY_MASK)
    library.recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material, False)
    return material


def project_world_parents():
    collection = world_parameters()
    return {f"{GLTF_INSTANCE_ROOT}/MI_Default_Opaque.MI_Default_Opaque": world_material("M_GtaWorld", False, collection),
            f"{GLTF_INSTANCE_ROOT}/MI_Default_Blend.MI_Default_Blend": world_material("M_GtaWorld_Alpha", True, collection)}


def reparent_materials(objects, parents, two_sided):
    for name in objects:
        asset = unreal.EditorAssetLibrary.load_asset(name)
        if not isinstance(asset, unreal.MaterialInstanceConstant):
            continue
        original = asset.get_editor_property("parent").get_path_name()
        if original not in parents:
            raise RuntimeError(f"Unsupported glTF material parent {original} in {name}")
        unreal.MaterialEditingLibrary.set_material_instance_parent(asset, parents[original])
        # The IDE flag disableBackfaceCulling decides culling, not glTF doubleSided.
        overrides = asset.get_editor_property("base_property_overrides")
        overrides.set_editor_property("override_two_sided", True)
        overrides.set_editor_property("two_sided", two_sided)
        asset.set_editor_property("base_property_overrides", overrides)
        unreal.MaterialEditingLibrary.update_material_instance(asset)
        unreal.EditorAssetLibrary.save_loaded_asset(asset, False)


def texture_mipmaps(source):
    """Map texture image names to the converter's mipmap hint for the base colour."""
    document, _ = read_glb(Path(source))
    hints = {}
    for material in document.get("materials", []):
        reference = material.get("pbrMetallicRoughness", {}).get("baseColorTexture")
        hint = material.get("extras", {}).get("gtasa", {}).get("textureHints", {}).get("baseColor", {})
        if reference is None or "mipmaps" not in hint:
            continue
        image = document["images"][document["textures"][reference["index"]]["source"]]
        name = Path(image.get("uri", image.get("name", ""))).stem
        if hints.setdefault(name, hint["mipmaps"]) != hint["mipmaps"]:
            raise RuntimeError(f"Conflicting mipmap hints for {name} in {source}")
    return hints


def apply_texture_hints(objects, hints):
    # The sampler and mip levels the executable gives a TXD texture (RwTextureGtaStreamRead,
    # 0x730E60: anisotropic at high effects quality) and Unreal's chain for single-level ones;
    # tools/ue_world_texture_mips.py explains both and keeps existing imports in step.
    for name in objects:
        asset = unreal.EditorAssetLibrary.load_asset(name)
        if not isinstance(asset, unreal.Texture2D):
            continue
        txd_has_mips = hints.get(asset.get_name())
        changed = ue_world_texture_mips.apply_texture(asset, txd_has_mips, ue_world_texture_mips.DEFAULT_MODE)
        # Interchange's normal-map detection must not turn a colour texture into BC5 (bug 163).
        changed = ue_texture_colour.apply_texture(asset) or changed
        if changed:
            unreal.EditorAssetLibrary.save_loaded_asset(asset, False)


def import_mesh(source, destination, parents=None, two_sided=False):
    if unreal.EditorAssetLibrary.does_directory_exist(destination):
        raise RuntimeError(f"Unverified import destination exists: {destination}")
    task = unreal.AssetImportTask()
    for name, value in {"filename": str(source), "destination_path": destination,
                        "automated": True, "replace_existing": False, "save": True}.items():
        task.set_editor_property(name, value)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    objects = list(task.get_editor_property("imported_object_paths"))
    meshes = [name for name in objects if isinstance(unreal.EditorAssetLibrary.load_asset(name), unreal.StaticMesh)]
    if len(meshes) != 1:
        raise RuntimeError(f"Expected one prepared visible mesh; got {len(meshes)} from {source}")
    # The import leaves Nanite on; without Nanite in the project Unreal would draw its simplified
    # fallback mesh (tools/ue_world_disable_nanite.py).
    mesh = unreal.EditorAssetLibrary.load_asset(meshes[0])
    settings = mesh.get_editor_property("nanite_settings")
    if settings.get_editor_property("enabled"):
        settings.set_editor_property("enabled", False)
        mesh.set_editor_property("nanite_settings", settings)
        unreal.EditorAssetLibrary.save_loaded_asset(mesh, False)
    if parents is not None:
        reparent_materials(objects, parents, two_sided)
        apply_texture_hints(objects, texture_mipmaps(source))
    return objects, meshes[0]


def verify_coordinate_fixture(project, engine):
    source = project / "references/coordinate-fixture.glb"
    write_fixture(source)
    key = hashlib.sha256((digest(source) + engine).encode()).hexdigest()[:16]
    record = project / f"references/coordinate-check-{key}.json"
    if record.exists():
        previous = json.loads(record.read_text())
        if all(digest(project / name) == value for name, value in previous["files"].items()):
            return previous
        raise RuntimeError("Coordinate fixture cache changed; inspect before rebuilding")
    objects, mesh_path = import_mesh(source, f"/Game/CoordinateProbe/Fixture_{key}")
    bounds = unreal.EditorAssetLibrary.load_asset(mesh_path).get_bounds()
    actual = [bounds.origin.x, bounds.origin.y, bounds.origin.z,
              bounds.box_extent.x, bounds.box_extent.y, bounds.box_extent.z]
    expected = [150,250,200,250,550,400]
    if any(abs(left-right) > 0.01 for left, right in zip(actual, expected)):
        raise RuntimeError(f"Interchange coordinate convention differs: {actual}")
    result = {"engine": engine, "source_sha256": digest(source), "actual_origin_extent_cm": actual,
              "expected_origin_extent_cm": expected,
              "files": {asset_file(project, name).relative_to(project).as_posix():
                        digest(asset_file(project, name)) for name in objects}}
    record.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    return result


def main():
    project = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
    manifest_path = Path(os.environ.get("SA_WORLD_MANIFEST", str(project / "references/grove-world.json")))
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    engine = unreal.SystemLibrary.get_engine_version()
    fixture = verify_coordinate_fixture(project, engine)
    cache = project / "references/world-import-cache"
    cache.mkdir(exist_ok=True)
    parents = project_world_parents()
    additive, tested, opaque_tested = ue_world_blend_modes.ensure_parents()
    imported = []
    reused = 0
    # SA_WORLD_IMPORT_LIMIT stops after that many new imports so that a whole-level manifest
    # can be imported by several editor processes in turn (each reuses the checkpoints).
    limit = int(os.environ.get("SA_WORLD_IMPORT_LIMIT", "0"))
    new_imports = 0
    for index, entry in enumerate(manifest["assets"]):
        if limit and new_imports >= limit:
            unreal.log(f"World import paused after {new_imports} new models; run again to continue")
            return
        for source, expected in [(entry["source"], entry["sha256"]),
                                 (entry["prepared_source"], entry["prepared_sha256"])]:
            if digest(source) != expected:
                raise RuntimeError(f"Source changed: {source}")
        for dependency in entry["dependencies"]:
            if digest(dependency["source"]) != dependency["sha256"]:
                raise RuntimeError("Texture dependency changed")
        identity = {"source": entry["sha256"], "prepared": entry["prepared_sha256"],
                    "dependencies": [(item["uri"], item["sha256"]) for item in entry["dependencies"]],
                    "engine": engine, "profile": entry["preparation_profile"], "importer": digest(__file__)}
        key = hashlib.sha256(json.dumps(identity, sort_keys=True).encode()).hexdigest()
        checkpoint = cache / (key + ".json")
        identifier = entry["definition"]["id"]
        if checkpoint.exists():
            result = json.loads(checkpoint.read_text())
            if not all((project / name).is_file() and digest(project / name) == value
                       for name, value in result["files"].items()):
                raise RuntimeError("World asset checkpoint files changed")
            reused += 1
        else:
            objects, mesh = import_mesh(entry["prepared_source"], f"/Game/WorldProbe/M{identifier}_{key[:16]}",
                                        parents, "disableBackfaceCulling" in entry["root_metadata"].get("flags", []))
            ue_world_blend_modes.apply(mesh, entry["root_metadata"].get("flags", []), additive, tested,
                                       opaque_tested)
            result = {"model_id": identifier, "mesh": mesh, "cache_key": key, "identity": identity,
                      "files": {asset_file(project, name).relative_to(project).as_posix():
                                digest(asset_file(project, name)) for name in objects}}
            checkpoint.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
            new_imports += 1
            if new_imports % 100 == 0:
                unreal.SystemLibrary.collect_garbage()
        imported.append(result)
        unreal.log(f"World import [{index+1}/{len(manifest['assets'])}]: {identifier}")
    output = {"engine": engine, "manifest_sha256": digest(manifest_path), "assets": imported,
              "reused_assets": reused, "coordinate_fixture": fixture}
    result_name = os.environ.get("SA_WORLD_IMPORT_RESULT", "world-import-result.json")
    (project / "references" / result_name).write_text(json.dumps(output, indent=2) + "\n", encoding="utf-8")
    unreal.log(f"World import complete: {len(imported)} models, {reused} reused")


main()

