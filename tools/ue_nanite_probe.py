"""A measurement of Nanite on the HD world meshes of one district (docs/notes/world-slod.ru.md, step 2).

Not a conversion: the port keeps Nanite off (ADR 0085, r.Nanite.ProjectEnabled=False). This script
builds two probe levels from the same instances, the LOD cells' set (tools/ue_world_hlod.py
eligible_rows: HD, not interiors, object.dat objects or blended models) of a region (the Grove
Street - Ganton - Idlewood prototype by default):

    /Game/Maps/NaniteProbe_Off   the instances as they are: one ISM component per model
    /Game/Maps/NaniteProbe_On    the same with Nanite copies of the meshes in /Game/World/NaniteProbe
                                 (opaque and alpha-tested: Nanite draws masked materials, not
                                 translucent ones, which the set leaves out anyway)

and a camera actor per view (SaProbeView_<name>, the views of tools/nanite_probe.ps1). Both levels
take GameModeBase, so the port's game mode does not start: the probe draws the meshes alone with
their world materials (MPC defaults: no fog, no far clip, day colours), the cost of the geometry
and nothing else. The game's own meshes and materials are not changed (the Nanite usage flag is
set in memory by the editor when the probe runs).

    UnrealEditor-Cmd SaUnreal.uproject -run=pythonscript "-script=tools/ue_nanite_probe.py" -unattended -nosplash -nullrhi
    UnrealEditor-Cmd SaUnreal.uproject -run=pythonscript "-script=tools/ue_nanite_probe.py -SaNaniteProbe=restore" -unattended -nosplash -nullrhi

Options: -SaNaniteRegion=<x0,y0,x1,y1> (GTA metres), -SaNaniteProbe=build|restore.
tools/nanite_probe.ps1 runs the levels off screen and measures them.
"""
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ue_world_hlod  # noqa: E402
import ue_world_lods  # noqa: E402
from world_coordinates import gta_position_to_unreal  # noqa: E402

ROOT = "/Game/World/NaniteProbe"
LEVELS = {False: "/Game/Maps/NaniteProbe_Off", True: "/Game/Maps/NaniteProbe_On"}
DISTRICT = "1500,-2000,3000,-1000"
# Views (GTA metres): name, eye, look-at. The district's centre is about (2250, -1600).
VIEWS = [
    ("street", (2440.0, -1660.0, 15.0), (2250.0, -1700.0, 15.0)),
    ("near400", (2650.0, -1300.0, 60.0), (2250.0, -1650.0, 20.0)),
    ("mid800", (2900.0, -1050.0, 120.0), (2250.0, -1650.0, 20.0)),
    ("far1500", (3300.0, -650.0, 220.0), (2250.0, -1650.0, 20.0)),
    ("far3000", (4500.0, 400.0, 400.0), (2250.0, -1650.0, 20.0)),
]


def argument(name, default):
    return ue_world_lods.argument(name, default)


def nanite_copy(mesh):
    path = f"{ROOT}/{mesh.get_name()}"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        return unreal.load_asset(path)
    copy = unreal.EditorAssetLibrary.duplicate_asset(mesh.get_path_name(), path)
    settings = copy.get_editor_property("nanite_settings")
    settings.set_editor_property("enabled", True)
    copy.set_editor_property("nanite_settings", settings)
    unreal.EditorAssetLibrary.save_loaded_asset(copy, False)
    return copy


def look_rotation(eye, target):
    e = unreal.Vector(*gta_position_to_unreal(eye))
    t = unreal.Vector(*gta_position_to_unreal(target))
    return unreal.MathLibrary.find_look_at_rotation(e, t), e


def build_level(nanite, groups, meshes):
    path = LEVELS[nanite]
    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        unreal.EditorAssetLibrary.delete_asset(path)
    levels.new_level(path)
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    world.get_world_settings().set_editor_property("default_game_mode", unreal.GameModeBase)
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    # One actor per model with an instanced component, as the streamer draws a model (one ISM
    # component per model); components are added the way the editor's details panel adds them.
    subobjects = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
    data = unreal.SubobjectDataBlueprintFunctionLibrary
    triangles = 0
    for model, transforms in groups.items():
        mesh = meshes[model][1 if nanite else 0]
        holder = actors.spawn_actor_from_class(unreal.Actor, unreal.Vector(0, 0, 0))
        holder.set_actor_label(f"SaProbeModel{model}")
        handles = subobjects.k2_gather_subobject_data_for_instance(holder)
        params = unreal.AddNewSubobjectParams(parent_handle=handles[0], new_class=unreal.InstancedStaticMeshComponent)
        handle, reason = subobjects.add_new_subobject(params)
        if not reason.is_empty():
            raise RuntimeError(f"model {model}: {reason}")
        component = data.get_object(data.get_data(handle))
        component.set_editor_property("static_mesh", mesh)
        component.set_editor_property("cast_shadow", False)
        component.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
        component.add_instances(transforms, False, True)
        triangles += mesh.get_num_triangles(0) * len(transforms)
    for name, eye, target in VIEWS:
        rotation, location = look_rotation(eye, target)
        camera = actors.spawn_actor_from_class(unreal.CameraActor, location, rotation)
        camera.set_actor_label(f"SaProbeView_{name}")
        camera.camera_component.set_editor_property("field_of_view", 70.0)
        camera.camera_component.set_editor_property("constrain_aspect_ratio", False)
    levels.save_current_level()
    unreal.log(f"Nanite probe: {path}: {len(groups)} models, {sum(len(t) for t in groups.values())} instances, "
               f"{triangles} triangles at LOD 0.")


def main():
    if argument("SaNaniteProbe", "build") == "restore":
        for path in list(LEVELS.values()) + [ROOT]:
            if unreal.EditorAssetLibrary.does_asset_exist(path):
                unreal.EditorAssetLibrary.delete_asset(path)
            elif unreal.EditorAssetLibrary.does_directory_exist(path):
                unreal.EditorAssetLibrary.delete_directory(path)
        unreal.log("Nanite probe (restore): levels and copies deleted.")
        return
    region = [float(v) for v in argument("SaNaniteRegion", DISTRICT).split(",")]
    content = argument("SaContent", ue_world_hlod.CONTENT)
    registry = ue_world_lods.registry()
    objects = ue_world_hlod.object_dat_models(content)
    rows_all, lod_targets = ue_world_hlod.all_rows(content)
    groups = {}
    meshes = {}
    for row in ue_world_hlod.eligible_rows(rows_all, lod_targets):
        x, y = row["position"][0], row["position"][1]
        model = int(row["model_id"])
        if not (region[0] <= x < region[2] and region[1] <= y < region[3]) or model not in registry:
            continue
        if model not in meshes:
            mesh = unreal.load_asset(registry[model])
            ok = isinstance(mesh, unreal.StaticMesh) and mesh.get_name().upper() not in objects and not ue_world_hlod.blends(mesh)
            meshes[model] = (mesh, nanite_copy(mesh)) if ok else None
        if meshes[model] is None:
            continue
        groups.setdefault(model, []).append(ue_world_hlod.transform(row))
    for nanite in (False, True):
        build_level(nanite, groups, meshes)


if __name__ == "__main__":
    main()
