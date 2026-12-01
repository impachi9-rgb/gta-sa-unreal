"""Pop-in table of the headless streaming probe on the bug 151 routes.

Runs build/headless/Release/streaming_turn_probe for each mode (exe, near, generous) on:
  grove-santa-maria  Grove Street to the Santa Maria Beach pier by road at 25 m/s
  freeway            the Los Santos freeway north from the airport at 45 m/s
  spin               standing at Grove Street, the camera turning 360 degrees a second
and prints pop-in per second within 50 / 100 m, near LODs per frame, HD drawn, evictions,
reads, the CPU time of CStreaming::Update and ConstructRenderList, the streaming memory, the HD
models drawn beyond 300 m, the LODs drawn and the LOD -> HD swaps per second by distance
(--env PROBE_HD=<m> sets StreamingOptions::hdMaxDistance of the generous mode), and the LOD <-> HD
swaps without a transition per second (sa::LodSwapMeter): LOD -> HD within 100 / 300 m / any
distance (swUp100, swUp300, swUp), HD -> LOD at any distance (swDown), swaps with a transition
(faded, both directions), repeats within 1 s within 300 m / any (rep300, rep) and the share of
frames with an instant swap (swFrames, %).

  python tools/streaming_popin_probe.py [--modes exe,generous] [--read-frames 15] [--fps 300]
      [--registry <Content/World>] [--env NAME=VALUE ...]
"""
import argparse
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import road_route  # noqa: E402


def route_text(name, lift):
    nodes, links = road_route.load_nodes(road_route.CONTENT, name == "freeway")
    start, end = road_route.NAMED[name]
    points = road_route.route(nodes, links, road_route.nearest(nodes, *start), road_route.nearest(nodes, *end))
    points = road_route.thin(points, 25.0)
    return ";".join("%.1f,%.1f,%.1f" % (x, y, z + lift) for x, y, z in points)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--probe", default=os.path.join(ROOT, "build", "headless", "Release", "streaming_turn_probe.exe"))
    parser.add_argument("--content", default=road_route.CONTENT)
    parser.add_argument("--registry", default=os.path.join(ROOT, "Content", "World"))
    parser.add_argument("--modes", default="exe,near,generous")
    parser.add_argument("--routes", default="grove-santa-maria,freeway,spin")
    parser.add_argument("--fps", type=int, default=300)
    parser.add_argument("--read-frames", type=int, default=15, help="drawn frames a read takes (15 at 300 FPS = 50 ms)")
    parser.add_argument("--hour", type=int, default=12)
    parser.add_argument("--env", action="append", default=[], help="NAME=VALUE passed to the probe")
    args = parser.parse_args()
    rows = []
    for route in args.routes.split(","):
        env = dict(os.environ)
        for item in args.env:
            k, v = item.split("=", 1)
            env[k] = v
        if route == "spin":
            mode, seconds = "spin", 20
        else:
            speed = 45.0 if route == "freeway" else 25.0
            env["PROBE_ROUTE"] = route_text(route, 3.0)
            env["PROBE_SPEED"] = str(speed)
            length = sum(1 for _ in env["PROBE_ROUTE"].split(";"))
            # The route's length over the speed, plus 4 s of turning at the end.
            pts = [tuple(map(float, p.split(","))) for p in env["PROBE_ROUTE"].split(";")]
            metres = sum(((a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2) ** 0.5 for a, b in zip(pts, pts[1:]))
            mode, seconds = "route", int(metres / speed) + 4
        for order in args.modes.split(","):
            cmd = [args.probe, args.content, args.registry, mode, str(seconds), str(args.fps), str(args.read_frames),
                   str(args.hour), order]
            out = subprocess.run(cmd, env=env, capture_output=True, text=True).stdout
            row = {"route": route, "mode": order}
            m = re.search(r"pop-in: ([\d.]+)/s within 50 m, ([\d.]+)/s within 100 m, ([\d.]+)/s at any distance; HD drawn per frame (\d+)", out)
            if m:
                row.update(pop50=m[1], pop100=m[2], popAll=m[3], hd=m[4])
            m = re.search(r"near LODs per frame ([\d.]+), peak (\d+), models evicted (\d+), reads (\d+)", out)
            if m:
                row.update(nearLod=m[1], peak=m[2], evicted=m[3], reads=m[4])
            m = re.search(r"cpu: Update ([\d.]+) ms mean ([\d.]+) max .*ConstructRenderList ([\d.]+) ms mean ([\d.]+) max; memory (\d+) KB", out)
            if m:
                row.update(upd=m[1], updMax=m[2], list=m[3], listMax=m[4], memMB="%.0f" % (int(m[5]) / 1024))
            m = re.search(r"far: HD beyond 300 m per frame ([\d.]+), LODs drawn per frame ([\d.]+); LOD->HD swaps/s "
                          r"< 150 m ([\d.]+), 150-300 m ([\d.]+), 300-500 m ([\d.]+), >= 500 m ([\d.]+)", out)
            if m:
                row.update(hdFar=m[1], lods=m[2], swap150=m[3], swap300=m[4], swap500=m[5], swapFar=m[6])
            m = re.search(r"lod swaps instant per s: LOD->HD ([\d.]+) / ([\d.]+) / ([\d.]+), HD->LOD ([\d.]+) / ([\d.]+) / ([\d.]+) "
                          r".*with a transition ([\d.]+) / ([\d.]+); repeats within 1 s ([\d.]+) / ([\d.]+) / ([\d.]+); "
                          r"frames with one ([\d.]+)%", out)
            if m:
                row.update(swUp100=m[1], swUp300=m[2], swUp=m[3], swDown=m[6], faded="%.2f" % (float(m[7]) + float(m[8])),
                           rep300=m[10], rep=m[11], swFrames=m[12])
            rows.append(row)
            print(row, flush=True)
    cols = ["route", "mode", "pop50", "pop100", "popAll", "nearLod", "peak", "hd", "evicted", "reads", "upd", "updMax", "list",
            "listMax", "memMB", "hdFar", "lods", "swap150", "swap300", "swap500", "swapFar", "swUp100", "swUp300", "swUp",
            "swDown", "faded", "rep300", "rep", "swFrames"]
    print("| " + " | ".join(cols) + " |")
    print("|" + "---|" * len(cols))
    for row in rows:
        print("| " + " | ".join(str(row.get(c, "-")) for c in cols) + " |")


if __name__ == "__main__":
    sys.exit(main())
