"""Remove SA's LOD models from an imported Content folder (docs/notes/world-slod.ru.md).

The converter skips SA's LOD models by default now (tools/sa_lod_models.py; setup_content.ps1
-KeepSaLods keeps them). A Content folder imported before that still holds them: this tool deletes
each such model's folder, Content/WorldProbe/M<id>_<hash> (its mesh, materials and textures: the
importer gives every model its own textures), and its row of Content/World/WorldRegistry.txt
(rewritten through a temporary file). The converted content (--content) is only read.

    python tools/drop_sa_lods.py --content <converted content> [--project <checkout>] [--dry-run]

Switching back: reconvert and import with tools/setup_content.ps1 -KeepSaLods.
"""
import argparse
import os
import shutil
from pathlib import Path

from sa_lod_models import sa_lod_models
from world_ipl import ContentPaths


def folder_size(path):
    return sum(entry.stat().st_size for entry in path.rglob("*") if entry.is_file())


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--content", required=True, type=Path, help="the converted content (read only)")
    parser.add_argument("--project", type=Path, default=Path(__file__).resolve().parent.parent,
                        help="the checkout whose Content/ is changed (default: this one)")
    parser.add_argument("--dry-run", action="store_true", help="list and measure, delete nothing")
    args = parser.parse_args()

    lods = sa_lod_models(ContentPaths(args.content))
    content = args.project / "Content"
    registry = content / "World" / "WorldRegistry.txt"
    if not registry.is_file():
        raise SystemExit(f"{registry} is missing: nothing imported here")
    kept = []
    dropped = []
    for line in registry.read_text(encoding="utf-8").splitlines():
        columns = line.split("\t")
        if len(columns) >= 2 and columns[0].isdigit() and int(columns[0]) in lods:
            dropped.append((int(columns[0]), columns[1]))
        else:
            kept.append(line)
    folders = []
    for _, mesh in dropped:
        parts = mesh.split("/")  # /Game/WorldProbe/M<id>_<hash>/<name>/StaticMeshes/<mesh>
        if len(parts) < 4 or parts[1] != "Game" or parts[2] != "WorldProbe":
            raise SystemExit(f"Unexpected mesh path {mesh}")
        folder = content / "WorldProbe" / parts[3]
        if folder.is_dir():
            folders.append(folder)
    size = sum(folder_size(folder) for folder in folders)
    print(f"{len(lods)} SA LOD models; {len(dropped)} in WorldRegistry.txt; {len(folders)} folders, "
          f"{size / 2**20:.0f} MB")
    if args.dry_run or not dropped:
        return
    for folder in folders:
        shutil.rmtree(folder)
    temporary = registry.with_suffix(".txt.tmp")
    temporary.write_text("".join(line + "\n" for line in kept), encoding="utf-8", newline="\n")
    os.replace(temporary, registry)
    print(f"Removed {len(folders)} folders ({size / 2**20:.0f} MB) and {len(dropped)} registry rows.")


if __name__ == "__main__":
    main()
