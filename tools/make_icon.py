"""Draws the project icon: a black square with "SA" in white, original artwork.

The same picture is the game's icon (SaUnreal.exe, its window and the taskbar), the Discord
server's icon and the bot's avatar (tools/discord/make_icon.py calls draw()), and the progress
site's favicon (an SVG of the same square in tools/progress/page.html). Nothing here comes from
the original game.

    python tools/make_icon.py [output.ico]      default Build/Windows/Application.ico

Unreal's packaging embeds Build/Windows/Application.ico as the icon of SaUnreal.exe (16-256 px,
PNG-compressed frames). A git-ignored Build/Windows/Application.local.ico, when present, wins
(docs/bootstrap.md, "Game icon").
"""
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

SIZES = [16, 24, 32, 48, 64, 128, 256]
MASTER = 1024


def font(size):
    for name in ("arialbd.ttf", "segoeuib.ttf", "DejaVuSans-Bold.ttf"):
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            pass
    return ImageFont.load_default(size)


def draw(size=MASTER):
    """A size x size RGB image: black square, white "SA" centred, 45 % of the side high."""
    img = Image.new("RGB", (size, size), (0, 0, 0))
    d = ImageDraw.Draw(img)
    f = font(round(size * 0.45))
    box = d.textbbox((0, 0), "SA", font=f)
    x = (size - (box[2] - box[0])) / 2 - box[0]
    y = (size - (box[3] - box[1])) / 2 - box[1]
    d.text((x, y), "SA", font=f, fill=(255, 255, 255))
    return img


def main():
    default = Path(__file__).resolve().parent.parent / "Build" / "Windows" / "Application.ico"
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else default
    out.parent.mkdir(parents=True, exist_ok=True)
    draw().save(out, format="ICO", sizes=[(s, s) for s in SIZES])
    print(out)


if __name__ == "__main__":
    main()
