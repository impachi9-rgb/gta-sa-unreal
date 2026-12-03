"""Static report of the textures the host makes at run time: which get a mip chain and which do not.

Reads Source/SaUnreal and counts, per file, the textures made through SaMakeRuntimeTexture
(SaRuntimeTexture.h: a full chain built on the CPU unless -SaRuntimeMips=off or Options.bMips is
false) and the ones still made with UTexture2D::CreateTransient directly (one level). A direct
CreateTransient is expected only for what is not sampled minified in the 3D world: HUD sprites and
fonts, 1x1 fills, data textures the shaders read texel by texel, render-made textures (sky,
coronas, debanded half-float sprites). Pass --strict to fail when a file not on that list makes
one. Changes nothing; the counts of a running game come from the console command
sa.RuntimeTextureMips.

    python tools/runtime_texture_report.py [--strict]
"""
import argparse
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SOURCE = ROOT / "Source" / "SaUnreal" / "Private"

# Files whose direct CreateTransient calls make no texture drawn minified in the world, and why.
SINGLE_LEVEL_EXPECTED = {
    "SaRuntimeTexture.cpp": "the helper itself",
    "SaInterface.cpp": "HUD and font sprites, drawn 2D",
    "SaBootstrapMouseTarget.cpp": "a 1x1 white fill",
    "SaBootstrapBulletTraces.cpp": "a 1x1 white fill",
    "SaBootstrapMarkers.cpp": "a 1x1 white fill (the textured markers go through the helper)",
    "SaBootstrapWater.cpp": "a 1x1 white fill for the fog layers",
    "SaBootstrapWeatherFx.cpp": "data textures read texel by texel",
    "SaBootstrapSky.cpp": "the sky's half-float gradients, a screen-sized backdrop",
    "SaBootstrapCoronas.cpp": "corona sprites in half floats, drawn facing the camera at their own size",
    "SaTextureDeband.cpp": "debanded half-float sprites (bug 184)",
}

CALL = re.compile(r"UTexture2D::CreateTransient\s*\(")
HELPER = re.compile(r"SaMakeRuntimeTexture\s*\(")
SOURCE_NAME = re.compile(r'Options\.Source\s*=\s*(?:[^;]*?)TEXT\("([^"]+)"\)(?:\s*:\s*TEXT\("([^"]+)"\))?')


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--strict", action="store_true", help="fail on an unexpected direct CreateTransient")
    args = parser.parse_args()
    rows = []
    unexpected = []
    for path in sorted(SOURCE.glob("*.cpp")):
        text = path.read_text(encoding="utf-8", errors="replace")
        direct = len(CALL.findall(text))
        helper = len(HELPER.findall(text))
        if path.name == "SaRuntimeTexture.cpp":
            helper = 0
        if not direct and not helper:
            continue
        sources = sorted({name for match in SOURCE_NAME.finditer(text) for name in match.groups() if name})
        rows.append((path.name, helper, direct, ", ".join(sources)))
        if direct and path.name not in SINGLE_LEVEL_EXPECTED:
            unexpected.append(path.name)
    print(f"{'file':34} {'chain':>5} {'one level':>9}  sources")
    for name, helper, direct, sources in rows:
        note = SINGLE_LEVEL_EXPECTED.get(name, "") if direct else ""
        print(f"{name:34} {helper:5} {direct:9}  {sources}{'  [one level: ' + note + ']' if note else ''}")
    print(f"call sites: {sum(r[1] for r in rows)} through SaMakeRuntimeTexture, {sum(r[2] for r in rows)} direct CreateTransient")
    if unexpected:
        print("direct CreateTransient outside the expected list: " + ", ".join(unexpected))
        if args.strict:
            return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
