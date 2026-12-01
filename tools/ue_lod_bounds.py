"""Collision bounds a LOD model takes from its only child (CFileLoader::LoadScene, 0x5B5293).

LOD models have no collision of their own. When a LOD has exactly one child in the registered
IPLs and the child's model has a collision model, LoadScene gives the LOD's model that collision
model (DeleteCollisionModel, then SetColModel(child's, false)); CRenderer culls with its bounding
sphere. A cropped scene holds only some children, so the scene script records the child's bounds
here and the game mode reads them as "lodCollisionBounds". Used by tools/ue_world_scene.py; it
does not import unreal, so it can run on its own:

    python tools/ue_lod_bounds.py references/grove-world.json
"""
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from world_ipl import ContentPaths, definitions, placements
from world_manifest import metadata_for


def lod_collision_bounds(manifest):
    """Maps each LOD model id of the manifest to the collision bounds LoadScene gives it."""
    paths = ContentPaths(manifest["content_root"])
    models, main_ipls, _ = definitions(paths, ["maps/default.dat", "maps/gta.dat"])
    stream = json.loads(paths.resolve("maps/streaming.json").read_text(encoding="utf-8"))
    streamed = [name for name in stream["resources"] if name.lower().endswith(".ipl")]
    rows, _, _ = placements(paths, main_ipls, streamed)
    by_key = {row["key"]: row for row in rows}
    children = {}
    for row in rows:
        if row["lod_key"]:
            children.setdefault(row["lod_key"], []).append(row)
    wanted = {row["key"] for row in manifest["instances"]}
    metadata = {}
    result = {}
    conflicts = []
    # IPL order, so the last LOD placement of a shared model wins as in the load loop.
    for row in rows:
        lod_key = row["lod_key"]
        if not lod_key or lod_key not in wanted or len(children[lod_key]) != 1:
            continue
        definition = models.get(row["model_id"])
        if not definition:
            continue
        if row["model_id"] not in metadata:
            metadata[row["model_id"]] = metadata_for(paths, definition)
        bounds = metadata[row["model_id"]].get("collisionBounds")
        if not bounds:
            continue
        lod_model = by_key[lod_key]["model_id"]
        if lod_model in result and result[lod_model] != bounds:
            conflicts.append(lod_model)
        result[lod_model] = bounds
    return result, conflicts


if __name__ == "__main__":
    loaded = json.loads(Path(sys.argv[1]).read_text(encoding="utf-8"))
    bounds, conflicts = lod_collision_bounds(loaded)
    own = {asset["definition"]["id"] for asset in loaded["assets"]
           if asset["root_metadata"].get("collisionBounds")}
    missing = [asset["definition"]["name"] for asset in loaded["assets"]
               if asset["definition"]["id"] not in own and asset["definition"]["id"] not in bounds]
    print(f"{len(bounds)} LOD models take a child's bounds; {len(conflicts)} conflicts; "
          f"{len(missing)} models still without bounds: {missing[:20]}")
