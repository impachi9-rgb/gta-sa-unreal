import hashlib
import json
import os
from pathlib import Path
import re

import unreal


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def import_probe() -> None:
    project = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
    manifest_path = Path(os.environ.get(
        "SA_RESOURCE_PROBE_MANIFEST", str(project / "references/probe-assets.json")))
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    report = {"engine": unreal.SystemLibrary.get_engine_version(), "assets": []}
    assets = unreal.AssetToolsHelpers.get_asset_tools()
    for entry in manifest["assets"]:
        source = Path(entry["source"])
        actual_hash = sha256(source)
        if actual_hash != entry["sha256"]:
            raise RuntimeError(f"Source changed since the manifest was created: {source}")
        for dependency in entry["dependencies"]:
            path = Path(dependency["source"])
            if sha256(path) != dependency["sha256"]:
                raise RuntimeError(f"Dependency changed since the manifest was created: {path}")
        name = re.sub(r"[^A-Za-z0-9_]", "_", source.stem)
        destination = f"/Game/ResourceProbe/{name}_{actual_hash[:12]}"
        if unreal.EditorAssetLibrary.does_directory_exist(destination):
            raise RuntimeError(f"Probe destination already exists; inspect it before retrying: {destination}")
        task = unreal.AssetImportTask()
        task.set_editor_property("filename", str(source))
        task.set_editor_property("destination_path", destination)
        task.set_editor_property("automated", True)
        task.set_editor_property("replace_existing", False)
        task.set_editor_property("save", True)
        assets.import_asset_tasks([task])
        paths = list(task.get_editor_property("imported_object_paths"))
        meshes = [path for path in paths
                  if isinstance(unreal.EditorAssetLibrary.load_asset(path), unreal.StaticMesh)]
        if not meshes:
            raise RuntimeError(f"No static mesh imported from {source}; inspect the Interchange log")
        geometry = []
        for mesh_path in meshes:
            mesh = unreal.EditorAssetLibrary.load_asset(mesh_path)
            extent = mesh.get_bounds().box_extent
            geometry.append({"mesh": mesh_path,
                             "dimensions_cm": [extent.x * 2, extent.y * 2, extent.z * 2],
                             "material_slots": len(mesh.get_editor_property("static_materials"))})
        if len(geometry) == 1 and len(entry["mesh_bounds"]) == 1 and entry["mesh_bounds"][0]:
            bounds = entry["mesh_bounds"][0]
            expected = sorted((high - low) * 100 for high, low in zip(bounds["max_gltf_m"], bounds["min_gltf_m"]))
            actual = sorted(geometry[0]["dimensions_cm"])
            if any(abs(left - right) > 0.1 for left, right in zip(expected, actual)):
                raise RuntimeError(f"Imported mesh dimensions differ from the metre-to-centimetre source bounds: {expected} vs {actual}")
        report["assets"].append({"source_sha256": actual_hash, "dependencies": entry["dependencies"], "objects": paths,
                                  "static_meshes": meshes, "geometry": geometry, "limitations": entry["limitations"]})
    output = project / "references/ue-import-result.json"
    output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    unreal.log(f"Imported static GLB probe; report: {output}")


import_probe()

