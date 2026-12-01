"""Where the map's trees stand: counts the IPL placements of tree and bush models per square of
the map and prints the densest squares, or the count around given points.

Measurement tool only (docs/notes/frame-time.ru.md, "FPS у деревьев"): picks the forest places
for frame-time runs from the data instead of by eye. A "tree" is a model whose name matches
TREE_NAMES (vegetation models of the IDEs: trees, palms, pines, bushes); LOD models (lod*) are
left out, so the count is of the HD trees that the 800 m HD reach draws.

  python tools/tree_density.py [--cell 200] [--top 20]
  python tools/tree_density.py --at=1100,-850 --radius 400
"""
import argparse
import math
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from sa_paths import lookup as sa_lookup  # noqa: E402
from region_manifest import ide_models, ipl_files  # noqa: E402
from world_ipl import ContentPaths, placements  # noqa: E402

CONTENT = sa_lookup("SA_CONTENT_ROOT")
TREE_NAMES = re.compile(r"tree|pine|palm|cedar|oak|bush|shrub|veg_|plant|fern|redwood|cypress|elm|weeping|bevhill|fir|scrub|birch|copse", re.I)


def trees(content):
    paths = ContentPaths(content)
    models = ide_models(paths)
    main_ipls, streamed = ipl_files(paths)
    instances, _, _ = placements(paths, main_ipls, streamed)
    result = []
    for row in instances:
        model = models.get(row["model_id"])
        if not model:
            continue
        name = model["name"]
        if name.lower().startswith("lod") or "lamp" in name.lower() or not TREE_NAMES.search(name):
            continue
        result.append((row["position"][0], row["position"][1], row["position"][2], name))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--content", default=CONTENT)
    parser.add_argument("--cell", type=float, default=200.0)
    parser.add_argument("--top", type=int, default=20)
    parser.add_argument("--at", action="append", default=[], help="x,y: count trees within --radius")
    parser.add_argument("--radius", type=float, default=400.0)
    args = parser.parse_args()
    found = trees(args.content)
    print(f"{len(found)} tree placements")
    if args.at:
        for at in args.at:
            x, y = (float(v) for v in at.split(","))
            near = [t for t in found if math.hypot(t[0] - x, t[1] - y) <= args.radius]
            names = {}
            for t in near:
                names[t[3]] = names.get(t[3], 0) + 1
            common = ", ".join(f"{n} {c}" for n, c in sorted(names.items(), key=lambda i: -i[1])[:6])
            print(f"{at}: {len(near)} within {args.radius:.0f} m ({common})")
        return
    cells = {}
    for x, y, z, _ in found:
        key = (math.floor(x / args.cell), math.floor(y / args.cell))
        count, zsum = cells.get(key, (0, 0.0))
        cells[key] = (count + 1, zsum + z)
    for (cx, cy), (count, zsum) in sorted(cells.items(), key=lambda i: -i[1][0])[:args.top]:
        print(f"{(cx + 0.5) * args.cell:7.0f},{(cy + 0.5) * args.cell:7.0f}  z~{zsum / count:5.0f}  {count}")


if __name__ == "__main__":
    main()
