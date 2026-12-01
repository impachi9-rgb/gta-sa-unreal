"""Colour survey: the original and the port from identical cameras, per-place numbers and sheets.

Steps (docs/notes/colour-survey.ru.md):

  python tools/colour_survey.py shots  --out build/survey            # shot list of the original
  tools\\capture_original.ps1 -ShotFile build/survey/original_shots.txt -Out build/survey/original
  python tools/colour_survey.py resolve --out build/survey           # absolute cameras for the port
  (port: SaUnreal.exe ... -SaSurvey=build/survey/port_shots.txt, tools/colour_survey.ps1 does both)
  python tools/colour_survey.py compare --out build/survey --port build/survey/port [--label after]

The places are in tools/colour_survey_places.txt with heights above the ground; FrameCapture.asi
resolves them in the original ("ground" flag, its log line "Ground camera ...") and the port takes
those absolute cameras, so both frames come from the same eye and target.

Numbers per frame and region, on the 8-bit sRGB pixels of the PNG (what the display gets):
  mean R G B, luma (Rec.601), sharpness = mean |Laplacian| of luma (texture detail: a blurrier mip
  or filtering gives a smaller value), and for the pair the mean absolute difference per channel.
Regions: the whole frame, the sky band (top third), the middle band and the ground band (bottom
third), and the ground band's centre (the road or ground the camera looks along).
"""
import argparse
import csv
import html
import os
import re
import sys

import numpy as np
from PIL import Image
from sa_paths import lookup as sa_lookup  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PLACES = os.path.join(ROOT, "tools", "colour_survey_places.txt")
TIMES = [("noon", 12, 0), ("sunset", 20, 0), ("night", 23, 0)]
REGIONS = {
    "frame": (0.0, 1.0, 0.0, 1.0),
    "sky": (0.0, 1 / 3, 0.0, 1.0),
    "middle": (1 / 3, 2 / 3, 0.0, 1.0),
    "ground": (2 / 3, 1.0, 0.0, 1.0),
    "road": (2 / 3, 1.0, 1 / 3, 2 / 3),
}


def read_places(path=PLACES):
    places = []
    for line in open(path, encoding="utf-8"):
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        parts = line.split()
        places.append({
            "name": parts[0],
            "eye": tuple(float(v) for v in parts[1:4]),
            "look": tuple(float(v) for v in parts[4:7]),
            "weather": int(parts[7]),
            "what": " ".join(parts[8:]),
        })
    return places


def shot_names(places, only=None, suffix=""):
    for place in places:
        for label, hour, minute in TIMES:
            name = f"{place['name']}-{label}{suffix}"
            if only and not re.search(only, name):
                continue
            yield place, name, hour, minute


def cmd_shots(args):
    os.makedirs(args.out, exist_ok=True)
    lines = [f"wait {args.wait}"]
    for place, name, hour, minute in shot_names(read_places(), args.only, args.suffix):
        e, l = place["eye"], place["look"]
        lines.append(f"{name} {e[0]} {e[1]} {e[2]} {l[0]} {l[1]} {l[2]} {hour} {minute} {place['weather']} ground {args.flags}".rstrip())
    path = os.path.join(args.out, "original_shots.txt")
    open(path, "w", encoding="ascii").write("\n".join(lines) + "\n")
    print(f"{len(lines) - 1} shots -> {path}")


def cmd_resolve(args):
    """Absolute cameras from the original's log for the port's -SaSurvey file."""
    log = os.path.join(args.game, "FrameCapture.log")
    resolved = {}
    pattern = re.compile(r"Ground camera (\S+): (\S+) (\S+) (\S+) (\S+) (\S+) (\S+)")
    written = re.compile(r"^(\S+): \d+x\d+ written to")
    filter_light = re.compile(r"colour filter light (\S+)\.$")
    lights, last = {}, None
    for line in open(log, encoding="latin-1"):
        line = line.rstrip()
        match = pattern.search(line)
        if match:
            resolved[match.group(1)] = [float(v) for v in match.groups()[1:]]
        match = written.match(line)
        if match:
            last = match.group(1)
        match = filter_light.search(line)
        if match and last:
            lights[last] = match.group(1)
    lines = []
    missing = []
    for place, name, hour, minute in shot_names(read_places(), args.only, args.suffix):
        if name not in resolved:
            missing.append(name)
            continue
        c = resolved[name]
        # The original's smoothed player lighting of the colour filter at that frame: the port's
        # survey takes it instead of its own (it has no player standing there).
        light = f" filterlight={lights[name]}" if name in lights else ""
        lines.append(f"{name} {c[0]:.2f} {c[1]:.2f} {c[2]:.2f} {c[3]:.2f} {c[4]:.2f} {c[5]:.2f} {hour} {minute} {place['weather']}{light}")
    path = os.path.join(args.out, "port_shots.txt")
    open(path, "w", encoding="ascii").write("\n".join(lines) + "\n")
    print(f"{len(lines)} shots -> {path}; missing in the original's log: {', '.join(missing) or 'none'}")


def load(path, size=None):
    image = Image.open(path).convert("RGB")
    if size and image.size != size:
        image = image.resize(size, Image.LANCZOS)
    return np.asarray(image).astype(np.float32)


def luma(pixels):
    return pixels[..., 0] * 0.299 + pixels[..., 1] * 0.587 + pixels[..., 2] * 0.114


def sharpness(y):
    lap = np.abs(4 * y[1:-1, 1:-1] - y[:-2, 1:-1] - y[2:, 1:-1] - y[1:-1, :-2] - y[1:-1, 2:])
    return float(lap.mean())


def crop(pixels, region):
    top, bottom, left, right = REGIONS[region]
    h, w = pixels.shape[:2]
    return pixels[int(top * h):int(bottom * h), int(left * w):int(right * w)]


def measure(pixels):
    out = {}
    for region in REGIONS:
        part = crop(pixels, region)
        mean = part.reshape(-1, 3).mean(axis=0)
        out[region] = {"rgb": mean, "luma": float(luma(part).mean()), "sharp": sharpness(luma(part))}
    return out


def diff_image(a, b):
    d = np.abs(a - b).mean(axis=2)
    d = np.clip(d * 3.0, 0, 255).astype(np.uint8)
    heat = np.stack([d, np.clip(255 - np.abs(d.astype(np.int32) * 2 - 255), 0, 255).astype(np.uint8),
                     255 - d], axis=2)
    return heat


def cmd_compare(args):
    original_dir = args.original or os.path.join(args.out, "original")
    port_dir = args.port or os.path.join(args.out, "port")
    sheet_dir = os.path.join(args.out, f"sheets-{args.label}")
    os.makedirs(sheet_dir, exist_ok=True)
    rows = []
    for place, name, hour, minute in shot_names(read_places(), args.only, args.suffix):
        o_path = os.path.join(original_dir, f"{name}.png")
        p_path = os.path.join(port_dir, f"{args.prefix}{name}.png")
        if not (os.path.exists(o_path) and os.path.exists(p_path)):
            print(f"missing {name}: original {os.path.exists(o_path)}, port {os.path.exists(p_path)}")
            continue
        o = load(o_path)
        p = load(p_path, (o.shape[1], o.shape[0]))
        mo, mp = measure(o), measure(p)
        row = {"name": name, "place": place["name"], "time": f"{hour:02d}:{minute:02d}", "what": place["what"]}
        for region in REGIONS:
            ro, rp = mo[region], mp[region]
            row[f"{region}_orig_rgb"] = " ".join(f"{v:.0f}" for v in ro["rgb"])
            row[f"{region}_port_rgb"] = " ".join(f"{v:.0f}" for v in rp["rgb"])
            row[f"{region}_dluma"] = round(rp["luma"] - ro["luma"], 1)
            row[f"{region}_sharp_ratio"] = round(rp["sharp"] / max(ro["sharp"], 1e-3), 2)
            row[f"{region}_mad"] = round(float(np.abs(crop(o, region) - crop(p, region)).mean()), 1)
        rows.append(row)
        sheet = np.concatenate([o, p, diff_image(o, p).astype(np.float32)], axis=1).astype(np.uint8)
        Image.fromarray(sheet).resize((sheet.shape[1] // 2, sheet.shape[0] // 2), Image.LANCZOS).save(
            os.path.join(sheet_dir, f"{name}.jpg"), quality=88)
    if not rows:
        print("no pairs")
        return 1
    csv_path = os.path.join(args.out, f"survey-{args.label}.csv")
    with open(csv_path, "w", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(f, fieldnames=list(rows[0].keys()))
        writer.writeheader()
        writer.writerows(rows)
    write_html(args, rows, sheet_dir)
    # Short console table: the ground band and the road, where the user saw the difference.
    print(f"{'shot':26} {'ground orig':>13} {'ground port':>13} {'dLuma':>6} {'sharp':>5} {'road dLuma':>10} {'sky dLuma':>9} {'MAD':>5}")
    for r in rows:
        print(f"{r['name']:26} {r['ground_orig_rgb']:>13} {r['ground_port_rgb']:>13} {r['ground_dluma']:>6} "
              f"{r['ground_sharp_ratio']:>5} {r['road_dluma']:>10} {r['sky_dluma']:>9} {r['frame_mad']:>5}")
    for label in ("noon", "sunset", "night"):
        sel = [r for r in rows if r["name"].endswith(label)]
        if sel:
            print(f"{label:7} mean: ground dLuma {np.mean([r['ground_dluma'] for r in sel]):6.1f}, "
                  f"sky dLuma {np.mean([r['sky_dluma'] for r in sel]):6.1f}, "
                  f"ground sharpness ratio {np.mean([r['ground_sharp_ratio'] for r in sel]):.2f}, "
                  f"frame MAD {np.mean([r['frame_mad'] for r in sel]):.1f}")
    print(f"-> {csv_path}")
    return 0


def write_html(args, rows, sheet_dir):
    parts = ["<!doctype html><meta charset=utf-8><title>Colour survey</title>",
             "<style>body{font:13px sans-serif;background:#222;color:#ddd}td,th{padding:2px 6px}"
             "img{width:100%}table{border-collapse:collapse}tr:nth-child(even){background:#2a2a2a}</style>",
             f"<h1>Colour survey: {html.escape(args.label)}</h1><p>original | port | |difference|&times;3</p><table>",
             "<tr><th>shot</th><th>ground orig</th><th>ground port</th><th>dLuma</th><th>sharp</th>"
             "<th>road dLuma</th><th>sky dLuma</th><th>MAD</th></tr>"]
    for r in rows:
        parts.append(f"<tr><td><a href='#{r['name']}'>{r['name']}</a></td><td>{r['ground_orig_rgb']}</td>"
                     f"<td>{r['ground_port_rgb']}</td><td>{r['ground_dluma']}</td><td>{r['ground_sharp_ratio']}</td>"
                     f"<td>{r['road_dluma']}</td><td>{r['sky_dluma']}</td><td>{r['frame_mad']}</td></tr>")
    parts.append("</table>")
    for r in rows:
        parts.append(f"<h3 id='{r['name']}'>{r['name']} ({html.escape(r['what'])})</h3>"
                     f"<img src='{os.path.basename(sheet_dir)}/{r['name']}.jpg'>")
    open(os.path.join(args.out, f"survey-{args.label}.html"), "w", encoding="utf-8").write("\n".join(parts))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)
    for name in ("shots", "resolve", "compare"):
        p = sub.add_parser(name)
        p.add_argument("--out", default=os.path.join(ROOT, "build", "survey"))
        p.add_argument("--only", default="", help="regular expression on shot names")
        p.add_argument("--suffix", default="", help="added to every shot name (a bisection series, e.g. -nofilter)")
    sub.choices["shots"].add_argument("--wait", type=int, default=150, help="frames of the original per shot")
    sub.choices["shots"].add_argument("--flags", default="", help="FrameCapture flags added to every shot (nofilter, nostencil...)")
    sub.choices["resolve"].add_argument("--game", default=sa_lookup("SA_ORIGINAL_DIR"))
    sub.choices["compare"].add_argument("--original", default="")
    sub.choices["compare"].add_argument("--port", default="")
    sub.choices["compare"].add_argument("--prefix", default="", help="file name prefix of the port's frames")
    sub.choices["compare"].add_argument("--label", default="before")
    args = parser.parse_args()
    return {"shots": cmd_shots, "resolve": cmd_resolve, "compare": cmd_compare}[args.command](args) or 0


if __name__ == "__main__":
    sys.exit(main())
