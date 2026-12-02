"""Checks that the imported world meshes carry the prelight the world material reads (read only).

M_GtaWorld and its copies (tools/ue_world_import.py) take the day prelight from the vertex colours
and the night prelight from UV channels 1 and 2, where tools/world_glb.py writes the night colour
as game bytes / 255 (TEXCOORD_1 = red, green; TEXCOORD_2 = blue, alpha). Anything the static mesh
build writes into those channels (generated lightmap UVs, a reduced LOD that drops a channel)
replaces the night colour, and the material blends it in by the day/night balance.

For each model this script reads LOD 0 of the cooked render data (Geometry Script's copy, as
tools/ue_content_dump.py does) and the model's glb in the converted content, and reports per
channel how many render vertices hold a value the glb has:

- uv1, uv2: the night bytes / 255 (from _NIGHT_COLOR, or COLOR_0 without it), to 1e-3;
- colour: the day colour (COLOR_0, linear) to one 8-bit step;
- lightmap: the mesh's build settings (generate_lightmap_u_vs, src/dst index) and
  light_map_coordinate_index.

A channel whose share is far below 100 % does not hold the prelight. Nothing is saved.

    UnrealEditor-Cmd SaUnreal.uproject -run=pythonscript "-script=tools/ue_world_prelight_audit.py -SaModels=veg_palmbig14,sm_bevhiltreepv,capitRec1_LAwN" -unattended -nosplash -nullrhi

-SaModels= names models (default: the three of the black-surface report); -SaAll=1 audits every
model of Content/World/WorldRegistry.txt that has a glb (slow) and lists only the failing ones.
-SaReport=<file> also writes the lines there.
"""
import sys
from pathlib import Path

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from sa_paths import sa_path  # noqa: E402
from world_glb import accessor_values, read_glb, srgb_byte  # noqa: E402

DEFAULT_MODELS = ["veg_palmbig14", "sm_bevhiltreepv", "capitRec1_LAwN"]


def argument(name, default=""):
    for item in sys.argv[1:]:
        for part in item.split():
            if part.startswith(f"-{name}="):
                return part.split("=", 1)[1]
    return default


def items(script_list):
    for name in dir(script_list):
        if name.startswith("convert_") and name.endswith("_to_array"):
            return list(getattr(script_list, name)())
    raise RuntimeError(f"No conversion to an array for {type(script_list).__name__}")


def expected(glb):
    """Night (uv1, uv2) pairs and day colours of every vertex the glb's meshes use."""
    document, chunks = read_glb(glb)
    binary = chunks[0][1]
    uv1, uv2, day = set(), set(), set()
    for mesh in document.get("meshes", []):
        for primitive in mesh["primitives"]:
            attributes = primitive["attributes"]
            source = attributes.get("_NIGHT_COLOR", attributes.get("COLOR_0"))
            if source is not None:
                for row in accessor_values(document, binary, source):
                    b = [srgb_byte(v) for v in row[:3]] + [round(min(max(row[3], 0.0), 1.0) * 255)]
                    uv1.add((b[0], b[1]))
                    uv2.add((b[2], b[3]))
            if "COLOR_0" in attributes:
                for row in accessor_values(document, binary, attributes["COLOR_0"]):
                    day.add(tuple(round(min(max(v, 0.0), 1.0) * 255) for v in row[:3]))
    return uv1, uv2, day


def near_byte_pair(value, pairs):
    key = (round(value.x * 255), round(value.y * 255))
    return abs(value.x * 255 - key[0]) < 0.26 and abs(value.y * 255 - key[1]) < 0.26 and key in pairs


def near_colour(colour, colours):
    for c in (colour.r, colour.g, colour.b):
        if c < -0.01 or c > 1.01:
            return False
    rgb = tuple(round(c * 255) for c in (colour.r, colour.g, colour.b))
    return any(all(abs(a - b) <= 1 for a, b in zip(rgb, d)) for d in colours)


def audit(name, mesh_path, glb):
    mesh = unreal.EditorAssetLibrary.load_asset(mesh_path)
    settings = unreal.EditorStaticMeshLibrary.get_lod_build_settings(mesh, 0)
    lightmap = (f"generate_lightmap_uvs={settings.get_editor_property('generate_lightmap_u_vs')} "
                f"src={settings.get_editor_property('src_lightmap_index')} "
                f"dst={settings.get_editor_property('dst_lightmap_index')} "
                f"light_map_coordinate_index={mesh.get_editor_property('light_map_coordinate_index')}")
    read = unreal.GeometryScriptMeshReadLOD()
    read.set_editor_property("lod_type", unreal.GeometryScriptLODType.RENDER_DATA)
    read.set_editor_property("lod_index", 0)
    target = unreal.DynamicMesh()
    result = unreal.GeometryScript_AssetUtils.copy_mesh_from_static_mesh_v2(
        mesh, target, unreal.GeometryScriptCopyMeshFromAssetOptions(), read, True)
    outcome = result[-1] if isinstance(result, tuple) else result
    if outcome != unreal.GeometryScriptOutcomePins.SUCCESS:
        return False, f"{name}: render data copy failed ({outcome}); {lightmap}"
    uv1, uv2, day = expected(glb)
    channels = unreal.GeometryScript_MeshQueries.get_num_uv_sets(target)
    parts = [f"{name}: {channels} UV channels; {lightmap}"]
    ok = True
    for channel, pairs in ((1, uv1), (2, uv2)):
        if channel >= channels:
            parts.append(f"uv{channel} missing")
            ok = False
            continue
        _, uvs, valid, _, _ = unreal.GeometryScript_UVs.get_mesh_per_vertex_u_vs(target, channel)
        uvs = items(uvs)
        hits = sum(1 for uv in uvs if near_byte_pair(uv, pairs))
        outside = sum(1 for uv in uvs if not (-1e-4 <= uv.x <= 1.0001 and -1e-4 <= uv.y <= 1.0001))
        samples = ", ".join(f"({uv.x:.4f}, {uv.y:.4f})" for uv in uvs[:3])
        parts.append(f"uv{channel} night bytes {hits}/{len(uvs)} ({outside} outside 0..1; first {samples})")
        ok &= hits == len(uvs)
    _, colours, valid_colours, _ = unreal.GeometryScript_VertexColors.get_mesh_per_vertex_colors(target, False)
    if valid_colours:
        colours = items(colours)
        hits = sum(1 for c in colours if near_colour(c, day))
        parts.append(f"colour day linear {hits}/{len(colours)}")
        ok &= hits == len(colours)
    else:
        parts.append("no vertex colours")
        ok = False
    return ok, "; ".join(parts)


def registry():
    project = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
    meshes = {}
    for line in (project / "Content/World/WorldRegistry.txt").read_text(encoding="utf-8").splitlines():
        fields = line.split("\t")
        if len(fields) >= 2 and fields[0].lstrip("-").isdigit():
            meshes[fields[1].rsplit(".", 1)[-1]] = fields[1]
    return meshes


def main():
    content = Path(sa_path("SA_CONTENT_ROOT"))
    glbs = {path.stem.casefold(): path for path in (content / "objects").rglob("*.glb")}
    meshes = registry()
    audit_all = argument("SaAll") == "1"
    names = sorted(meshes) if audit_all else [n for n in argument("SaModels", ",".join(DEFAULT_MODELS)).split(",") if n]
    lines, failing = [], 0
    for name in names:
        glb = glbs.get(name.casefold())
        if name not in meshes or glb is None:
            if not audit_all:
                lines.append(f"{name}: {'no mesh' if name not in meshes else 'no glb'}")
            continue
        ok, line = audit(name, meshes[name], glb)
        failing += 0 if ok else 1
        if not ok or not audit_all:
            lines.append(("" if ok else "MISMATCH ") + line)
    lines.append(f"World prelight audit: {len(names)} model(s), {failing} with channels that do not hold the prelight.")
    for line in lines:
        unreal.log(f"Prelight audit: {line}")
    report = argument("SaReport")
    if report:
        Path(report).write_text("\n".join(lines) + "\n", encoding="utf-8")


main()
