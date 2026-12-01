"""Draws the server icon: a San Andreas sunset with palm silhouettes and "SA" in heavy outlined
letters. Original artwork made here (no Rockstar logo or game art), 512x512 PNG.

    python tools/discord/make_icon.py [out.png]      default build/discord-icon.png
"""
import math
import pathlib
import random
import sys

from PIL import Image, ImageDraw, ImageFilter, ImageFont

SIZE = 512
ROOT = pathlib.Path(__file__).resolve().parents[2]
FONT = r"C:\Windows\Fonts\impact.ttf"


def lerp(a, b, t):
    return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3))


def sky(img):
    stops = [(0.0, (34, 18, 64)), (0.38, (148, 44, 92)), (0.62, (243, 112, 58)), (0.78, (255, 186, 84))]
    d = ImageDraw.Draw(img)
    for y in range(SIZE):
        t = y / SIZE
        for (t0, c0), (t1, c1) in zip(stops, stops[1:]):
            if t0 <= t <= t1:
                d.line([(0, y), (SIZE, y)], fill=lerp(c0, c1, (t - t0) / (t1 - t0)))
                break
        else:
            d.line([(0, y), (SIZE, y)], fill=stops[-1][1])


def sun(img):
    layer = Image.new("RGBA", img.size, (0, 0, 0, 0))
    d = ImageDraw.Draw(layer)
    cx, cy, r = SIZE // 2, int(SIZE * 0.70), int(SIZE * 0.24)
    d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=(255, 214, 120, 255))
    # Horizontal cut lines across the lower half, the retro sunset look.
    for i in range(6):
        y = cy + int(r * (0.15 + i * 0.16))
        d.rectangle([cx - r, y, cx + r, y + 4 + i * 2], fill=(0, 0, 0, 0))
    glow = layer.filter(ImageFilter.GaussianBlur(18))
    img.alpha_composite(glow)
    img.alpha_composite(layer)


def palm(d, x, base, height, lean, scale):
    ink = (20, 10, 30)
    top = (x + lean, base - height)
    # Trunk: a tapered polygon along a gentle curve.
    left, right = [], []
    for i in range(41):
        t = i / 40
        px, py = x + lean * t * t, base - height * t
        w = (12 - 7 * t) * scale
        left.append((px - w, py))
        right.append((px + w, py))
    d.polygon(left + right[::-1], fill=ink)
    # Fronds: drooping arcs, each a filled leaf shape.
    for k in range(8):
        ang = math.radians(-175 + k * 24 + (8 if k % 2 else 0))
        length = 105 * scale
        spine = []
        for j in range(31):
            t = j / 30
            spine.append((top[0] + math.cos(ang) * length * t,
                          top[1] + math.sin(ang) * length * t * 0.5 + length * 0.55 * t * t))
        upper, lower = [], []
        for j, (sx, sy) in enumerate(spine):
            t = j / 30
            w = math.sin(math.pi * t) * 9 * scale + 1
            upper.append((sx, sy - w))
            lower.append((sx, sy + w * 0.6))
        d.polygon(upper + lower[::-1], fill=ink)
    d.ellipse([top[0] - 9 * scale, top[1] - 7 * scale, top[0] + 9 * scale, top[1] + 9 * scale], fill=ink)


def ground(img):
    d = ImageDraw.Draw(img)
    d.rectangle([0, int(SIZE * 0.86), SIZE, SIZE], fill=(20, 10, 30))
    palm(d, 92, int(SIZE * 0.88), 215, 34, 1.0)
    palm(d, 422, int(SIZE * 0.88), 185, -30, 0.85)
    random.seed(4)
    for x in range(0, SIZE, 6):  # low skyline of a distant city
        h = random.choice([8, 14, 22, 30, 40])
        if 120 < x < 400:
            d.rectangle([x, int(SIZE * 0.86) - h, x + 5, int(SIZE * 0.86)], fill=(20, 10, 30))


def letters(img):
    d = ImageDraw.Draw(img)
    font = ImageFont.truetype(FONT, 215)
    text = "SA"
    box = d.textbbox((0, 0), text, font=font, stroke_width=14)
    w, h = box[2] - box[0], box[3] - box[1]
    x, y = (SIZE - w) // 2 - box[0], int(SIZE * 0.08) - box[1]
    shadow = Image.new("RGBA", img.size, (0, 0, 0, 0))
    ImageDraw.Draw(shadow).text((x + 10, y + 12), text, font=font, fill=(0, 0, 0, 200),
                                stroke_width=14, stroke_fill=(0, 0, 0, 200))
    img.alpha_composite(shadow.filter(ImageFilter.GaussianBlur(4)))
    d.text((x, y), text, font=font, fill=(255, 255, 255), stroke_width=14, stroke_fill=(10, 10, 10))


def main():
    out = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "build" / "discord-icon.png"
    img = Image.new("RGBA", (SIZE, SIZE), (0, 0, 0, 255))
    sky(img)
    sun(img)
    ground(img)
    letters(img)
    out.parent.mkdir(parents=True, exist_ok=True)
    img.convert("RGB").save(out)
    print(out)


if __name__ == "__main__":
    main()
