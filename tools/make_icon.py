"""Draws the SaUnreal game icon: "SA" on a dark rounded square, original artwork.

Writes Build/Windows/Application.ico (16-256 px, PNG-compressed frames). Unreal's
packaging embeds that file as the icon of SaUnreal.exe, which Windows also uses for the
window and the taskbar. Nothing here comes from the original game.

Usage: python tools/make_icon.py [output.ico]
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


def draw_master():
    img = Image.new("RGBA", (MASTER, MASTER), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    m = 40
    d.rounded_rectangle((m, m, MASTER - m, MASTER - m), radius=190, fill=(24, 26, 32, 255))
    d.rounded_rectangle((m + 36, m + 36, MASTER - m - 36, MASTER - m - 36), radius=150,
                        outline=(232, 138, 32, 255), width=28)
    f = font(520)
    box = d.textbbox((0, 0), "SA", font=f)
    w, h = box[2] - box[0], box[3] - box[1]
    d.text(((MASTER - w) / 2 - box[0], (MASTER - h) / 2 - box[1]), "SA", font=f,
           fill=(245, 245, 240, 255))
    return img


def main():
    default = Path(__file__).resolve().parent.parent / "Build" / "Windows" / "Application.ico"
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else default
    out.parent.mkdir(parents=True, exist_ok=True)
    draw_master().save(out, format="ICO", sizes=[(s, s) for s in SIZES])
    print(out)


if __name__ == "__main__":
    main()
