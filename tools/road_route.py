"""A road route between two points over the car path nodes of the user's content.

Reads data/Paths/NODES0..63.DAT (CPathFind's per-area files: a header of five uint32 counts,
then 28-byte nodes with the vehicle nodes first, 14-byte navigation nodes and 4-byte links),
runs Dijkstra over the vehicle nodes from the node nearest the start to the node nearest the
end, thins the path and prints it as "x,y,z;x,y,z;..." in GTA metres, z raised by --lift. The
output feeds -SaFlyRoute= (an off-screen "drive") and streaming_turn_probe (PROBE_ROUTE).

Measurement tool only; nothing here is gameplay.

  python tools/road_route.py --from 2495,-1665 --to 370,-1880 [--lift 3] [--step 25]
  python tools/road_route.py --named grove-santa-maria
"""
import argparse
import heapq
import math
import os
import struct
import sys
from sa_paths import lookup as sa_lookup  # noqa: E402

CONTENT = sa_lookup("SA_CONTENT_ROOT")

# Named routes used in docs/notes/streaming.ru.md: start and end on the roads they name.
NAMED = {
    # Grove Street west through Ganton and Idlewood, then south-west to the Santa Maria Beach pier.
    "grove-santa-maria": ((2495.0, -1665.0), (370.0, -1880.0)),
    # The Los Santos freeway north from the airport junction past downtown (highway nodes only).
    "freeway": ((1340.0, -2600.0), (1690.0, -650.0)),
    # Grove Street west through Ganton and Idlewood to downtown Los Santos (Pershing Square;
    # bug 280, tools/run_play_routes.ps1).
    "grove-downtown": ((2495.0, -1665.0), (1480.0, -1730.0)),
    # Verona Beach west past the place of bug 187 (CJ 850.7, -1769.8, heading 85) to Santa Maria.
    "verona": ((1060.0, -1770.0), (650.0, -1770.0)),
}


HIGHWAY = 0x2000  # CPathNode flags bit 13: a highway node


def load_nodes(content, highway_only=False):
    nodes = {}   # (area, id) -> (x, y, z)
    links = {}   # (area, id) -> [(area, id)]
    folder = os.path.join(content, "data", "Paths")
    for area in range(64):
        path = os.path.join(folder, "NODES%d.DAT" % area)
        if not os.path.exists(path):
            continue
        data = open(path, "rb").read()
        num_nodes, num_vehicle, num_ped, num_navi, num_links = struct.unpack_from("<5I", data, 0)
        at = 20
        raw = []
        for i in range(num_nodes):
            x, y, z, _, base_link, a, n, _, _, flags = struct.unpack_from("<3hhhHHBBI", data, at + 8)
            raw.append((x / 8.0, y / 8.0, z / 8.0, base_link, a, n, flags))
            at += 28
        at += 14 * num_navi
        link_table = [struct.unpack_from("<HH", data, at + 4 * i) for i in range(num_links)]
        for i in range(num_vehicle):
            x, y, z, base_link, a, n, flags = raw[i]
            key = (a, n)
            nodes[key] = (x, y, z)
            count = flags & 15
            # Bit 7 (0x80) marks a water node (CPathNode::m_bWaterNode): boats only.
            if flags & 0x80 or (highway_only and not flags & HIGHWAY):
                nodes.pop(key)
                continue
            links[key] = [link_table[base_link + k] for k in range(count)]
    return nodes, links


def nearest(nodes, x, y):
    return min(nodes, key=lambda k: (nodes[k][0] - x) ** 2 + (nodes[k][1] - y) ** 2)


def route(nodes, links, start, end):
    distances = {start: 0.0}
    previous = {}
    queue = [(0.0, start)]
    while queue:
        d, key = heapq.heappop(queue)
        if key == end:
            break
        if d > distances.get(key, 1e30):
            continue
        for other in links.get(key, ()):
            if other not in nodes:
                continue
            a, b = nodes[key], nodes[other]
            nd = d + math.dist(a, b)
            if nd < distances.get(other, 1e30):
                distances[other] = nd
                previous[other] = key
                heapq.heappush(queue, (nd, other))
    if end not in previous and end != start:
        return None
    path = [end]
    while path[-1] != start:
        path.append(previous[path[-1]])
    return [nodes[k] for k in reversed(path)]


def thin(points, step):
    """Keeps a point at least step metres after the last kept one, and the corners."""
    kept = [points[0]]
    for i in range(1, len(points) - 1):
        p = points[i]
        if math.dist(p[:2], kept[-1][:2]) < step:
            continue
        kept.append(p)
    kept.append(points[-1])
    return kept


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--content", default=CONTENT)
    parser.add_argument("--from", dest="start")
    parser.add_argument("--to", dest="end")
    parser.add_argument("--named", choices=sorted(NAMED))
    parser.add_argument("--highway", action="store_true", help="highway nodes only (CPathNode flag 0x2000)")
    parser.add_argument("--lift", type=float, default=3.0, help="metres added to z (camera above the road)")
    parser.add_argument("--step", type=float, default=25.0, help="minimum distance between kept points")
    args = parser.parse_args()
    if args.named:
        start, end = NAMED[args.named]
    elif args.start and args.end:
        start = tuple(float(v) for v in args.start.split(",")[:2])
        end = tuple(float(v) for v in args.end.split(",")[:2])
    else:
        parser.error("--named or --from and --to")
    highway = args.highway or args.named == "freeway"
    nodes, links = load_nodes(args.content, highway)
    a, b = nearest(nodes, *start), nearest(nodes, *end)
    points = route(nodes, links, a, b)
    if not points:
        print("no road route between the nearest nodes %s and %s" % (a, b), file=sys.stderr)
        return 1
    length = sum(math.dist(points[i], points[i + 1]) for i in range(len(points) - 1))
    points = thin(points, args.step)
    print("%d points, %.0f m" % (len(points), length), file=sys.stderr)
    print(";".join("%.1f,%.1f,%.1f" % (x, y, z + args.lift) for x, y, z in points))
    return 0


if __name__ == "__main__":
    sys.exit(main())
