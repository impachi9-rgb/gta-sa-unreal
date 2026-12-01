"""Import manifest for every static IDE model of the level (roadmap P7).

Unlike world_manifest.py this selects no placements: the game reads the IDE and IPL
files itself (SaGameCore MapData) and streams the models around the camera. The
manifest lists each registered objs/tobj model with its prepared visible GLB so that
tools/ue_world_import.py can import them all; the game finds a model's mesh through
the world registry that tools/ue_world_registry.py writes after the import.
"""
import argparse
from concurrent.futures import ProcessPoolExecutor
import json
from pathlib import Path

from probe_manifest import sha256
from world_glb import prepare
from world_ipl import ContentPaths, definitions
from world_manifest import metadata_for


def prepare_one(content, definition, staging):
    paths = ContentPaths(content)
    try:
        metadata = metadata_for(paths, definition)
        description, document = prepare(paths, definition["glb"], staging)
    except (ValueError, KeyError, OSError) as error:
        return None, {"model_id": definition["id"], "name": definition["name"], "reason": str(error)}
    roots = [node for node in document.get("nodes", [])
             if node.get("extras", {}).get("gtasa", {}).get("role") == "root"]
    root = roots[0]
    if any(root.get(key, default) != default for key, default in
           [("translation", [0, 0, 0]), ("rotation", [0, 0, 0, 1]), ("scale", [1, 1, 1])]):
        return None, {"model_id": definition["id"], "name": definition["name"],
                      "reason": "Non-identity resource root requires explicit root-space baking"}
    description.update(definition=definition, root_metadata=metadata)
    return description, None


def build(content, output, workers):
    paths = ContentPaths(content)
    models, _, inputs = definitions(paths, ["maps/default.dat", "maps/gta.dat"])
    staging = output.parent / (output.stem + "-sources")
    by_glb = {definition["glb"].casefold(): identifier for identifier, definition in models.items()}
    wanted = [models[identifier] for identifier in sorted(models) if models[identifier]["kind"] != "anim"]
    skipped = [{"model_id": definition["id"], "name": definition["name"],
                "reason": "animatedObject requires animation playback"}
               for definition in models.values() if definition["kind"] == "anim"]
    prepared = []
    retry = []
    with ProcessPoolExecutor(max_workers=workers) as pool:
        futures = [pool.submit(prepare_one, str(paths.root), definition, staging) for definition in wanted]
        results = [future.result() for future in futures]
    # Models share texture files; two workers may stage the same file at once and see each
    # other's partial copy. Those models are prepared again one at a time.
    for index, (description, failure) in enumerate(results):
        if failure and "Staged dependency conflicts" in failure["reason"]:
            retry.append(index)
    for index in retry:
        results[index] = prepare_one(str(paths.root), wanted[index], staging)
    for description, failure in results:
        if failure:
            skipped.append(failure)
            continue
        pair = description["root_metadata"].get("timePair")
        if pair:
            description["time_pair_model_id"] = by_glb.get((pair + ".glb").casefold())
        prepared.append(description)
    result = {"version": 1, "kind": "full-level", "content_root": str(paths.root),
              "registered_models": len(models), "assets": prepared,
              "skipped": sorted(skipped, key=lambda item: item["model_id"]),
              "input_files": [{"source": str(path), "resolved_source": str(path.resolve()),
                               "sha256": sha256(path)} for path in inputs],
              "limitations": ["animatedObject (IDE anim) models are not imported",
                              "Collision, damaged and breakable meshes are removed from the visible mesh"]}
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(result, indent=1) + "\n", encoding="utf-8", newline="\n")
    print(f"Prepared {len(prepared)} models; skipped {len(skipped)}.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--content", required=True, type=Path)
    parser.add_argument("--output", type=Path, default=Path("references/full-world.json"))
    parser.add_argument("--workers", type=int, default=8)
    args = parser.parse_args()
    build(args.content, args.output.resolve(), args.workers)
