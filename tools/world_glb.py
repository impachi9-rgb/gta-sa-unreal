import copy
import json
from pathlib import Path
import struct

from probe_manifest import describe, sha256

PROFILE = "static-visible-v2"
BIN_CHUNK = 0x004E4942
COMPONENTS = {"VEC3": 3, "VEC4": 4}
NORMALIZED = {5121: ("B", 255), 5123: ("H", 65535)}


def read_glb(path):
    data = path.read_bytes()
    if len(data) < 20 or data[:4] != b"glTF":
        raise ValueError(f"Invalid GLB header: {path}")
    _, version, total = struct.unpack_from("<III", data)
    if version != 2 or total != len(data):
        raise ValueError(f"Invalid GLB length/version: {path}")
    chunks = []
    offset = 12
    while offset < total:
        length, kind = struct.unpack_from("<II", data, offset)
        if length % 4 or offset + 8 + length > total:
            raise ValueError(f"Invalid GLB chunk: {path}")
        chunks.append((kind, data[offset+8:offset+8+length]))
        offset += 8 + length
    if not chunks or chunks[0][0] != 0x4E4F534A:
        raise ValueError("Missing GLB JSON chunk")
    return json.loads(chunks[0][1]), chunks[1:]


def visible_document(document):
    result = copy.deepcopy(document)
    if result.get("skins") or result.get("animations"):
        raise ValueError("Animated resources require the animation path")
    nodes = result.get("nodes", [])
    roots = result["scenes"][result.get("scene", 0)]["nodes"]
    render_nodes = []
    removed = []
    visited = set()

    def visit(index, state="ok", excluded=False):
        if index in visited:
            raise ValueError("Shared/cyclic scene node requires a separate instance path")
        visited.add(index)
        node = nodes[index]
        metadata = node.get("extras", {}).get("gtasa", {})
        state = metadata.get("state", state)
        excluded = excluded or "collision" in metadata or metadata.get("role") == "breakable"
        if "mesh" in node:
            if excluded or state == "damaged":
                removed.append({"node": index, "name": node.get("name", ""), "mesh": node.pop("mesh")})
            else:
                render_nodes.append(index)
        for child in node.get("children", []):
            visit(child, state, excluded)

    for index in roots:
        visit(index)
    if not render_nodes:
        raise ValueError("Resource has no undamaged visible geometry")
    used_meshes = sorted({nodes[index]["mesh"] for index in render_nodes})
    remap_mesh = {old: new for new, old in enumerate(used_meshes)}
    result["meshes"] = [result["meshes"][index] for index in used_meshes]
    for index, node in enumerate(nodes):
        if index not in visited:
            node.pop("mesh", None)
        if "mesh" in node:
            node["mesh"] = remap_mesh[node["mesh"]]
    materials = sorted({primitive["material"] for mesh in result["meshes"]
                        for primitive in mesh["primitives"] if "material" in primitive})
    mapping = {old: new for new, old in enumerate(materials)}
    result["materials"] = [result.get("materials", [])[index] for index in materials]
    for mesh in result["meshes"]:
        for primitive in mesh["primitives"]:
            if "material" in primitive:
                primitive["material"] = mapping[primitive["material"]]
    # Preserve ordinary PNG sources for Interchange; the original DDS metadata stays in the manifest.
    for texture in result.get("textures", []):
        if "MSFT_texture_dds" in texture.get("extensions", {}):
            if "source" not in texture:
                raise ValueError("DDS-only texture requires a native DDS import path")
            del texture["extensions"]["MSFT_texture_dds"]
    for key in ("extensionsUsed", "extensionsRequired"):
        if "MSFT_texture_dds" in result.get(key, []):
            result[key].remove("MSFT_texture_dds")
    return result, removed, render_nodes


def srgb_byte(linear):
    # The Resource System loader turns linear vertex colours into the game's sRGB bytes.
    linear = min(max(linear, 0.0), 1.0)
    encoded = linear * 12.92 if linear <= 0.0031308 else 1.055 * linear ** (1 / 2.4) - 0.055
    return round(encoded * 255)


def accessor_values(document, binary, index):
    accessor = document["accessors"][index]
    if "sparse" in accessor or accessor["type"] not in COMPONENTS:
        raise ValueError("Vertex colours require a dense VEC3/VEC4 accessor")
    view = document["bufferViews"][accessor["bufferView"]]
    if view.get("buffer", 0) != 0:
        raise ValueError("Vertex colours must live in the GLB binary chunk")
    count = COMPONENTS[accessor["type"]]
    if accessor["componentType"] == 5126:
        code, scale = "f", 1.0
    elif accessor.get("normalized") and accessor["componentType"] in NORMALIZED:
        code, scale = NORMALIZED[accessor["componentType"]]
    else:
        raise ValueError("Vertex colours must be float or normalized integers")
    layout = struct.Struct("<" + code * count)
    stride = view.get("byteStride", layout.size)
    start = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
    rows = [[value / scale for value in layout.unpack_from(binary, start + row * stride)]
            for row in range(accessor["count"])]
    return [row if count == 4 else row + [1.0] for row in rows]


def add_vertex_color_texcoords(document, binary):
    """Expose night colours (or day colours without them) as game bytes / 255 in TEXCOORD_1/2.

    Unreal keeps COLOR_0 as sRGB bytes; extra UV channels are the only per-vertex
    floats Interchange carries, so the material can blend in the game's byte space.
    """
    binary = bytearray(binary)
    buffer_views = document.setdefault("bufferViews", [])
    accessors = document.setdefault("accessors", [])
    for mesh in document["meshes"]:
        for primitive in mesh["primitives"]:
            attributes = primitive["attributes"]
            source = attributes.get("_NIGHT_COLOR", attributes.get("COLOR_0"))
            if source is None:
                continue
            if "TEXCOORD_1" in attributes or "TEXCOORD_2" in attributes:
                raise ValueError("Night-colour channels collide with authored UV sets")
            colours = [[srgb_byte(value) for value in row[:3]] + [round(min(max(row[3], 0.0), 1.0) * 255)]
                       for row in accessor_values(document, binary, source)]
            for name, first in (("TEXCOORD_1", 0), ("TEXCOORD_2", 2)):
                binary += b"\x00" * (-len(binary) % 4)
                payload = b"".join(struct.pack("<2f", row[first] / 255, row[first + 1] / 255) for row in colours)
                buffer_views.append({"buffer": 0, "byteOffset": len(binary), "byteLength": len(payload)})
                binary += payload
                accessors.append({"bufferView": len(buffer_views) - 1, "componentType": 5126,
                                  "count": len(colours), "type": "VEC2"})
                attributes[name] = len(accessors) - 1
    binary += b"\x00" * (-len(binary) % 4)
    document["buffers"][0]["byteLength"] = len(binary)
    return bytes(binary)


def prepare(paths, logical, staging):
    original = paths.resolve(logical)
    relative = original.relative_to(paths.root).as_posix()
    description = describe(paths.root, relative)
    document, chunks = read_glb(original)
    derived, removed, render_nodes = visible_document(document)
    if not chunks or chunks[0][0] != BIN_CHUNK:
        raise ValueError(f"Missing GLB binary chunk: {original}")
    chunks = [(BIN_CHUNK, add_vertex_color_texcoords(derived, chunks[0][1]))] + chunks[1:]
    destination = staging / relative
    destination.parent.mkdir(parents=True, exist_ok=True)
    for dependency in description["dependencies"]:
        source = Path(dependency["source"])
        copied = staging / source.relative_to(paths.root)
        copied.parent.mkdir(parents=True, exist_ok=True)
        if copied.exists() and sha256(copied) != dependency["sha256"]:
            raise ValueError(f"Staged dependency conflicts with its source: {copied}")
        if not copied.exists():
            copied.write_bytes(source.read_bytes())
    payload = json.dumps(derived, separators=(",", ":"), ensure_ascii=True).encode()
    payload += b" " * (-len(payload) % 4)
    encoded = struct.pack("<II", len(payload), 0x4E4F534A) + payload
    for kind, chunk in chunks:
        encoded += struct.pack("<II", len(chunk), kind) + chunk
    encoded = struct.pack("<III", 0x46546C67, 2, len(encoded) + 12) + encoded
    if destination.exists() and destination.read_bytes() != encoded:
        raise ValueError("Staged GLB differs; use a new preparation output directory")
    destination.write_bytes(encoded)
    description.update(prepared_source=str(destination), prepared_sha256=sha256(destination),
                       preparation_profile=PROFILE, removed_mesh_nodes=removed,
                       render_nodes=render_nodes, render_meshes=len(derived["meshes"]))
    return description, document

