"""Adds "lodCollisionBounds" to the renderer metadata of an existing GroveProbe level.

CFileLoader::LoadScene (0x5B5293) gives a single-child LOD's model its child's collision model,
whose bounding sphere CRenderer culls with. Levels built before tools/ue_world_scene.py recorded
these bounds keep the LOD models without bounds, so the LODs vanish once their origin leaves the
frustum. Run through the editor's Python commandlet; it is idempotent:

    UnrealEditor-Cmd SaUnreal.uproject -run=pythonscript -script=tools/ue_world_lod_bounds.py -unattended -nosplash -nullrhi
"""
import json
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from ue_lod_bounds import lod_collision_bounds

LEVEL = "/Game/Maps/GroveProbe"


def main():
    project = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
    manifest = json.loads((project / "references/grove-world.json").read_text(encoding="utf-8"))
    bounds, conflicts = lod_collision_bounds(manifest)
    if conflicts:
        unreal.log_warning(f"LOD models with differing child collision: {sorted(set(conflicts))}")
    if not unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).load_level(LEVEL):
        raise RuntimeError(f"Could not load {LEVEL}")
    changed = 0
    for actor in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors():
        if actor.get_class().get_name() != "SaWorldBatch":
            continue
        identifier = actor.get_editor_property("legacy_model_id")
        metadata = json.loads(actor.get_editor_property("resource_metadata"))
        wanted = bounds.get(identifier)
        if metadata.get("lodCollisionBounds") == wanted:
            continue
        if wanted:
            metadata["lodCollisionBounds"] = wanted
        else:
            metadata.pop("lodCollisionBounds", None)
        mesh = actor.get_editor_property("instances").get_editor_property("static_mesh")
        actor.configure(mesh, identifier, json.dumps(metadata, sort_keys=True))
        changed += 1
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    if changed and not unreal.EditorLoadingAndSavingUtils.save_map(world, LEVEL):
        raise RuntimeError(f"Could not save {LEVEL}")
    unreal.log(f"LOD collision bounds: {changed} world batches updated, {len(bounds)} LOD models known")


main()
