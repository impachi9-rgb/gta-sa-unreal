"""Compares how dark the port's stencil shadows are with the original's at the same camera.

Takes the port's A/B pair from tools/port_ab_frames.ps1 (<name>-on.png with the stencil shadows,
<name>-off.png with -SaNoStencilShadows) and the original's frame of the same shot from
tools/capture_original.ps1. The pixels the port's shadows darken (off - on > threshold) form the
mask; pixels that the switch leaves unchanged are the lit reference. For both games the script
prints the mean luminance (Rec.601) inside the mask and in the lit reference, and their ratio:
a port ratio below the original's means the port's shadows are darker there (or fall elsewhere,
which a contact sheet of the three frames shows). Used for bug 153 (docs/notes/stencil-shadows.ru.md).

    python tools/shadow_depth.py --port build/frames/port --original build/frames/orig low1 low2
        [--box x0,y0,x1,y1] [--threshold 6] [--sheet out.png]
"""
import argparse
from pathlib import Path

from PIL import Image


def measure(on, off, original, box, threshold):
    a, b, c = on.load(), off.load(), original.load()
    shadow = [0.0, 0.0, 0]
    lit = [0.0, 0.0, 0]
    x0, y0, x1, y1 = box
    for y in range(y0, y1):
        for x in range(x0, x1):
            change = b[x, y] - a[x, y]
            if change > threshold:
                target = shadow
            elif abs(change) <= 1:
                target = lit
            else:
                continue
            target[0] += a[x, y]
            target[1] += c[x, y]
            target[2] += 1
    return shadow, lit


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--port", required=True)
    parser.add_argument("--original", required=True)
    parser.add_argument("--box", help="region to measure (default: the lower half, right two thirds)")
    parser.add_argument("--threshold", type=int, default=6)
    parser.add_argument("--sheet", help="contact sheet: original | port | port without shadows")
    parser.add_argument("shots", nargs="+")
    args = parser.parse_args()
    rows = []
    for shot in args.shots:
        on = Image.open(Path(args.port) / f"{shot}-on.png").convert("L")
        off = Image.open(Path(args.port) / f"{shot}-off.png").convert("L")
        original = Image.open(Path(args.original) / f"{shot}.png").convert("L").resize(on.size)
        width, height = on.size
        box = tuple(int(v) for v in args.box.split(",")) if args.box else (width // 3, height // 2, width, height)
        shadow, lit = measure(on, off, original, box, args.threshold)
        if not shadow[2] or not lit[2]:
            print(f"{shot}: no shadowed or no lit pixels in {box}")
            continue
        port_ratio = shadow[0] / shadow[2] / (lit[0] / lit[2])
        original_ratio = shadow[1] / shadow[2] / (lit[1] / lit[2])
        print(f"{shot}: mask {shadow[2]} px, lit {lit[2]} px | port shadow {shadow[0] / shadow[2]:.1f} "
              f"lit {lit[0] / lit[2]:.1f} ratio {port_ratio:.3f} | original shadow {shadow[1] / shadow[2]:.1f} "
              f"lit {lit[1] / lit[2]:.1f} ratio {original_ratio:.3f}")
        rows.append(shot)
    if args.sheet and rows:
        tiles = []
        for shot in rows:
            frames = [Image.open(Path(args.original) / f"{shot}.png"), Image.open(Path(args.port) / f"{shot}-on.png"),
                      Image.open(Path(args.port) / f"{shot}-off.png")]
            tiles.append([frame.convert("RGB").resize((640, 360)) for frame in frames])
        sheet = Image.new("RGB", (640 * 3, 360 * len(tiles)))
        for row, frames in enumerate(tiles):
            for column, frame in enumerate(frames):
                sheet.paste(frame, (640 * column, 360 * row))
        sheet.save(args.sheet)


if __name__ == "__main__":
    main()
