"""Writes a comparable description of every asset under /Game (the editor half of tools/content_diff.py).

Run by tools/content_diff.py, not by hand:

    UnrealEditor-Cmd <project>/SaUnreal.uproject -run=pythonscript
        "-script=tools/ue_content_dump.py -SaDumpOut=<file.jsonl> -SaDumpShard=0/4" -unattended -nosplash -nullrhi

For each asset of shard i of n (assets sorted by package name, split by CRC-32 of the name) it
writes one JSON line:

- path, class, the asset registry's package dependencies and the asset's metadata tags;
- t3d: the asset exported as text by Unreal's T3D exporter (every property that differs from the
  class default, material expressions with their custom shader code, the texture source pixels as
  a hex payload, level actors with their components), one entry per line after normalisation:
  GUIDs and other identifiers Unreal makes up on every creation or save are masked (MASKS below);
  lines longer than LONG_LINE are kept as their key, length and SHA-256;
- mesh: for a static or skeletal mesh, per render LOD the vertex, triangle and section counts
  and a SHA-256 of Geometry Script's copy of that LOD's render data (positions, triangles,
  material ids, normals, vertex colours, every UV channel).

The editor loads the assets and exports them; it saves nothing. Errors of one asset are written
into its record ("error") and do not stop the dump.
"""
import array
import hashlib
import json
import os
import re
import sys
import tempfile
import time
import traceback
import zlib
from pathlib import Path

import unreal

LONG_LINE = 240
# Identifiers Unreal creates anew for the same content: random GUIDs of materials, expressions,
# parameters, meshes and actors. A texture source Id with bGuidIsHash=True is a hash of the
# pixels, which the payload line compares anyway.
MASKS = [
    (re.compile(r"\b[0-9A-F]{32}\b"), "<guid>"),
    (re.compile(r"\b[0-9A-F]{8}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{12}\b", re.I), "<guid>"),
    # Object names that carry a running number of the session that made them (Interchange and
    # transient helpers: InterchangeAssetImportData_0, ... _12).
    (re.compile(r"(Name=\"[A-Za-z]+)_\d+\""), r'\1_<n>"'),
]


def argument(name, default):
    for item in sys.argv[1:]:
        for part in item.split():
            if part.startswith(f"-{name}="):
                return part.split("=", 1)[1]
    return default


def normalise(text):
    lines = []
    for raw in text.splitlines():
        line = raw.strip()
        if not line:
            continue
        # Raw payloads (texture pixels as hex bytes) carry no identifiers; skip the masks there.
        if not line.startswith("CustomProperties"):
            for pattern, replacement in MASKS:
                line = pattern.sub(replacement, line)
        if len(line) > LONG_LINE:
            key = re.split(r"[=(\s]", line, 1)[0][:80]
            line = f"{key} <{len(line)} chars sha256 {hashlib.sha256(line.encode('utf-8')).hexdigest()[:24]}>"
        lines.append(line)
    return lines


def export_t3d(asset, folder):
    task = unreal.AssetExportTask()
    task.set_editor_property("object", asset)
    target = Path(folder) / "asset.t3d"
    if target.exists():
        target.unlink()
    task.set_editor_property("filename", str(target))
    for name, value in (("automated", True), ("prompt", False), ("replace_identical", True), ("selected", False)):
        task.set_editor_property(name, value)
    if not unreal.Exporter.run_asset_export_task(task) or not target.exists():
        return None
    text = target.read_bytes().decode("utf-8", errors="replace")
    return normalise(text)


def floats(values, fields):
    return array.array("f", [float(getattr(v, f)) for v in values for f in fields]).tobytes()


def static_mesh(mesh):
    lods = []
    for lod in range(mesh.get_num_lods()):
        entry = {"vertices": mesh.get_num_vertices(lod), "triangles": mesh.get_num_triangles(lod),
                 "sections": mesh.get_num_sections(lod)}
        read = unreal.GeometryScriptMeshReadLOD()
        read.set_editor_property("lod_type", unreal.GeometryScriptLODType.RENDER_DATA)
        read.set_editor_property("lod_index", lod)
        entry.update(geometry(lambda target: unreal.GeometryScript_AssetUtils.copy_mesh_from_static_mesh_v2(
            mesh, target, unreal.GeometryScriptCopyMeshFromAssetOptions(), read, True)))
        lods.append(entry)
    return {"lods": lods, "nanite": bool(mesh.get_editor_property("nanite_settings").get_editor_property("enabled"))}


def items(script_list):
    """A Geometry Script list (GeometryScriptVectorList, ...) as a Python list."""
    for name in dir(script_list):
        if name.startswith("convert_") and name.endswith("_to_array"):
            return list(getattr(script_list, name)())
    raise RuntimeError(f"No conversion to an array for {type(script_list).__name__}")


def geometry(copy):
    """SHA-256 of a Geometry Script copy of one LOD's render data: positions, triangles, material
    ids, normals, vertex colours and every UV channel (per vertex; the last value at a split)."""
    target = unreal.DynamicMesh()
    result = copy(target)
    outcome = result[-1] if isinstance(result, tuple) else result
    if outcome != unreal.GeometryScriptOutcomePins.SUCCESS:
        return {"geometry": f"copy failed: {outcome}"}
    queries = unreal.GeometryScript_MeshQueries
    digest = hashlib.sha256()
    _, positions, _ = queries.get_all_vertex_positions(target, False)
    positions = items(positions)
    digest.update(floats(positions, "xyz"))
    _, triangles, _ = queries.get_all_triangle_indices(target, False)
    digest.update(array.array("i", [c for t in items(triangles) for c in (t.x, t.y, t.z)]).tobytes())
    _, materials, has_materials = unreal.GeometryScript_Materials.get_all_triangle_material_i_ds(target)
    if has_materials:
        digest.update(array.array("i", items(materials)).tobytes())
    _, normals, valid_normals, _ = unreal.GeometryScript_Normals.get_mesh_per_vertex_normals(target, False)
    if valid_normals:
        digest.update(floats(items(normals), "xyz"))
    _, colours, valid_colours, _ = unreal.GeometryScript_VertexColors.get_mesh_per_vertex_colors(target, False)
    if valid_colours:
        digest.update(floats(items(colours), "rgba"))
    channels = queries.get_num_uv_sets(target)
    for channel in range(channels):
        _, uvs, valid, _, _ = unreal.GeometryScript_UVs.get_mesh_per_vertex_u_vs(target, channel)
        if valid:
            digest.update(floats(items(uvs), "xy"))
    return {"geometry_vertices": len(positions), "uv_channels": channels, "normals": bool(valid_normals),
            "colours": bool(valid_colours), "material_ids": bool(has_materials),
            "geometry_sha256": digest.hexdigest()[:32]}


def skeletal_mesh(mesh):
    lods = []
    count = mesh.get_lod_num() if hasattr(mesh, "get_lod_num") else 1
    for lod in range(max(count, 1)):
        read = unreal.GeometryScriptMeshReadLOD()
        read.set_editor_property("lod_index", lod)
        lods.append(geometry(lambda target: unreal.GeometryScript_AssetUtils.copy_mesh_from_skeletal_mesh(
            mesh, target, unreal.GeometryScriptCopyMeshFromAssetOptions(), read)))
    return {"lods": lods}


def describe(data, registry, folder):
    path = str(data.package_name)
    record = {"path": path, "class": str(data.asset_class_path.asset_name), "name": str(data.asset_name)}
    options = unreal.AssetRegistryDependencyOptions()
    record["deps"] = sorted(str(d) for d in registry.get_dependencies(data.package_name, options) or [])
    asset = data.get_asset()
    if asset is None:
        record["error"] = "did not load"
        return record
    tags = unreal.EditorAssetLibrary.get_metadata_tag_values(asset)
    if tags:
        record["tags"] = {str(k): str(v) for k, v in tags.items()}
    record["t3d"] = export_t3d(asset, folder)
    if isinstance(asset, unreal.StaticMesh):
        record["mesh"] = static_mesh(asset)
    elif isinstance(asset, unreal.SkeletalMesh):
        record["mesh"] = skeletal_mesh(asset)
    return record


def private_gb():
    """This process's private bytes in GB (Windows), for the progress lines."""
    if os.name != "nt":
        return 0.0
    import ctypes
    from ctypes import wintypes

    class Counters(ctypes.Structure):
        _fields_ = [("cb", wintypes.DWORD), ("PageFaultCount", wintypes.DWORD)] + [
            (name, ctypes.c_size_t) for name in ("PeakWorkingSetSize", "WorkingSetSize", "QuotaPeakPagedPoolUsage",
                                                 "QuotaPagedPoolUsage", "QuotaPeakNonPagedPoolUsage",
                                                 "QuotaNonPagedPoolUsage", "PagefileUsage", "PeakPagefileUsage")]
    counters = Counters()
    counters.cb = ctypes.sizeof(Counters)
    ctypes.windll.psapi.GetProcessMemoryInfo(ctypes.c_void_p(-1), ctypes.byref(counters),
                                             counters.cb)
    return counters.PagefileUsage / 2**30


def release(names):
    """Unloads the packages of the last assets and their dependencies. Editor assets are standalone
    objects that garbage collection keeps until their package is unloaded; without this the dump
    of 130 000 assets runs out of memory."""
    loaded = [package for package in (unreal.find_object(None, name) for name in sorted(names)) if package]
    names.clear()
    if loaded:
        unreal.EditorLoadingAndSavingUtils.unload_packages(loaded)
    unreal.SystemLibrary.collect_garbage()


def main():
    out = Path(argument("SaDumpOut", ""))
    if not out.name:
        raise RuntimeError("-SaDumpOut=<file.jsonl> is required")
    shard, shards = (int(v) for v in argument("SaDumpShard", "0/1").split("/"))
    roots = argument("SaDumpRoots", "/Game").split(",")
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    registry.search_all_assets(True)
    found = []
    for root in roots:
        found.extend(registry.get_assets(unreal.ARFilter(package_paths=[root], recursive_paths=True)))
    found = sorted(found, key=lambda d: (str(d.package_name), str(d.asset_name)))
    mine = [d for d in found if zlib.crc32(str(d.package_name).encode()) % shards == shard]
    limit = int(argument("SaDumpLimit", "0"))  # trial runs
    if limit:
        mine = mine[:limit]
    unreal.log(f"Content dump: {len(found)} assets, shard {shard}/{shards} has {len(mine)}.")
    start = time.time()
    folder = tempfile.mkdtemp(prefix="sa_content_dump_")
    errors = 0
    batch = set()
    # -SaDumpStart=k continues an interrupted shard after k assets (tools/content_diff.py restarts a
    # shard whose editor crashed on an asset, past that asset); progress names the asset in work.
    first = int(argument("SaDumpStart", "0"))
    progress = out.with_suffix(".progress")
    with out.open("a" if first else "w", encoding="utf-8") as stream:
        for index, data in enumerate(mine):
            if index < first:
                continue
            fields = (index, data.package_name, data.asset_name, data.asset_class_path.asset_name)
            progress.write_text(chr(9).join(str(f) for f in fields) + chr(10), encoding="utf-8")
            began = time.time()
            try:
                record = describe(data, registry, folder)
            except Exception:  # one asset must not stop the dump; the record says what failed
                record = {"path": str(data.package_name), "class": str(data.asset_class_path.asset_name),
                          "error": traceback.format_exc(limit=3)}
            if "error" in record:
                errors += 1
            record["seconds"] = round(time.time() - began, 3)
            stream.write(json.dumps(record, sort_keys=True) + "\n")
            batch.add(record["path"])
            batch.update(d for d in record.get("deps", []) if d.startswith("/Game/"))
            if index % 50 == 49:
                release(batch)
            if index % 1000 == 999:
                unreal.log(f"Content dump: {index + 1} of {len(mine)} ({time.time() - start:.0f} s, "
                           f"{private_gb():.1f} GB private).")
    unreal.log(f"Content dump complete: {len(mine)} assets, {errors} errors, {time.time() - start:.0f} s.")


main()
