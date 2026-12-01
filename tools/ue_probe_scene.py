import json
from pathlib import Path

import unreal

# tools/run_content_scripts.ps1 -OneEditor runs this script in an editor of its own (ADR 0148).
# In a fresh editor the probe mesh is still building when the script sets the component's
# collision, and the finished build resets the body instance: the saved level keeps
# BodyInstance=(CollisionProfileName="Custom") without CollisionEnabled=NoCollision. Run after
# ue_import_probe.py in the same editor (mesh already built) the setting stays. Step 0 has always
# produced the first; the own process keeps that result, the quirk is not fixed here.
OWN_EDITOR = True


def spawn(actor_class, location, rotation=None):
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    actor = actors.spawn_actor_from_class(actor_class, location, rotation or unreal.Rotator())
    if not actor:
        raise RuntimeError(f"Could not spawn {actor_class}")
    return actor


def create_probe_scene() -> None:
    project = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
    report = json.loads((project / "references/ue-import-result.json").read_text(encoding="utf-8"))
    mesh_path = report["assets"][0]["static_meshes"][0]
    mesh = unreal.EditorAssetLibrary.load_asset(mesh_path)
    if not isinstance(mesh, unreal.StaticMesh):
        raise RuntimeError("The import report does not identify a loadable static mesh")
    level = "/Game/Maps/ResourceProbe"
    if unreal.EditorAssetLibrary.does_asset_exist(level):
        raise RuntimeError(f"Inspect the existing probe level before replacing it: {level}")
    world = unreal.EditorLoadingAndSavingUtils.new_blank_map(False)
    if not world:
        raise RuntimeError("Could not create the probe level")
    bounds = mesh.get_bounds()
    origin = bounds.origin
    extent = bounds.box_extent
    size = max(extent.x, extent.y, extent.z, 1.0)
    actor = spawn(unreal.StaticMeshActor, unreal.Vector(-origin.x, -origin.y, extent.z - origin.z))
    actor.get_component_by_class(unreal.StaticMeshComponent).set_static_mesh(mesh)
    actor.set_actor_label("Resource System GLB probe")
    actor.get_component_by_class(unreal.StaticMeshComponent).set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)

    cube = unreal.EditorAssetLibrary.load_asset("/Engine/BasicShapes/Cube.Cube")
    floor = spawn(unreal.StaticMeshActor, unreal.Vector(0, 0, -5))
    floor.get_component_by_class(unreal.StaticMeshComponent).set_static_mesh(cube)
    floor.set_actor_scale3d(unreal.Vector(size / 10, size / 10, 0.1))
    floor.set_actor_label("Probe floor")
    for rotation, intensity in [(unreal.Rotator(-45, -35, 0), 8.0),
                                (unreal.Rotator(-25, 145, 0), 2.0)]:
        light = spawn(unreal.DirectionalLight, unreal.Vector(0, 0, size * 5), rotation)
        component = light.get_component_by_class(unreal.DirectionalLightComponent)
        component.set_editor_property("mobility", unreal.ComponentMobility.MOVABLE)
        component.set_editor_property("intensity", intensity)

    target = unreal.Vector(0, 0, extent.z)
    location = unreal.Vector(-size * 4, -size * 4, extent.z + size * 2)
    rotation = unreal.MathLibrary.find_look_at_rotation(location, target)
    camera = spawn(unreal.CameraActor, location, rotation)
    camera.get_component_by_class(unreal.CameraComponent).set_editor_property("field_of_view", 45.0)
    spawn(unreal.PlayerStart, location, rotation)
    if not unreal.EditorLoadingAndSavingUtils.save_map(world, level):
        raise RuntimeError("Could not save the probe level")
    result = {"engine": unreal.SystemLibrary.get_engine_version(), "level": level,
              "mesh": mesh_path, "material_slots": len(mesh.get_editor_property("static_materials")),
              "bounds_origin_cm": [origin.x, origin.y, origin.z],
              "bounds_extent_cm": [extent.x, extent.y, extent.z],
              "camera": camera.get_path_name(), "visual_check_completed": False}
    (project / "references/ue-scene-result.json").write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    unreal.log(f"Saved static resource probe scene: {level}")


create_probe_scene()

