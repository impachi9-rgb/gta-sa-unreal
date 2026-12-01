from collections import defaultdict
import hashlib
import json
from pathlib import Path

import unreal

import sys
sys.path.insert(0, str(Path(__file__).resolve().parent))
from world_coordinates import ipl_game_rotation, rotate
from ue_lod_bounds import lod_collision_bounds


def digest(path):
    with Path(path).open("rb") as source:
        return hashlib.file_digest(source, "sha256").hexdigest()


def spawn(actor_class, location, rotation=None):
    actor = unreal.get_editor_subsystem(unreal.EditorActorSubsystem).spawn_actor_from_class(
        actor_class, location, rotation or unreal.Rotator())
    if not actor:
        raise RuntimeError(f"Could not spawn {actor_class}")
    return actor


WORLD_PARAMETERS = "/Game/SaMaterials/World/MPC_GtaWorld"
SKY_MATERIAL = "/Game/SaMaterials/World/M_GtaSky"
FILTER_MATERIAL = "/Game/SaMaterials/World/M_GtaColourFilter"
SRGB_DECODE = "C <= 0.04045 ? C / 12.92 : pow((C + 0.055) / 1.055, 2.4)"
# CClouds::RenderSkyPolys draws a vertical strip 30 m ahead of the camera:
# sky top above +0.5, top-to-bottom gradient down to the horizon, bottom to
# -0.1 (sea horizon), then bottom-to-grey down to -0.3. U is height / 30 m.
SKY_SHADER = """
float3 D = -normalize(Ray);
float2 F = View.ViewForward.xy;
F = dot(F, F) > 0 ? normalize(F) : float2(1, 0);
float U = D.z / max(dot(D.xy, F), 1e-3);
float3 C = U >= 0.5 ? Top.rgb
    : U >= 0.0 ? lerp(Bottom.rgb, Top.rgb, U / 0.5)
    : U >= -0.1 ? Bottom.rgb
    : U >= -0.3 ? lerp(Bottom.rgb, Grey.rgb, (-0.1 - U) / 0.2)
    : Grey.rgb;
// The scene colour stays in the display's encoding (tools/ue_display_space.py).
return saturate(C);
"""
# CPostEffects::ColourFilter: two additive passes of the frame copy, each
# frame * RGB * A, on display-encoded colour (after tonemapping).
FILTER_SHADER = """
float3 F = saturate(Scene.rgb);
float3 C = saturate(F + F * Pass1.rgb * Pass1.a);
return saturate(C + F * Pass2.rgb * Pass2.a);
"""


def custom_material(path, code, inputs, configure, output):
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        return unreal.EditorAssetLibrary.load_asset(path)
    library = unreal.MaterialEditingLibrary
    folder, name = path.rsplit("/", 1)
    material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        name, folder, unreal.Material, unreal.MaterialFactoryNew())
    configure(material)
    shader = library.create_material_expression(material, unreal.MaterialExpressionCustom, -300, 0)
    shader.set_editor_property("code", code)
    shader.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    items = []
    for input_name, _, _ in inputs:
        item = unreal.CustomInput()
        item.set_editor_property("input_name", input_name)
        items.append(item)
    shader.set_editor_property("inputs", items)
    for index, (input_name, create, source_output) in enumerate(inputs):
        expression = create(library, material, -700, index * 120)
        if not library.connect_material_expressions(expression, source_output, shader, input_name):
            raise RuntimeError(f"Could not connect {input_name} in {name}")
    library.connect_material_property(shader, "", output)
    library.recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material, False)
    return material


def collection_parameter(name):
    def create(library, material, x, y):
        expression = library.create_material_expression(material, unreal.MaterialExpressionCollectionParameter, x, y)
        expression.set_editor_property("collection", unreal.load_asset(WORLD_PARAMETERS))
        expression.set_editor_property("parameter_name", name)
        return expression
    return create


def camera_vector(library, material, x, y):
    return library.create_material_expression(material, unreal.MaterialExpressionCameraVectorWS, x, y)


def scene_colour(library, material, x, y):
    expression = library.create_material_expression(material, unreal.MaterialExpressionSceneTexture, x, y)
    expression.set_editor_property("scene_texture_id", unreal.SceneTextureId.PPI_POST_PROCESS_INPUT0)
    return expression


def configure_sky(material):
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property("two_sided", True)


def configure_filter(material):
    material.set_editor_property("material_domain", unreal.MaterialDomain.MD_POST_PROCESS)
    material.set_editor_property("blendable_location", unreal.BlendableLocation.BL_SCENE_COLOR_AFTER_TONEMAPPING)


def spawn_sky():
    material = custom_material(SKY_MATERIAL, SKY_SHADER,
                               [("Ray", camera_vector, ""), ("Top", collection_parameter("SkyTop"), ""),
                                ("Bottom", collection_parameter("SkyBottom"), ""),
                                ("Grey", collection_parameter("BelowHorizon"), "")],
                               configure_sky, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    sky = spawn(unreal.StaticMeshActor, unreal.Vector())
    sky.set_actor_label("GTA sky")
    component = sky.static_mesh_component
    component.set_static_mesh(unreal.load_asset("/Engine/BasicShapes/Sphere"))
    component.set_material(0, material)
    component.set_cast_shadow(False)
    component.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    sky.set_actor_scale3d(unreal.Vector(4000, 4000, 4000))


def spawn_display_settings(origin):
    # SA writes texture x colour x prelight straight to the display: fixed
    # exposure, no filmic tone curve, bloom or vignette over the unlit world,
    # then its own colour filter.
    volume = spawn(unreal.PostProcessVolume, unreal.Vector())
    volume.set_actor_label("SA display settings")
    volume.set_editor_property("unbound", True)
    # The game mode converts the camera to GTA coordinates with this origin.
    volume.set_editor_property("tags", ["SaGtaOrigin={},{},{}".format(*origin)])
    settings = volume.get_editor_property("settings")
    for name, value in {"auto_exposure_method": unreal.AutoExposureMethod.AEM_MANUAL,
                        "auto_exposure_apply_physical_camera_exposure": False,
                        "auto_exposure_bias": 0.0, "tone_curve_amount": 0.0, "expand_gamut": 0.0,
                        "blue_correction": 0.0, "bloom_intensity": 0.0, "vignette_intensity": 0.0}.items():
        settings.set_editor_property("override_" + name, True)
        settings.set_editor_property(name, value)
    colour_filter = custom_material(FILTER_MATERIAL, FILTER_SHADER,
                                    [("Scene", scene_colour, "Color"), ("Pass1", collection_parameter("PostFx1"), ""),
                                     ("Pass2", collection_parameter("PostFx2"), "")],
                                    configure_filter, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    blendable = unreal.WeightedBlendable()
    blendable.set_editor_property("weight", 1.0)
    blendable.set_editor_property("object", colour_filter)
    blendables = unreal.WeightedBlendables()
    blendables.set_editor_property("array", [blendable])
    settings.set_editor_property("weighted_blendables", blendables)
    volume.set_editor_property("settings", settings)


def renderer_metadata(asset, rows, lod_bounds=None):
    # What CRenderer reads per entity: the GTA position and model axes (for the bounding
    # sphere), the LOD link, the IPL instance flags and the full IPL child count.
    placements = []
    for row in rows:
        rotation = ipl_game_rotation(row["ipl_rotation"], row["flags"])
        placements.append({"key": row["key"], "lod": row["lod_key"], "flags": row["flags"],
                           "children": row["num_lod_children"], "position": row["position"],
                           "axes": [rotate(rotation, axis) for axis in ((1, 0, 0), (0, 1, 0), (0, 0, 1))]})
    metadata = {"root": asset["root_metadata"], "name": asset["definition"]["name"],
                "timePairModelId": asset.get("time_pair_model_id"), "placements": placements}
    # CFileLoader::LoadScene: a single-child LOD's model culls with its child's collision model.
    if lod_bounds:
        metadata["lodCollisionBounds"] = lod_bounds
    return json.dumps(metadata, sort_keys=True)


def placement_transform(row):
    return unreal.Transform(location=unreal.Vector(*row["position_ue_cm"]),
                            rotation=unreal.Quat(*row["rotation_ue"]).rotator(),
                            scale=unreal.Vector(1,1,1))


def validate(world, rows_by_model):
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors()
    total = 0
    maximum_error = 0.0
    for actor in actors:
        if actor.get_class().get_name() != "SaWorldBatch":
            continue
        identifier = actor.get_editor_property("legacy_model_id")
        keys = list(actor.get_editor_property("placement_keys"))
        component = actor.get_editor_property("instances")
        rows = rows_by_model[identifier]
        if component.get_instance_count() != len(rows) or keys != [row["key"] for row in rows]:
            raise RuntimeError("Placement identity/order changed during scene serialization")
        for index, row in enumerate(rows):
            observed = component.get_instance_transform(index, world_space=True)
            position = observed.translation
            error = max(abs(left-right) for left, right in zip(
                [position.x, position.y, position.z], row["position_ue_cm"]))
            maximum_error = max(maximum_error, error)
            rotation = observed.rotation
            dot = abs(sum(left*right for left, right in zip(
                [rotation.x,rotation.y,rotation.z,rotation.w], row["rotation_ue"])))
            if error > 0.1 or abs(dot-1) > 1e-5:
                raise RuntimeError(f"Placement transform changed: {row['key']}")
            total += 1
    if total != sum(len(rows) for rows in rows_by_model.values()):
        raise RuntimeError("World batch actors are missing after scene load")
    return total, maximum_error


def main():
    project = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
    manifest_path = project / "references/grove-world.json"
    manifest = json.loads(manifest_path.read_text())
    imported = json.loads((project / "references/world-import-result.json").read_text())
    if imported["manifest_sha256"] != digest(manifest_path):
        raise RuntimeError("World manifest differs from the imported version")
    for asset in imported["assets"]:
        for name, expected in asset["files"].items():
            if digest(project / name) != expected:
                raise RuntimeError("Imported world asset changed")
    by_id = {asset["model_id"]: asset for asset in imported["assets"]}
    definitions = {asset["definition"]["id"]: asset for asset in manifest["assets"]}
    lod_bounds, conflicts = lod_collision_bounds(manifest)
    if conflicts:
        unreal.log_warning(f"LOD models with differing child collision: {sorted(set(conflicts))}")
    groups = defaultdict(list)
    for row in manifest["instances"]:
        groups[row["model_id"]].append(row)
    level = "/Game/Maps/GroveProbe"
    if unreal.EditorAssetLibrary.does_asset_exist(level):
        raise RuntimeError("Inspect the existing GroveProbe level before replacing it")
    world = unreal.EditorLoadingAndSavingUtils.new_blank_map(False)
    batch_class = unreal.load_class(None, "/Script/SaUnreal.SaWorldBatch")
    for identifier, rows in groups.items():
        mesh = unreal.EditorAssetLibrary.load_asset(by_id[identifier]["mesh"])
        actor = spawn(batch_class, unreal.Vector())
        actor.configure(mesh, identifier, renderer_metadata(definitions[identifier], rows, lod_bounds.get(identifier)))
        actor.set_actor_label(f"{identifier} {definitions[identifier]['definition']['name']}")
        for row in rows:
            if actor.add_placement(placement_transform(row), row["key"]) < 0:
                raise RuntimeError("Could not add an instance")
        actor.finalize_batch()
        # Custom data 0 is the CRenderer fade; 1 shows the instance in the editor until the
        # game mode drives it.
        component = actor.get_editor_property("instances")
        component.set_num_custom_data_floats(1)
        for index in range(len(rows)):
            component.set_custom_data_value(index, 0, 1.0, False)
    spawn_sky()
    spawn_display_settings(manifest["origin_gta_m"])
    location = unreal.Vector(-5500,-7500,5200)
    target = unreal.Vector(0,0,500)
    rotation = unreal.MathLibrary.find_look_at_rotation(location, target)
    spawn(unreal.PlayerStart, location, rotation)
    camera = spawn(unreal.CameraActor, location, rotation)
    camera.set_actor_label("Grove Street overview")
    validate(world, groups)
    if not unreal.EditorLoadingAndSavingUtils.save_map(world, level):
        raise RuntimeError("Could not save GroveProbe")
    if not unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).load_level(level):
        raise RuntimeError("Could not reload GroveProbe for validation")
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    total, error = validate(world, groups)
    result = {"engine": unreal.SystemLibrary.get_engine_version(), "level": level,
              "manifest_sha256": digest(manifest_path), "placements": total, "batches": len(groups),
              "max_reload_position_error_cm": error, "reload_transforms_verified": True,
              "visual_check_completed": False, "limitations": manifest["limitations"]}
    (project / "references/world-scene-result.json").write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    unreal.log(f"World scene complete: {total} placements in {len(groups)} batches; reload verified")


# tools/ue_world_stream_scene.py imports the helpers above without building GroveProbe.
if __name__ == "__main__":
    main()
