#!/usr/bin/env python3
"""Builds the port's HD override folder from the user's own replacement files.

The user's HD texture dictionaries (modloader folders, read-only) are staged as a
minimal game directory and converted with the same Resource System converter that
produced the port's content (`ResourceConverter convert <gameDir> <outDir> --asset
texturesets`), so the overrides are PNG folders in exactly the content layout:

  <out>/ui/hud, ui/fonts, ui/frontend2, ui/loadscs, ui/radar/radarNN   (texture sets)
  <out>/weapons/<model>/<texture>.png                                  (icon, crosshair)
  <out>/data/fonts.dat                                                 (font metrics)
  <out>/hd-overrides.json                                              (sources, SHA-256)

The host reads them with -SaHdRoot=<out> (Play.cmd passes build\\hd-overrides) and
ignores them with -SaNoHd. Nothing is written into the sources; the staging folder and
the output are under build/ (ignored by Git). docs/notes/hd-assets.ru.md lists the
replacements.

Usage:
  python tools/hd_overrides.py [--mods DIR] [--aspect-fixes DIR] [--converter EXE] [--out DIR]
"""

from __future__ import annotations

import argparse
import hashlib
import json
import shutil
import struct
import subprocess
import sys
from pathlib import Path
from sa_paths import sa_path_or  # noqa: E402

REPO = Path(__file__).resolve().parent.parent
DEFAULT_MODS = sa_path_or("SA_REFERENCE_DIR", Path("SA_REFERENCE_DIR-not-set")) / "modloader"
DEFAULT_ASPECT = sa_path_or("SA_ASPECT_FIXES_DIR")
DEFAULT_CONVERTER = sa_path_or("SA_CONVERTER")

# (mod folder, file in it, staged path). A later line wins when two stage the same
# path: modloader gives "hq loadscreens" and "hq backgrounds" the same priority and
# both carry fronten2.txd; the backgrounds one is the menu background replacement.
LOOSE = [
    ("hq hud", "hud.txd", "models/hud.txd"),
    ("hq fonts ru", "models/fonts.txd", "models/fonts.txd"),
    ("hq loadscreens", "LOADSCS.txd", "models/txd/loadscs.txd"),
    ("hq loadscreens", "fronten2.txd", "models/fronten2.txd"),
    ("hq backgrounds", "fronten2.txd", "models/fronten2.txd"),
]
FONTS_DAT = ("hq fonts ru", "data/fonts.dat")
MAP_FOLDER = "hq map"
WEAPON_FOLDER = "hq weapon icons"
# sa-aspect-ratio-fixes extras: the rectangular camera viewfinder frame, the
# "cameraCrosshair" texture of camera.txd.
CAMERA_FRAME = ("extras/cameraCrosshair.png", "weapons/camera/cameraCrosshair.png")

SECTOR = 2048


def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def write_img(path: Path, entries: list[tuple[str, Path]]) -> None:
    """An IMG VER2 archive (the gta3.img format): header, 32-byte directory entries,
    then each file at a 2048-byte sector boundary."""
    directory_sectors = (8 + 32 * len(entries) + SECTOR - 1) // SECTOR
    blobs = [src.read_bytes() for _, src in entries]
    with path.open("wb") as f:
        f.write(b"VER2" + struct.pack("<I", len(entries)))
        offset = directory_sectors
        for (name, _), data in zip(entries, blobs):
            sectors = (len(data) + SECTOR - 1) // SECTOR
            if sectors > 0xFFFF:
                raise SystemExit(f"{name}: too large for an IMG entry")
            encoded = name.encode("ascii")
            if len(encoded) > 23:
                raise SystemExit(f"{name}: IMG names are at most 23 characters")
            f.write(struct.pack("<IHH24s", offset, sectors, 0, encoded))
            offset += sectors
        f.write(b"\0" * (directory_sectors * SECTOR - f.tell()))
        for data in blobs:
            f.write(data)
            f.write(b"\0" * ((-len(data)) % SECTOR))


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--mods", type=Path, default=DEFAULT_MODS, help="the modloader folder with the hq * mods")
    parser.add_argument("--aspect-fixes", type=Path, default=DEFAULT_ASPECT, help="sa-aspect-ratio-fixes checkout")
    parser.add_argument("--converter", type=Path, default=DEFAULT_CONVERTER, help="ResourceConverter.exe")
    parser.add_argument("--out", type=Path, default=REPO / "build" / "hd-overrides")
    parser.add_argument("--stage", type=Path, default=REPO / "build" / "hd-overrides-stage")
    args = parser.parse_args()

    if not args.converter.is_file():
        raise SystemExit(f"no converter at {args.converter}")
    for path in (args.stage, args.out):
        if path.exists():
            shutil.rmtree(path)
    game = args.stage / "game"
    converted = args.stage / "converted"
    sources: list[dict] = []

    def record(src: Path, used_as: str) -> None:
        sources.append({"file": str(src), "sha256": sha256(src), "usedAs": used_as})

    # Loose dictionaries at the paths the converter knows (ui_sources.cpp kFixedSources,
    # models/txd/loadscs.txd).
    staged: dict[str, Path] = {}
    for mod, name, target in LOOSE:
        src = args.mods / mod / name
        if not src.is_file():
            print(f"skip: {src} is missing")
            continue
        staged[target] = src
    for target, src in staged.items():
        dst = game / target
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(src, dst)
        record(src, target)

    # Weapon dictionaries as script dictionaries (models/txd/<model>.txd -> ui/script/<model>),
    # moved to weapons/<model> afterwards; only the icon and crosshair textures are kept.
    weapons: list[str] = []
    weapon_dir = args.mods / WEAPON_FOLDER
    for src in sorted(weapon_dir.glob("*.txd")) if weapon_dir.is_dir() else []:
        model = src.stem.lower()
        if model == "loadscs":
            continue
        dst = game / "models" / "txd" / f"{model}.txd"
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(src, dst)
        record(src, f"weapons/{model}")
        weapons.append(model)

    # Radar tiles: CRadar streams radarNN.txd from gta3.img, so they go into an archive.
    tiles: list[tuple[str, Path]] = []
    map_dir = args.mods / MAP_FOLDER
    for index in range(144):
        src = map_dir / f"radar{index:02d}.txd"
        if src.is_file():
            tiles.append((f"radar{index:02d}.txd", src))
            record(src, f"ui/radar/radar{index:02d}")
    (game / "models").mkdir(parents=True, exist_ok=True)
    write_img(game / "models" / "gta3.img", tiles)

    print(f"staged {len(staged)} dictionaries, {len(weapons)} weapon dictionaries, {len(tiles)} radar tiles")
    result = subprocess.run([str(args.converter), "convert", str(game), str(converted), "--asset", "texturesets"],
                            capture_output=True, text=True)
    sys.stdout.write(result.stdout)
    sys.stderr.write(result.stderr)
    if result.returncode != 0:
        print(f"converter failed ({result.returncode})")
        return 1

    args.out.mkdir(parents=True)
    ui_src = converted / "content" / "ui"
    for folder in ("hud", "fonts", "frontend2", "loadscs", "radar"):
        if (ui_src / folder).is_dir():
            shutil.copytree(ui_src / folder, args.out / "ui" / folder)
    kept_weapon_textures = 0
    for model in weapons:
        folder = ui_src / "script" / model
        if not folder.is_dir():
            print(f"warning: no textures converted for {model}")
            continue
        for png in folder.glob("*.png"):
            stem = png.stem.lower()
            if stem.endswith("icon") or stem.endswith("crosshair"):
                target = args.out / "weapons" / model / png.name
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(png, target)
                kept_weapon_textures += 1

    fonts_dat = args.mods / FONTS_DAT[0] / FONTS_DAT[1]
    if fonts_dat.is_file():
        (args.out / "data").mkdir()
        shutil.copyfile(fonts_dat, args.out / "data" / "fonts.dat")
        record(fonts_dat, "data/fonts.dat")

    frame = args.aspect_fixes / CAMERA_FRAME[0]
    if frame.is_file():
        target = args.out / CAMERA_FRAME[1]
        target.parent.mkdir(parents=True, exist_ok=True)
        # The dictionary's own name for it, so a converted camera.txd crosshair is replaced.
        for old in target.parent.glob("*.png"):
            if old.stem.lower() == "cameracrosshair":
                old.unlink()
        shutil.copyfile(frame, target)
        record(frame, CAMERA_FRAME[1])

    converter_hash = sha256(args.converter)
    manifest = {
        "converter": {"file": str(args.converter), "sha256": converter_hash,
                      "command": "convert <stage>/game <stage>/converted --asset texturesets"},
        "sources": sources,
    }
    (args.out / "hd-overrides.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    pngs = sum(1 for _ in args.out.rglob("*.png"))
    print(f"wrote {pngs} PNG files ({kept_weapon_textures} weapon icons/crosshairs) to {args.out}")
    shutil.rmtree(args.stage)
    return 0


if __name__ == "__main__":
    sys.exit(main())
