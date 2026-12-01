"""Draws the server icon: a black square with "SA" in white, 512x512 PNG.

    python tools/discord/make_icon.py [out.png]      default build/discord-icon.png
"""
import pathlib
import sys

from PIL import Image, ImageDraw, ImageFont

SIZE = 512
ROOT = pathlib.Path(__file__).resolve().parents[2]
FONT = r"C:\Windows\Fonts\arialbd.ttf"


def main():
    out = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "build" / "discord-icon.png"
    img = Image.new("RGB", (SIZE, SIZE), (0, 0, 0))
    d = ImageDraw.Draw(img)
    font = ImageFont.truetype(FONT, 230)
    box = d.textbbox((0, 0), "SA", font=font)
    x = (SIZE - (box[2] - box[0])) // 2 - box[0]
    y = (SIZE - (box[3] - box[1])) // 2 - box[1]
    d.text((x, y), "SA", font=font, fill=(255, 255, 255))
    out.parent.mkdir(parents=True, exist_ok=True)
    img.save(out)
    print(out)


if __name__ == "__main__":
    main()
