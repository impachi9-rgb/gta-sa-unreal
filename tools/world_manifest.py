import argparse
import json
import math
from pathlib import Path
import struct

from probe_manifest import sha256
from world_coordinates import gta_position_to_unreal, gta_rotation_to_unreal, ipl_game_rotation, rotate
from world_glb import prepare
from world_ipl import ContentPaths, definitions, placements


def metadata_for(paths, definition):
    path = paths.resolve(definition["glb"])
    with path.open("rb") as source:
        header = source.read(20)
        if len(header) != 20:
            raise ValueError(f"Truncated GLB: {path}")
        magic, version, total, length, kind = struct.unpack("<5I", header)
        if magic != 0x46546C67 or version != 2 or kind != 0x4E4F534A or length > total - 20:
            raise ValueError(f"Invalid GLB: {path}")
        document = json.loads(source.read(length))
    roots = [node.get("extras", {}).get("gtasa", {}) for node in document.get("nodes", [])
             if node.get("extras", {}).get("gtasa", {}).get("role") == "root"]
    if len(roots) != 1 or roots[0].get("legacyId") != definition["id"]:
        raise ValueError(f"GLB identity does not match the registered IDE: {path}")
    return roots[0]


def overlaps(row, metadata, center, extent):
    bounds = metadata.get("collisionBounds")
    if not bounds:
        return abs(row["position"][0]-center[0]) <= extent and abs(row["position"][1]-center[1]) <= extent
    center_local = bounds["center"]
    transformed = rotate(ipl_game_rotation(row["ipl_rotation"], row["flags"]), center_local)
    radius = bounds["radius"]
    x, y = [row["position"][i] + transformed[i] for i in range(2)]
    return abs(x-center[0]) <= extent+radius and abs(y-center[1]) <= extent+radius


AREA_EVERYWHERE = 13


def build(content, center, extent, lod_extent, output):
    paths = ContentPaths(content)
    models, main_ipls, inputs = definitions(paths, ["maps/default.dat", "maps/gta.dat"])
    stream_path = paths.resolve("maps/streaming.json")
    stream = json.loads(stream_path.read_text(encoding="utf-8"))
    streamed = [name for name in stream["resources"] if name.lower().endswith(".ipl")]
    rows, lod_targets, ipl_inputs = placements(paths, main_ipls, streamed)
    inputs += [stream_path] + ipl_inputs
    by_glb = {definition["glb"].casefold(): identifier for identifier, definition in models.items()}
    metadata = {}
    all_by_key = {row["key"]: row for row in rows}
    # CEntity::m_NumLodChildren counts every child in the registered IPLs, not only the crop.
    children = {}
    for row in rows:
        if row["lod_key"]:
            children[row["lod_key"]] = children.get(row["lod_key"], 0) + 1

    def outside(row):
        return row["flags"] & 255 not in (0, AREA_EVERYWHERE)

    def meta(row):
        definition = models.get(row["model_id"])
        if not definition:
            raise ValueError(f"IPL references an unknown model: {row['key']}")
        if row["model_id"] not in metadata:
            metadata[row["model_id"]] = metadata_for(paths, definition)
        return metadata[row["model_id"]]

    chosen = {}
    for row in rows:
        if outside(row):
            continue
        crop = lod_extent if row["key"] in lod_targets else extent
        if overlaps(row, meta(row), center, crop):
            chosen[row["key"]] = row
    # Every chosen entity keeps its LOD chain, so CEntity::m_pLod is never dangling.
    for key in list(chosen):
        lod_key = chosen[key]["lod_key"]
        while lod_key and lod_key not in chosen:
            chosen[lod_key] = all_by_key[lod_key]
            meta(chosen[lod_key])
            lod_key = chosen[lod_key]["lod_key"]
    selected = []
    skipped = []
    for row in rows:
        if row["key"] not in chosen:
            continue
        definition = models[row["model_id"]]
        if definition["kind"] == "anim":
            skipped.append({"key": row["key"], "reason": "animatedObject requires animation playback"})
            continue
        raw = dict(row)
        rotation = ipl_game_rotation(row["ipl_rotation"], row["flags"])
        raw.update(position_ue_cm=gta_position_to_unreal(row["position"], center),
                   rotation_ue=gta_rotation_to_unreal(rotation),
                   num_lod_children=children.get(row["key"], 0))
        if row["lod_key"]:
            raw["lod_model_id"] = all_by_key[row["lod_key"]]["model_id"]
        selected.append(raw)
    if not selected:
        raise ValueError("The crop has no static placements")
    staging = output.parent / (output.stem + "-sources")
    prepared = []
    for identifier in sorted({row["model_id"] for row in selected}):
        description, document = prepare(paths, models[identifier]["glb"], staging)
        roots = [node for node in document.get("nodes", [])
                 if node.get("extras", {}).get("gtasa", {}).get("role") == "root"]
        root = roots[0]
        if any(root.get(key, default) != default for key, default in
               [("translation", [0,0,0]), ("rotation", [0,0,0,1]), ("scale", [1,1,1])]):
            raise ValueError("Non-identity resource root requires explicit root-space baking")
        description.update(definition=models[identifier], root_metadata=metadata[identifier])
        pair = metadata[identifier].get("timePair")
        if pair:
            description["time_pair_model_id"] = by_glb.get((pair + ".glb").casefold())
        prepared.append(description)
    result = {"version": 1, "content_root": str(paths.root), "origin_gta_m": list(center),
              "crop_half_extent_m": extent,
              "lod_crop_half_extent_m": lod_extent, "registered_instances": len(rows),
              "instances": selected, "assets": prepared, "skipped": skipped,
              "input_files": [{"source": str(path), "resolved_source": str(path.resolve()),
                               "sha256": sha256(path)} for path in inputs],
              "limitations": ["Static exterior crop: high-detail placements inside the crop, LOD placements inside the LOD crop and every LOD of a chosen placement",
                              "Collision metadata retained but gameplay collision is disabled",
                              "PBR PNG import; GTA lighting, effects and night-color blending are not yet implemented",
                              "Mods/layers and runtime world streaming are not implemented"]}
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8", newline="\n")
    print(f"Selected {len(selected)} placements, {len(prepared)} models; excluded {len(skipped)} animated placements.")
    print(f"{sum(1 for row in selected if row['key'] in lod_targets)} placements are LODs.")
    print(f"Removed {sum(len(asset['removed_mesh_nodes']) for asset in prepared)} non-render mesh nodes.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--content", required=True, type=Path)
    parser.add_argument("--center", nargs=3, type=float, default=[2495,-1685,13])
    parser.add_argument("--half-extent", type=float, default=100)
    parser.add_argument("--lod-half-extent", type=float, default=1000)
    parser.add_argument("--output", type=Path, default=Path("references/grove-world.json"))
    args = parser.parse_args()
    for value in (args.half_extent, args.lod_half_extent):
        if not math.isfinite(value) or value <= 0:
            parser.error("crop half extents must be positive and finite")
    build(args.content, args.center, args.half_extent, args.lod_half_extent, args.output.resolve())

