"""Side-by-side pairs of the original's frames and the port's.

Original frames: <main>/build/original-frames/<bug>/<name>.png (tools/capture_bug_frames.ps1).
Port frames: the package's Saved/Screenshots, named <prefix><name>.png with the scenario's
survey prefix (bugs175-, dawn-, scenario-) or <name>.png. Each pair goes to
<main>/build/original-frames/compare/<bug>-<name>.png: original left, port right, labelled, with
the mean RGB of the whole frame and of its lower and upper halves printed below each (sRGB 0-255),
and a CSV of those numbers next to them.

    python tools/frame_pairs.py
    python tools/frame_pairs.py --port-dir <Screenshots> --bugs 175 176
"""
import argparse
import csv
import subprocess
from pathlib import Path

from PIL import Image, ImageDraw, ImageStat

PREFIXES = ("bugs175-", "dawn-", "scenario-", "")


def main_checkout() -> Path:
    out = subprocess.run(["git", "-C", str(Path(__file__).parent), "worktree", "list", "--porcelain"],
                         capture_output=True, text=True, check=True).stdout
    return Path(out.splitlines()[0].removeprefix("worktree "))


def means(im: Image.Image) -> dict:
    w, h = im.size
    parts = {"all": im, "upper": im.crop((0, 0, w, h // 2)), "lower": im.crop((0, h // 2, w, h))}
    return {k: tuple(round(v, 1) for v in ImageStat.Stat(p).mean[:3]) for k, p in parts.items()}


def pair(orig: Path, port: Path, out: Path, label: str) -> dict:
    a = Image.open(orig).convert("RGB")
    b = Image.open(port).convert("RGB")
    h = min(a.height, b.height, 720)
    a = a.resize((round(a.width * h / a.height), h), Image.LANCZOS)
    b = b.resize((round(b.width * h / b.height), h), Image.LANCZOS)
    ma, mb = means(a), means(b)
    band = 54
    sheet = Image.new("RGB", (a.width + b.width + 8, h + band), (20, 20, 20))
    sheet.paste(a, (0, 0))
    sheet.paste(b, (a.width + 8, 0))
    d = ImageDraw.Draw(sheet)
    for x, name, m in ((0, "original", ma), (a.width + 8, "port", mb), ):
        d.text((x + 6, 6), f"{name}: {label}", fill=(255, 255, 0))
        d.text((x + 6, h + 6), f"mean {m['all']}", fill=(230, 230, 230))
        d.text((x + 6, h + 22), f"upper {m['upper']}  lower {m['lower']}", fill=(230, 230, 230))
    out.parent.mkdir(parents=True, exist_ok=True)
    sheet.save(out)
    return {"pair": out.name, **{f"orig_{k}": v for k, v in ma.items()},
            **{f"port_{k}": v for k, v in mb.items()}}


def main() -> None:
    root = main_checkout()
    ap = argparse.ArgumentParser()
    ap.add_argument("--orig-dir", type=Path, default=root / "build/original-frames")
    ap.add_argument("--port-dir", type=Path,
                    default=root / "build/package-play/Windows/SaUnreal/Saved/Screenshots")
    ap.add_argument("--out", type=Path, default=None)
    ap.add_argument("--bugs", nargs="*", default=None)
    args = ap.parse_args()
    out = args.out or args.orig_dir / "compare"
    rows = []
    for bug_dir in sorted(p for p in args.orig_dir.iterdir() if p.is_dir() and p.name != "compare"):
        if args.bugs and bug_dir.name not in args.bugs:
            continue
        for orig in sorted(bug_dir.glob("*.png")):
            port = next((args.port_dir / f"{p}{orig.name}" for p in PREFIXES
                         if (args.port_dir / f"{p}{orig.name}").exists()), None)
            if port is None:
                print(f"no port frame for {bug_dir.name}/{orig.name}")
                continue
            row = pair(orig, port, out / f"{bug_dir.name}-{orig.stem}.png", f"{bug_dir.name} {orig.stem}")
            rows.append(row)
            print(f"{row['pair']}: original {row['orig_all']} port {row['port_all']}")
    if rows:
        with open(out / "means.csv", "w", newline="") as f:
            w = csv.DictWriter(f, fieldnames=list(rows[0]))
            w.writeheader()
            w.writerows(rows)


if __name__ == "__main__":
    main()
