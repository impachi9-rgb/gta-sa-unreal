"""SA's LOD models: the IDE models the LOD chain replaces (docs/notes/world-slod.ru.md).

A model is an SA LOD model when every placement of it in the level's IPLs is the LOD of another
instance (the IPL's lod index points at it), or when it is named like one (a "lod" prefix) and
placed nowhere. A model placed standalone as well (lod_oiltank, LODlBd1 and a few others) is kept:
the game draws those placements as ordinary buildings.

The converter skips these models unless asked to keep them (tools/setup_content.ps1 -KeepSaLods,
world_full_manifest.py --keep-sa-lods), and tools/drop_sa_lods.py removes them from a converted
Content folder. Run alone it prints the counts: python tools/sa_lod_models.py --content <dir>.
"""
import argparse
from collections import defaultdict
from pathlib import Path

from region_manifest import ipl_files
from world_ipl import ContentPaths, definitions, placements


def sa_lod_models(paths, models=None):
    """Returns {model id: name} of SA's LOD models among the level's IDE models."""
    if models is None:
        models, _, _ = definitions(paths, ["maps/default.dat", "maps/gta.dat"])
    main_ipls, streamed = ipl_files(paths)
    rows, lod_targets, _ = placements(paths, main_ipls, streamed)
    as_lod = defaultdict(int)
    placed = defaultdict(int)
    for row in rows:
        model = int(row["model_id"])
        placed[model] += 1
        if row["key"] in lod_targets:
            as_lod[model] += 1
    result = {}
    for identifier, definition in models.items():
        model = int(identifier)
        name = definition["name"]
        if placed[model]:
            if as_lod[model] == placed[model]:
                result[model] = name
        elif name.casefold().startswith("lod"):
            result[model] = name
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--content", required=True, type=Path)
    args = parser.parse_args()
    found = sa_lod_models(ContentPaths(args.content))
    print(f"{len(found)} SA LOD models")
