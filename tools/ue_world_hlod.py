"""Far proxies of the world: one merged mesh per grid cell of HD instances (bug 188, stage B).

docs/notes/world-hlod.ru.md has the design. This script is its offline half: for each 250 m
cell of the map it merges the cell's HD instances (the IPL placements of the converted content,
tools/world_ipl.py) into one static mesh /Game/World/Hlod/Cell_<x>_<y>, from each mesh's LOD 0,
one section per material (no material baking: the proxy
draws with the same world material instances, prelight, night colour and fog). The streamer side
(drawing a cell's proxy beyond the HD reach instead of its instances) is not written yet.

Left out of a proxy, as the streamer must keep drawing them itself: SA's LOD models (the models
an IPL instance links to as its LOD), interior instances (IPL area != 0), models whose world
material blends (alpha, additive: their draw order matters; alpha-test is masked and merges) and object.dat objects
(they move and break). Time-of-day models (tobj) are not told apart yet: a proxy draws them
at every hour.

UStaticMeshEditorSubsystem (MergeStaticMeshActors) is not created in the -run=pythonscript
commandlet until its module is loaded: unreal.load_module("StaticMeshEditor") creates it. The
instances are spawned as StaticMeshActors in the commandlet's editor world, merged and destroyed.

The merge needs a renderer (bug 219): FMeshMergeHelpers::ExtractSections keeps a section's
material only if it has a shader resource for GMaxRHIShaderPlatform and otherwise silently
substitutes the engine's default surface material (WorldGridMaterial). A commandlet runs on the
null RHI unless -AllowCommandletRendering, so under -nullrhi every proxy came out with one
WorldGridMaterial slot: a lit material in the unlit world, drawn black. Generate with
-AllowCommandletRendering and without -nullrhi; merge_cell refuses a mesh with the default
material. No window opens (a commandlet has no viewport).

Why LOD 0 (bug 278): the first build took each mesh's last Unreal LOD (LargeProp LOD 3, 12.5 %
of the triangles). SA's buildings are low-poly already, and a quarter-kilometre skyscraper of a
few hundred triangles reduced to an eighth lost its silhouette (US Bank's steps became a cone,
roofs were cut) and its UVs smeared, while a proxy draws it from 400 m, where it still covers a
large part of the screen and where its own instance would still pick LOD 0. The proxy saves draw
calls (one section per material per cell), not triangles; -SaHlodLod=3 gives the old proxies.

    UnrealEditor-Cmd SaUnreal.uproject -run=pythonscript "-script=tools/ue_world_hlod.py -SaHlodRegion=1750,-2250,2750,-1250" -unattended -nosplash -AllowCommandletRendering
    UnrealEditor-Cmd SaUnreal.uproject -run=pythonscript "-script=tools/ue_world_hlod.py -SaWorldHlod=restore" -unattended -nosplash -nullrhi

Options (inside the -script string):
    -SaWorldHlod=generate|restore     build the proxies (default) or delete /Game/World/Hlod
    -SaHlodRegion=<x0,y0,x1,y1>       only the cells that overlap this GTA box (metres)
    -SaHlodCell=<metres>              cell size (250)
    -SaHlodLod=<n>                    the LOD of each mesh the proxy takes (0; clamped per mesh)
    -SaContent=<dir>                  the converted content (the IPLs)

Writes Content/World/Hlod/HlodRegistry.txt: cell x, cell y, mesh, instances, distinct models,
sections, triangles, the cell's GTA box, the mesh origin (GTA), the IPL keys of its instances and
the instances as model@x,y,z (what the streamer matches its entities by); and
Content/World/Hlod/HlodLods.txt: SA's LOD instances whose children are all in proxies, with the
cells of those children (the streamer hides them where the proxies draw).
"""
from collections import defaultdict
import math
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from sa_paths import lookup as sa_lookup  # noqa: E402
from region_manifest import ipl_files  # noqa: E402
from world_coordinates import gta_position_to_unreal, gta_rotation_to_unreal, ipl_game_rotation  # noqa: E402
from world_ipl import ContentPaths, placements  # noqa: E402
import ue_world_lods  # noqa: E402

CONTENT = sa_lookup("SA_CONTENT_ROOT")
# tools/run_content_scripts.ps1 runs this script with a renderer (bug 219).
NEEDS_RENDERER = True
ROOT = "/Game/World/Hlod"
TAG = "SaWorldHlod"
BLENDED_PARENTS = ("M_GtaWorld_Alpha", "M_GtaWorld_Additive")


def argument(name, default):
    return ue_world_lods.argument(name, default)


def all_rows(content):
    paths = ContentPaths(content)
    main_ipls, streamed = ipl_files(paths)
    rows, lod_targets, _ = placements(paths, main_ipls, streamed)
    return rows, lod_targets


def eligible_rows(rows, lod_targets):
    """IPL rows a proxy may take, with the model ids of SA's LODs left out."""
    by_key = {row["key"]: row for row in rows}
    lod_models = {int(by_key[key]["model_id"]) for key in lod_targets if key in by_key}
    return [row for row in rows if int(row["model_id"]) not in lod_models and (row["flags"] & 0xFF) == 0]


def token(row):
    """How the streamer finds the instance among its entities: model id and IPL position (the
    float32 values of the IPL, as sa::WorldStreaming keeps them)."""
    x, y, z = row["position"]
    return f"{int(row['model_id'])}@{x!r},{y!r},{z!r}"


def write_lods(path, rows, registry_lines):
    """HlodLods.txt: SA's LOD instances whose every IPL child is in a proxy, with the cells of
    those children. The streamer hides such a LOD where all those cells draw their proxy."""
    cell_of = {}
    for line in registry_lines:
        columns = line.split("\t")
        for key in columns[9].split(","):
            if key:
                cell_of[key] = f"{columns[0]},{columns[1]}"
    by_key = {row["key"]: row for row in rows}
    children = defaultdict(list)
    for row in rows:
        if row.get("lod_key"):
            children[row["lod_key"]].append(row["key"])
    out = []
    for lod_key, keys in sorted(children.items()):
        if lod_key in by_key and all(key in cell_of for key in keys):
            out.append(f"{token(by_key[lod_key])}\t{';'.join(sorted({cell_of[key] for key in keys}))}")
    path.write_text("# lod instance (model@x,y,z)\tcells of its children (x,y;...)\n" + "\n".join(out) + "\n",
                    encoding="utf-8")
    return len(out), len(children)


def object_dat_models(content):
    """Model names of data/object.dat (CObject models), upper case."""
    path = Path(content) / "data" / "object.dat"
    names = set()
    if path.exists():
        for line in path.read_text(encoding="latin-1").splitlines():
            line = line.split(";")[0].strip()
            if line and not line.startswith("*"):
                names.add(line.replace(",", " ").split()[0].upper())
    return names


def blends(mesh):
    """The mesh uses a blended world material (M_GtaWorld_Alpha, M_GtaWorld_Additive)."""
    for slot in mesh.get_editor_property("static_materials"):
        material = slot.get_editor_property("material_interface")
        while isinstance(material, unreal.MaterialInstance):
            material = material.get_editor_property("parent")
        if material is not None and material.get_name() in BLENDED_PARENTS:
            return True
    return False


def transform(row):
    rotation = gta_rotation_to_unreal(ipl_game_rotation(row["ipl_rotation"], row["flags"]))
    return unreal.Transform(location=unreal.Vector(*gta_position_to_unreal(row["position"])),
                            rotation=unreal.Quat(*rotation).rotator(), scale=unreal.Vector(1, 1, 1))


def merge_cell(name, rows, meshes, lod, subsystem, actors, pivot):
    # EditorActorSubsystem.spawn_actor_from_object places through the level editor viewport's
    # factories and spawns nothing in the commandlet; spawn_actor_from_class does.
    # A cell built before is replaced, not merged beside under another name.
    for old in (f"{ROOT}/{name}", f"{ROOT}/SM_{name}"):
        if unreal.EditorAssetLibrary.does_asset_exist(old):
            unreal.EditorAssetLibrary.delete_asset(old)
    spawned = []
    for row in rows:
        actor = actors.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(0, 0, 0))
        actor.static_mesh_component.set_static_mesh(meshes[int(row["model_id"])])
        actor.set_actor_transform(transform(row), False, False)
        spawned.append(actor)
    settings = unreal.MeshMergingSettings()
    settings.set_editor_property("merge_materials", False)
    settings.set_editor_property("merge_physics_data", False)
    settings.set_editor_property("generate_light_map_uv", False)
    # The day prelight is the vertex colour (M_GtaWorld): without this the merge
    # (FStaticMeshOperations::AppendMeshDescription, bMergeVertexColor) leaves every vertex white.
    settings.set_editor_property("bake_vertex_data_to_mesh", True)
    # The mesh's origin is the cell's centre at GTA z 0 (HlodRegistry pivot): the streamer places
    # the proxy there, and the vertices stay small enough for float precision.
    settings.set_editor_property("pivot_type", unreal.MeshMergePivotType.CUSTOM)
    settings.set_editor_property("custom_pivot_location", unreal.Vector(*gta_position_to_unreal(pivot)))
    settings.set_editor_property("lod_selection_type", unreal.MeshLODSelectionType.SPECIFIC_LOD)
    settings.set_editor_property("specific_lod", lod)
    options = unreal.MergeStaticMeshActorsOptions()
    options.set_editor_property("base_package_name", f"{ROOT}/{name}")
    options.set_editor_property("destroy_source_actors", True)
    options.set_editor_property("spawn_merged_actor", False)
    options.set_editor_property("mesh_merging_settings", settings)
    # Python drops the bool result and returns the merged actor alone, None without
    # spawn_merged_actor: the mesh asset below is the check.
    subsystem.merge_static_mesh_actors(spawned, options)
    for actor in spawned:
        if unreal.SystemLibrary.is_valid(actor):
            actor.destroy_actor()
    mesh = unreal.load_asset(f"{ROOT}/{name}.{name}")
    if not isinstance(mesh, unreal.StaticMesh):
        # MergeStaticMeshActors names the package after base_package_name with an SM_ prefix.
        mesh = unreal.load_asset(f"{ROOT}/SM_{name}.SM_{name}")
    if not isinstance(mesh, unreal.StaticMesh):
        raise RuntimeError(f"no merged mesh for {name}")
    default = unreal.Material.get_default_material(unreal.MaterialDomain.MD_SURFACE)         if hasattr(unreal.Material, "get_default_material") else None
    for slot in mesh.get_editor_property("static_materials"):
        material = slot.get_editor_property("material_interface")
        path = material.get_path_name() if material else ""
        if material is None or path.startswith("/Engine/") or (default is not None and material == default):
            raise RuntimeError(f"{name}: slot {slot.get_editor_property('material_slot_name')} merged as "
                               f"'{path or None}' instead of a world material; the merge needs a renderer "
                               f"(-AllowCommandletRendering, not -nullrhi)")
    unreal.EditorAssetLibrary.set_metadata_tag(mesh, TAG, f"lod={lod}")
    unreal.EditorAssetLibrary.save_loaded_asset(mesh, False)
    return mesh


def main():
    mode = argument("SaWorldHlod", "generate")
    library = unreal.EditorAssetLibrary
    project = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()))
    registry_path = project / "World" / "Hlod" / "HlodRegistry.txt"
    if mode == "restore":
        removed = library.delete_directory(ROOT) if library.does_directory_exist(ROOT) else False
        for path in (registry_path, registry_path.parent / "HlodLods.txt"):
            if path.exists():
                path.unlink()
        unreal.log(f"World HLOD (restore): {ROOT} {'deleted' if removed else 'absent'}.")
        return
    unreal.load_module("StaticMeshEditor")
    subsystem = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    if subsystem is None or actors is None:
        raise RuntimeError("StaticMeshEditorSubsystem / EditorActorSubsystem missing")
    cell = float(argument("SaHlodCell", "250"))
    lod = int(argument("SaHlodLod", "0"))
    region = argument("SaHlodRegion", "")
    box = [float(v) for v in region.split(",")] if region else None
    content = argument("SaContent", CONTENT)

    registry = ue_world_lods.registry()
    objects = object_dat_models(content)
    rows_all, lod_targets = all_rows(content)
    cells = defaultdict(list)
    for row in eligible_rows(rows_all, lod_targets):
        x, y = row["position"][0], row["position"][1]
        if box and not (box[0] <= x < box[2] and box[1] <= y < box[3]):
            continue
        if int(row["model_id"]) in registry:
            cells[(math.floor(x / cell), math.floor(y / cell))].append(row)

    meshes = {}
    skipped = defaultdict(int)
    lines = []
    totals = defaultdict(int)
    for (cx, cy), rows in sorted(cells.items()):
        kept = []
        for row in rows:
            model = int(row["model_id"])
            if model not in meshes:
                mesh = unreal.load_asset(registry[model])
                meshes[model] = mesh if isinstance(mesh, unreal.StaticMesh) else None
            mesh = meshes[model]
            if mesh is None:
                skipped["missing"] += 1
            elif mesh.get_name().upper() in objects:
                skipped["object_dat"] += 1
            elif blends(mesh):
                skipped["blended"] += 1
            else:
                kept.append(row)
        if not kept:
            continue
        name = f"Cell_{cx}_{cy}".replace("-", "m")
        pivot = ((cx + 0.5) * cell, (cy + 0.5) * cell, 0.0)
        merged = merge_cell(name, kept, meshes, lod, subsystem, actors, pivot)
        models = len({int(r["model_id"]) for r in kept})
        sections = merged.get_num_sections(0)
        triangles = merged.get_num_triangles(0)
        full = sum(meshes[int(r["model_id"])].get_num_triangles(0) for r in kept)
        totals["cells"] += 1
        totals["instances"] += len(kept)
        totals["models"] += models
        totals["sections"] += sections
        totals["triangles"] += triangles
        totals["full_triangles"] += full
        lines.append("\t".join(map(str, [cx, cy, merged.get_path_name(), len(kept), models, sections, triangles,
                                         f"{cx * cell},{cy * cell},{(cx + 1) * cell},{(cy + 1) * cell}", f"{pivot[0]},{pivot[1]},0",
                                         ",".join(r["key"] for r in kept), ";".join(token(r) for r in kept)])))
        unreal.log(f"World HLOD: {name}: {len(kept)} instances of {models} models -> {sections} sections, "
                   f"{triangles} triangles (LOD 0 of the instances: {full}).")
        unreal.SystemLibrary.collect_garbage()
    registry_path.parent.mkdir(parents=True, exist_ok=True)
    header = "# cell_x\tcell_y\tmesh\tinstances\tmodels\tsections\ttriangles\tgta_box\tgta_pivot\tipl_keys\tinstances\n"
    # A region run keeps the other cells' rows of an earlier run (rows of the older format without
    # the instance column are dropped: their cells must be built again).
    built = {tuple(line.split("\t")[:2]) for line in lines}
    if registry_path.exists():
        for line in registry_path.read_text(encoding="utf-8").splitlines():
            if (line and not line.startswith("#") and tuple(line.split("\t")[:2]) not in built
                    and len(line.split("\t")) >= 11):
                lines.append(line)
    registry_path.write_text(header + "\n".join(sorted(lines)) + "\n", encoding="utf-8")
    covered, linked = write_lods(registry_path.parent / "HlodLods.txt", rows_all, lines)
    totals["sa_lods_covered"] = covered
    totals["sa_lods"] = linked
    unreal.log(f"World HLOD (generate, cell {cell:g} m, LOD {lod}, region {region or 'all'}): {dict(totals)}; "
               f"left to the streamer: {dict(skipped)}; registry {registry_path}.")


if __name__ == "__main__":
    main()
