import argparse
import hashlib
import json
from pathlib import Path
import struct
from urllib.parse import unquote, urlsplit


def sha256(path: Path) -> str:
    with path.open("rb") as source:
        return hashlib.file_digest(source, "sha256").hexdigest()


def describe(root: Path, relative: str) -> dict:
    path = (root / relative).resolve()
    if not path.is_relative_to(root):
        raise ValueError("Asset path escapes the content root")
    with path.open("rb") as source:
        header = source.read(20)
        if len(header) != 20:
            raise ValueError(f"Truncated GLB: {relative}")
        magic, version, total, length, kind = struct.unpack("<5I", header)
        if magic != 0x46546C67 or version != 2 or kind != 0x4E4F534A:
            raise ValueError(f"Expected a glTF 2 GLB with a JSON first chunk: {relative}")
        if total != path.stat().st_size or length > total - 20:
            raise ValueError(f"Invalid GLB length: {relative}")
        document = json.loads(source.read(length))
    if document.get("skins") or document.get("animations"):
        raise ValueError("The first import probe supports static geometry only")
    dependencies = []
    for item in document.get("images", []) + document.get("buffers", []):
        uri = item.get("uri", "")
        if uri and not uri.startswith("data:"):
            parts = urlsplit(uri)
            if parts.scheme or parts.netloc or parts.query or parts.fragment:
                raise ValueError(f"Only local relative dependency URIs are supported: {uri}")
            relative_uri = Path(unquote(parts.path))
            dependency = (path.parent / relative_uri).resolve(strict=True)
            if relative_uri.is_absolute() or not dependency.is_relative_to(root):
                raise ValueError(f"Dependency escapes the content root: {uri}")
            dependencies.append({"uri": uri, "source": str(dependency),
                                 "sha256": sha256(dependency)})
    metadata = []
    if "gtasa" in document.get("extras", {}):
        metadata.append({"location": "/extras/gtasa", "value": document["extras"]["gtasa"]})
    for collection in ("nodes", "meshes", "materials"):
        for index, item in enumerate(document.get(collection, [])):
            if "gtasa" in item.get("extras", {}):
                metadata.append({"location": f"/{collection}/{index}/extras/gtasa",
                                 "value": item["extras"]["gtasa"]})
    primitives = [primitive for mesh in document.get("meshes", [])
                  for primitive in mesh.get("primitives", [])]
    mesh_bounds = []
    for mesh in document.get("meshes", []):
        accessors = [document.get("accessors", [])[primitive["attributes"]["POSITION"]]
                     for primitive in mesh.get("primitives", [])
                     if "POSITION" in primitive.get("attributes", {})]
        if accessors and all("min" in accessor and "max" in accessor for accessor in accessors):
            minimum = [min(accessor["min"][axis] for accessor in accessors) for axis in range(3)]
            maximum = [max(accessor["max"][axis] for accessor in accessors) for axis in range(3)]
            mesh_bounds.append({"min_gltf_m": minimum, "max_gltf_m": maximum})
        else:
            mesh_bounds.append(None)
    return {
        "relative": path.relative_to(root).as_posix(),
        "source": str(path),
        "sha256": sha256(path),
        "meshes": len(document.get("meshes", [])),
        "materials": len(document.get("materials", [])),
        "dependencies": dependencies,
        "gtasa_metadata": metadata,
        "primitive_modes": [primitive.get("mode", 4) for primitive in primitives],
        "extensions_used": document.get("extensionsUsed", []),
        "mesh_bounds": mesh_bounds,
        "limitations": ["GTA extras, collision, external texture dictionaries, prelight and scene assembly are not interpreted"],
    }


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--content", required=True, type=Path)
    parser.add_argument("--asset", required=True, action="append")
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    root = args.content.resolve(strict=True)
    manifest = {"version": 1, "content_root": str(root),
                "assets": [describe(root, asset) for asset in args.asset]}
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8", newline="\n")
    print(f"Recorded {len(manifest['assets'])} static GLB sources; no game files changed.")

