"""Finds the world textures that draw power and phone wires (ADR 0203, phone-wire AA).

SA draws its overhead wires as cards: a strip 1.5-2 m wide (CE_wires, w_townwires_01,
telwire_01_LAe2) whose texture holds the wire as a line one or two texels thick in a clear field
(telewireslong 256x32: a sagging line, alpha 170; telewires_law 32x32: three vertical lines). The
models are draw-last with alpha test 100 (CVisibilityPlugins::RenderEntity, 0x732C1A) or in the
opaque lists with test 140 (CRenderer::RenderEverythingBarRoads, 0x553AA0); docs/notes/wire-aa.ru.md.

A texture is a wire texture when its alpha-tested mask (level 0, alpha >= the reference) is made
of thin open strokes:

- something passes the test, and at most MAX_COVERAGE of the texels do;
- no stroke is wider than four texels: a 5x5 erosion of the mask leaves at most MAX_CORE of it;
- one stroke (an 8-connected piece of the mask) crosses at least MIN_SPAN of the texture, as a wire
  does from pole to pole (the others may read as dashes where their alpha dips under the test);
- the strokes run side by side: a line across them (a column for strokes along the width) meets
  at most MAX_STROKES of them. Branches, leaves and lettering cross such a line many times;
- the strokes enclose little: on the texture tiled 3x3, at most MAX_ENCLOSED of the clear field
  lies in cells cut off from the border. Fences, nets, rails and lattices enclose 0.47-1.0 of it
  (bar_chainlink/awirex2, vgetrainfnce/wire_sm, dam_genrail), wires 0-0.08 (crossing wires and
  the loops of a hanging cable in dt_overwire_t close a few cells).

Nothing is named by hand: the list comes from the content's own textures and materials. The
editor script tools/ue_world_wire_aa.py reads the list this tool writes.

    python tools/wire_textures.py --content "%SA_CONTENT_ROOT%" --out references/wire-textures.json
    python tools/wire_textures.py --content "%SA_CONTENT_ROOT%" --report

Reads the content, never writes it. Without --out it prints the verdict per texture.
"""
import argparse
import json
import struct
import sys
from collections import deque
from pathlib import Path

import numpy as np

DRAW_LAST_REFERENCE = 100  # CVisibilityPlugins::RenderEntity, draw-last list
OPAQUE_REFERENCE = 140     # CRenderer::RenderEverythingBarRoads, outside interiors
MAX_COVERAGE = 0.4
MAX_CORE = 0.05
STROKE_RADIUS = 2  # strokes up to four texels wide
MAX_ENCLOSED = 0.2
MIN_SPAN = 0.95
MAX_STROKES = 5


def erode(mask, radius):
    """A texel survives when its whole (2 radius + 1) square (wrapping, as the texture tiles) is set."""
    result = mask.copy()
    for dy in range(-radius, radius + 1):
        for dx in range(-radius, radius + 1):
            result &= np.roll(np.roll(mask, dy, axis=0), dx, axis=1)
    return result


def components(mask, diagonal):
    """Labels the set texels; 8-connected with diagonal, else 4-connected. No wrapping."""
    height, width = mask.shape
    labels = np.full(mask.shape, -1, dtype=np.int32)
    steps = [(-1, 0), (1, 0), (0, -1), (0, 1)]
    if diagonal:
        steps += [(-1, -1), (-1, 1), (1, -1), (1, 1)]
    pieces = []
    for start in zip(*np.nonzero(mask)):
        if labels[start] >= 0:
            continue
        index = len(pieces)
        labels[start] = index
        queue = deque([start])
        texels = []
        while queue:
            y, x = queue.popleft()
            texels.append((y, x))
            for dy, dx in steps:
                ny, nx = y + dy, x + dx
                if 0 <= ny < height and 0 <= nx < width and mask[ny, nx] and labels[ny, nx] < 0:
                    labels[ny, nx] = index
                    queue.append((ny, nx))
        pieces.append(np.array(texels))
    return pieces


def enclosed_share(mask):
    """Share of the clear field that the strokes enclose, on the texture tiled 3x3 as it repeats.

    Tiling closes the cells a fence or a lattice cuts at the texture border; a wire tiles into a
    longer curve and the clear field between copies still reaches the border of the tiling.
    """
    tiled = np.tile(mask, (3, 3))
    height, width = tiled.shape
    cells = 0
    for piece in components(~tiled, diagonal=False):
        ys, xs = piece[:, 0], piece[:, 1]
        if ys.min() > 0 and xs.min() > 0 and ys.max() < height - 1 and xs.max() < width - 1:
            cells += len(piece)
    clear = int((~tiled).sum())
    return cells / clear if clear else 0.0


def classify(alpha, reference):
    """(is_wire, reason) for an alpha channel (2-D uint8) tested at reference (0-255)."""
    mask = alpha >= reference
    height, width = mask.shape
    coverage = float(mask.mean())
    if coverage == 0.0:
        return False, "nothing passes the test"
    if coverage > MAX_COVERAGE:
        return False, f"coverage {coverage:.2f}"
    core = float(erode(mask, STROKE_RADIUS).sum()) / float(mask.sum())
    if core > MAX_CORE:
        return False, f"strokes wider than {2 * STROKE_RADIUS} texels ({core:.2f} survive erosion)"
    # One stroke crosses the card, as a wire does from pole to pole; the others may read as
    # dashes where their alpha dips under the test (telewireslong2).
    span = 0.0
    for piece in components(mask, diagonal=True):
        span = max(span, (piece[:, 0].max() - piece[:, 0].min() + 1) / height,
                   (piece[:, 1].max() - piece[:, 1].min() + 1) / width)
    if span < MIN_SPAN:
        return False, f"no stroke crosses the texture (the longest spans {span:.2f})"
    # Wires run side by side: a line across them meets each once. Branches, leaves and lettering
    # cross such a line many times.
    across = mask if mask.any(axis=0).mean() >= mask.any(axis=1).mean() else mask.T
    edges = np.diff(np.pad(across.astype(np.int8), ((1, 1), (0, 0))), axis=0)
    strokes = int((edges == 1).sum(axis=0).max())
    if strokes > MAX_STROKES:
        return False, f"a line across the strokes meets {strokes} of them"
    enclosed = enclosed_share(mask)
    if enclosed > MAX_ENCLOSED:
        return False, f"the strokes enclose cells ({enclosed:.2f} of the clear field; a lattice or a fence)"
    return True, f"thin open strokes, coverage {coverage:.3f}"


def glb_materials(path):
    """(material name, alphaMode, texture image name) of a glTF binary's materials."""
    data = path.read_bytes()
    length = struct.unpack_from("<I", data, 12)[0]
    document = json.loads(data[20:20 + length])
    images = document.get("images", [])
    textures = document.get("textures", [])
    for material in document.get("materials", []):
        reference = material.get("pbrMetallicRoughness", {}).get("baseColorTexture")
        if reference is None:
            continue
        texture = textures[reference["index"]]
        source = texture.get("source")
        if source is None:
            for extension in texture.get("extensions", {}).values():
                source = extension.get("source", source)
        name = images[source].get("name") if source is not None and source < len(images) else None
        yield material.get("name"), material.get("alphaMode", "OPAQUE"), name or material.get("name")


def texture_files(content):
    """Texture name (lower case) -> list of PNG paths under content/textures."""
    found = {}
    for png in (content / "textures").rglob("*.png"):
        found.setdefault(png.stem.lower(), []).append(png)
    return found


def scan(content):
    from PIL import Image  # only the scan needs Pillow; the tests call classify()
    pngs = texture_files(content)
    blended = set()
    for glb in (content / "objects").rglob("*.glb"):
        for _material, mode, texture in glb_materials(glb):
            if mode in ("BLEND", "MASK") and texture:
                blended.add(texture.lower())
    verdicts = {}
    for name in sorted(blended):
        for png in pngs.get(name, []):
            image = Image.open(png)
            if "A" not in image.getbands():
                continue
            alpha = np.array(image.convert("RGBA"))[..., 3]
            # The lower reference: a wire texture must read as one at both tests.
            wire, reason = classify(alpha, DRAW_LAST_REFERENCE)
            if wire:
                wire, reason = classify(alpha, OPAQUE_REFERENCE)
            key = f"{png.parent.name}/{png.stem}".lower()
            verdicts[key] = (wire, reason)
    return verdicts


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--content", required=True, type=Path)
    parser.add_argument("--out", type=Path)
    parser.add_argument("--report", action="store_true", help="print every verdict, not only the wires")
    arguments = parser.parse_args()
    verdicts = scan(arguments.content)
    wires = sorted(key for key, (wire, _reason) in verdicts.items() if wire)
    for key, (wire, reason) in sorted(verdicts.items()):
        if wire or arguments.report:
            print(f"{'WIRE ' if wire else '     '} {key}: {reason}")
    print(f"{len(wires)} wire textures of {len(verdicts)} alpha textures of blended or masked materials",
          file=sys.stderr)
    if arguments.out:
        arguments.out.parent.mkdir(parents=True, exist_ok=True)
        # The Unreal import copies a texture per model folder and keeps only its name, so the editor
        # script matches by name: a name some of whose copies are not wires is left out and listed.
        by_name = {}
        for key, (wire, _reason) in verdicts.items():
            by_name.setdefault(key.split("/", 1)[1], set()).add(wire)
        names = sorted(name for name, kinds in by_name.items() if kinds == {True})
        mixed = sorted(name for name, kinds in by_name.items() if len(kinds) > 1)
        for name in mixed:
            print(f"mixed: {name} is a wire texture in some TXDs only; left out", file=sys.stderr)
        arguments.out.write_text(json.dumps({
            "names": names,
            "mixed": mixed,
            "criteria": {"max_coverage": MAX_COVERAGE, "max_core": MAX_CORE, "min_span": MIN_SPAN, "max_strokes": MAX_STROKES,
                         "stroke_radius": STROKE_RADIUS,
                         "max_enclosed": MAX_ENCLOSED,
                         "references": [DRAW_LAST_REFERENCE, OPAQUE_REFERENCE]},
            "textures": wires}, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
