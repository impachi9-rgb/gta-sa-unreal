"""Unreal LODs for the world's HD static meshes (bug 188, a deviation with the raised HD reach).

SA's hand-made LOD models often differ from their HD models in shape and texture, so the swap
HD -> LOD is visible. The streamer now draws HD models much farther (sa::GenerousStreamingOptions,
sa::kGenerousDrawDistanceBoost) and leaves SA's LODs near the fog; to keep that affordable each
HD mesh gets Unreal LODs reduced from itself (the built-in QuadricMeshReduction): the same
silhouette, UVs, vertex colours and material slots, fewer triangles at a distance. SA's LOD
models (the models an IPL instance names as its LOD) are left as they are. The streamer's
instanced components pick the level per instance on the GPU (r.InstancedStaticMeshes.GpuLod,
on by default with GPU Scene), so one component per model across the map still gets near and
far levels.

How: the mesh's LOD group (UStaticMesh::LODGroup, an editor property) is set to an engine group
of Engine/Config/BaseEngine.ini [StaticMeshLODSettings], default LargeProp: 4 levels, each half
the triangles of the one before (50 / 25 / 12.5 %), pixel error 10, screen sizes computed by
the engine from the reduction's deviation. Setting the property runs SetLODGroup and the mesh
build, which reduces the levels. The cooker builds the levels again from the same group.

Why not set_lods: UStaticMeshEditorSubsystem is not created in the -run=pythonscript commandlet
(get_editor_subsystem returns None while AssetEditorSubsystem and EditorActorSubsystem exist),
and the deprecated EditorStaticMeshLibrary.set_lods only forwards to it and returns -1 without a
log line: every mesh "failed" (bug 188, 615 of 615). The LOD group needs no subsystem. Per-level
shares and screen sizes are only reachable through FStaticMeshSourceModel, which Python does not
expose; a group from the project's own [StaticMeshLODSettings] (-SaLodGroup=) can change them.

The HD/LOD split comes from the IPL LOD links of the converted content (tools/world_ipl.py), the
meshes from Content/World/WorldRegistry.txt (model id -> mesh). Meshes with fewer than
-SaLodMinTriangles triangles (default 200) are skipped, and so are meshes that use an alpha,
alpha-test or additive world material (tools/ue_world_blend_modes.py): reducing their cards
leaves holes; -SaLodAlpha=1 reduces them too. Generated meshes carry the metadata tag SaWorldLods
with the group, so a second run with the same settings skips them (idempotent) and
-SaWorldLods=restore removes the generated LODs again (only from tagged meshes). The group also
resets the mesh's light map resolution to the group's; the world has no static lighting.

The world's opaque and masked parent materials (M_GtaWorld, M_GtaWorld_Alpha,
M_GtaWorld_AlphaTest, M_GtaWorld_AlphaTestOpaque) get Dithered LOD Transition, so a mesh crossing an Unreal LOD screen size
dithers from one level to the next instead of popping; restore turns it off again. The additive
parent is translucent, where Unreal ignores the setting.

    UnrealEditor-Cmd SaUnreal.uproject -run=pythonscript "-script=tools/ue_world_lods.py" -unattended -nosplash -nullrhi
    UnrealEditor-Cmd SaUnreal.uproject -run=pythonscript "-script=tools/ue_world_lods.py -SaWorldLods=restore" -unattended -nosplash -nullrhi

Options (inside the -script string):
    -SaWorldLods=generate|restore    generate (default) or remove the LODs
    -SaLodGroup=<name>               the LOD group (LargeProp)
    -SaLodMinTriangles=<n>           skip smaller meshes (200)
    -SaLodAlpha=1                    also reduce meshes with alpha materials
    -SaLodLimit=<n>                  stop after n changed meshes (trial runs)
    -SaContent=<dir>                 the converted content (the IPLs)
    -SaShard=<i>/<n>                 only the meshes i, i+n, i+2n, ... of the registry order
                                     (tools/run_content_scripts.ps1 -OneEditor runs PARALLEL_SHARDS
                                     processes at once, ADR 0148) after -SaShard=prepare, which
                                     only sets the dithered transition of the parents (with n > 1
                                     no shard saves them: another shard holds their packages open).
                                     Each mesh is built on its own, so the shards together give the
                                     meshes of one run.
"""
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from sa_paths import lookup as sa_lookup  # noqa: E402
from region_manifest import ipl_files  # noqa: E402
from world_ipl import ContentPaths, placements  # noqa: E402

CONTENT = sa_lookup("SA_CONTENT_ROOT")
# tools/run_content_scripts.ps1 -OneEditor runs this script in that many processes at once.
PARALLEL_SHARDS = 2
TAG = "SaWorldLods"
DEFAULT_GROUP = "LargeProp"
ALPHA_PARENTS = ("M_GtaWorld_Alpha", "M_GtaWorld_AlphaTest", "M_GtaWorld_AlphaTestOpaque", "M_GtaWorld_Additive")
DITHERED_PARENTS = ["/Game/SaMaterials/World/M_GtaWorld", "/Game/SaMaterials/World/M_GtaWorld_Alpha",
                    "/Game/SaMaterials/World/M_GtaWorld_AlphaTest", "/Game/SaMaterials/World/M_GtaWorld_AlphaTestOpaque"]


def argument(name, default):
    for item in sys.argv[1:]:
        for part in item.split():
            if part.startswith(f"-{name}="):
                return part.split("=", 1)[1]
    return default


def lod_model_ids(content):
    """Model ids an IPL instance links to as its LOD (SA's hand-made LOD models)."""
    paths = ContentPaths(content)
    main_ipls, streamed = ipl_files(paths)
    rows, _, _ = placements(paths, main_ipls, streamed)
    by_key = {row["key"]: row for row in rows}
    return {int(by_key[row["lod_key"]]["model_id"]) for row in rows if row.get("lod_key") in by_key}


def registry():
    """Model id -> mesh object path from Content/World/WorldRegistry.txt."""
    project = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()))
    meshes = {}
    for line in (project / "World" / "WorldRegistry.txt").read_text(encoding="utf-8").splitlines():
        columns = line.split("\t")
        if len(columns) >= 2 and columns[0].strip().lstrip("-").isdigit():
            meshes[int(columns[0])] = columns[1].strip()
    return meshes


def triangles(mesh):
    return mesh.get_num_triangles(0)


def uses_alpha(mesh):
    for slot in mesh.get_editor_property("static_materials"):
        material = slot.get_editor_property("material_interface")
        while isinstance(material, unreal.MaterialInstance):
            material = material.get_editor_property("parent")
        if material is not None and material.get_name() in ALPHA_PARENTS:
            return True
    return False


def generate(mesh, group, signature):
    """Returns 'skip' when the mesh already has these LODs, otherwise the LOD count it got."""
    library = unreal.EditorAssetLibrary
    if library.get_metadata_tag(mesh, TAG) == signature and mesh.get_num_lods() > 1:
        return "skip"
    # PostEditChangeProperty(LODGroup): SetLODGroup (the group's source models and reduction
    # settings, automatic screen sizes), then the build that reduces the levels.
    mesh.set_editor_property("lod_group", group)
    count = mesh.get_num_lods()
    if count < 2:
        raise RuntimeError(f"LOD group {group} left {mesh.get_path_name()} with {count} LOD")
    library.set_metadata_tag(mesh, TAG, signature)
    return count


def restore(mesh):
    library = unreal.EditorAssetLibrary
    if not library.get_metadata_tag(mesh, TAG):
        return False
    # SetLODGroup(None) keeps the source models: drop them first, then the property change
    # rebuilds the mesh with LOD 0 only.
    mesh.set_num_source_models(1)
    mesh.set_editor_property("lod_group", "None")
    library.remove_metadata_tag(mesh, TAG)
    if mesh.get_num_lods() != 1:
        unreal.log_warning(f"World LODs: {mesh.get_path_name()} still has {mesh.get_num_lods()} LODs.")
    return True


def set_dithered_transition(enabled):
    """Dithered LOD Transition on the world parents; returns how many changed."""
    changed = 0
    for path in DITHERED_PARENTS:
        material = unreal.load_asset(path)
        if not isinstance(material, unreal.Material):
            unreal.log_warning(f"World LODs: no parent material {path}.")
            continue
        if material.get_editor_property("dithered_lod_transition") == enabled:
            continue
        material.set_editor_property("dithered_lod_transition", enabled)
        unreal.MaterialEditingLibrary.recompile_material(material)
        unreal.EditorAssetLibrary.save_loaded_asset(material, False)
        changed += 1
    return changed


def unload_world_packages():
    """Unloads the saved packages of /Game/WorldProbe (the meshes done so far with their materials
    and textures). Editor assets stay loaded until their package is unloaded: one process over the
    14 008 meshes grew to 19 GB, two shards to 35 GB together. A mesh is saved before this runs,
    so what is on disk is what a later step loads."""
    utils = unreal.EditorLoadingAndSavingUtils
    dirty = {p.get_name() for p in utils.get_dirty_content_packages()}
    packages = [p for p in unreal.ObjectIterator(unreal.Package)
                if p.get_name().startswith("/Game/WorldProbe/") and p.get_name() not in dirty]
    if packages:
        utils.unload_packages(packages)
    unreal.SystemLibrary.collect_garbage()


def main():
    mode = argument("SaWorldLods", "generate")
    if mode not in ("generate", "restore"):
        raise RuntimeError(f"-SaWorldLods={mode}: generate or restore")
    group = argument("SaLodGroup", DEFAULT_GROUP)
    min_triangles = int(argument("SaLodMinTriangles", "200"))
    with_alpha = argument("SaLodAlpha", "0") == "1"
    limit = int(argument("SaLodLimit", "0"))
    shard_text = argument("SaShard", "0/1")
    if shard_text == "prepare":
        # Before the shards start: the parents' dithered transition. A shard must not save them,
        # another shard holds their packages open and Windows refuses the save's rename.
        changed = set_dithered_transition(mode != "restore")
        unreal.log(f"World LODs (prepare): dithered transition {'off' if mode == 'restore' else 'on'} "
                   f"({changed} parents changed).")
        return
    shard, shards = (int(v) for v in shard_text.split("/"))
    meshes = registry()
    lods = lod_model_ids(argument("SaContent", CONTENT))
    restoring = mode == "restore"
    signature = f"group={group}"
    dithered = set_dithered_transition(not restoring) if shards == 1 else 0
    counts = {"changed": 0, "same": 0, "sa_lod": 0, "small": 0, "alpha": 0, "missing": 0, "failed": 0}
    near = far = 0
    done = 0
    for index, (model_id, path) in enumerate(sorted(meshes.items())):
        if limit and counts["changed"] >= limit:
            break
        if index % shards != shard:
            continue
        done += 1
        mesh = unreal.load_asset(path)
        if not isinstance(mesh, unreal.StaticMesh):
            counts["missing"] += 1
            continue
        if restoring:
            changed = restore(mesh)
        elif model_id in lods:
            counts["sa_lod"] += 1
            changed = restore(mesh)
        elif triangles(mesh) < min_triangles:
            counts["small"] += 1
            changed = restore(mesh)
        elif not with_alpha and uses_alpha(mesh):
            counts["alpha"] += 1
            changed = restore(mesh)
        else:
            try:
                changed = generate(mesh, group, signature) != "skip"
            except RuntimeError as error:
                counts["failed"] += 1
                unreal.log_warning(f"World LODs: {error}; the mesh keeps one LOD.")
                changed = False
            near += triangles(mesh)
            far += mesh.get_num_triangles(mesh.get_num_lods() - 1)
        if changed:
            unreal.EditorAssetLibrary.save_loaded_asset(mesh, False)
            counts["changed"] += 1
        else:
            counts["same"] += 1
        if done % 250 == 0:
            unreal.log(f"World LODs: {index + 1} of {len(meshes)} meshes ({done} in this shard), {counts}.")
            unload_world_packages()
    unreal.log(f"World LODs ({mode}, group {group}, shard {shard}/{shards}): {len(meshes)} registered meshes, "
               f"{len(lods)} SA LOD models; {counts}; reduced meshes: {near} triangles at LOD 0, "
               f"{far} at their last LOD; dithered transition {'off' if restoring else 'on'} "
               f"({dithered} parents changed).")


if __name__ == "__main__":
    main()
