"""Draws the server icon and the bot avatar: the project icon (tools/make_icon.py), 512x512 PNG.

    python tools/discord/make_icon.py [out.png]      default build/discord-icon.png
"""
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import make_icon  # noqa: E402

SIZE = 512


def main():
    out = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "build" / "discord-icon.png"
    out.parent.mkdir(parents=True, exist_ok=True)
    make_icon.draw(SIZE).save(out)
    print(out)


if __name__ == "__main__":
    main()
