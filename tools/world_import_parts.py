"""Splits the full world manifest for parallel import passes and merges their results.

Used by tools/import-full-world.ps1 -Workers n (n > 1):

    python tools/world_import_parts.py split --manifest references/full-world.json --parts 3
    python tools/world_import_parts.py merge --manifest references/full-world.json --parts 3

split writes references/full-world.prepass.json (the manifest without models: one editor pass
creates the shared world parent materials, MPC_GtaWorld and the coordinate fixture before the
workers start) and references/full-world.part<i>.json, disjoint sets of models balanced by the
size of their prepared GLB (largest first into the lightest part), each in manifest order.

Each model imports into its own folder /Game/WorldProbe/M<id>_<key> (tools/ue_world_import.py);
its checkpoint key depends on the model's sources, the engine and the importer, not on the
manifest it came from, so a model imported by a worker gets the same folder, files and checkpoint
as in one sequential import.

merge builds references/full-world-import-result.json as the last sequential pass would: the
checkpoint record of every model in manifest order, the engine, the full manifest's SHA-256 and the
coordinate fixture record; it checks that every model has a checkpoint and that the files every
checkpoint names still have the recorded SHA-256 (the check each sequential pass made of the
earlier passes' checkpoints).
"""
from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
from pathlib import Path
import sys


def digest(path: Path) -> str:
    with path.open("rb") as source:
        return hashlib.file_digest(source, "sha256").hexdigest()


def part_path(manifest: Path, index) -> Path:
    return manifest.with_name(f"{manifest.stem}.part{index}{manifest.suffix}")


def split(args) -> int:
    manifest_path = Path(args.manifest)
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    assets = manifest["assets"]
    prepass = dict(manifest, assets=[])
    manifest_path.with_name(f"{manifest_path.stem}.prepass{manifest_path.suffix}").write_text(
        json.dumps(prepass, indent=2) + "\n", encoding="utf-8")
    weights = [Path(entry["prepared_source"]).stat().st_size for entry in assets]
    loads = [0] * args.parts
    members = [[] for _ in range(args.parts)]
    for index in sorted(range(len(assets)), key=lambda i: (-weights[i], i)):
        part = min(range(args.parts), key=lambda p: (loads[p], p))
        loads[part] += weights[index]
        members[part].append(index)
    for part, indices in enumerate(members):
        indices.sort()
        part_path(manifest_path, part).write_text(
            json.dumps(dict(manifest, assets=[assets[i] for i in indices]), indent=2) + "\n", encoding="utf-8")
        print(f"part {part}: {len(indices)} models, {loads[part] / 2**20:.0f} MB of prepared GLB")
    return 0


def merge(args) -> int:
    project = Path(args.project).resolve()
    manifest_path = Path(args.manifest)
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    references = manifest_path.parent
    parts = [json.loads((references / f"{args.result_stem}.part{i}.json").read_text(encoding="utf-8"))
             for i in range(args.parts)]
    prepass = json.loads((references / f"{args.result_stem}.prepass.json").read_text(encoding="utf-8"))
    engines = {p["engine"] for p in parts + [prepass]}
    fixtures = {json.dumps(p["coordinate_fixture"], sort_keys=True) for p in parts + [prepass]}
    if len(engines) != 1 or len(fixtures) != 1:
        raise SystemExit(f"Parts disagree on the engine ({engines}) or the coordinate fixture")
    by_id = {}
    for part in parts:
        for record in part["assets"]:
            if record["model_id"] in by_id:
                raise SystemExit(f"Model {record['model_id']} was imported by two parts")
            by_id[record["model_id"]] = record
    ordered = []
    for entry in manifest["assets"]:
        identifier = entry["definition"]["id"]
        if identifier not in by_id:
            raise SystemExit(f"Model {identifier} has no import record in any part")
        ordered.append(by_id.pop(identifier))
    if by_id:
        raise SystemExit(f"Records for models not in the manifest: {sorted(by_id)[:10]}")

    def check(record):
        for name, value in record["files"].items():
            if digest(project / name) != value:
                return f"{record['model_id']}: {name}"
        return None

    with ThreadPoolExecutor(max_workers=8) as pool:
        changed = [item for item in pool.map(check, ordered) if item]
    if changed:
        raise SystemExit(f"World asset checkpoint files changed: {changed[:10]}")
    output = {"engine": engines.pop(), "manifest_sha256": digest(manifest_path), "assets": ordered,
              "reused_assets": sum(p["reused_assets"] for p in parts),
              "coordinate_fixture": json.loads(fixtures.pop()), "parallel_parts": args.parts}
    (references / f"{args.result_stem}.json").write_text(json.dumps(output, indent=2) + "\n", encoding="utf-8")
    print(f"World import complete: {len(ordered)} models from {args.parts} parts, "
          f"{sum(len(r['files']) for r in ordered)} checkpoint files verified")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)
    s = sub.add_parser("split")
    s.add_argument("--manifest", required=True)
    s.add_argument("--parts", type=int, required=True)
    m = sub.add_parser("merge")
    m.add_argument("--manifest", required=True)
    m.add_argument("--parts", type=int, required=True)
    m.add_argument("--project", default=".")
    m.add_argument("--result-stem", default="full-world-import-result")
    args = parser.parse_args()
    return split(args) if args.command == "split" else merge(args)


if __name__ == "__main__":
    sys.exit(main())
