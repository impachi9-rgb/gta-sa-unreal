"""Counts mip levels, the automatic-mipmap flag and filter modes of the textures in TXD files.

Answers "how many textures does the original game draw with mip levels" from the data the
executable loads, without a game run. Reads, never writes:

- a directory of TXD files (plain `*.txd`, or the Resource System's native cache
  `cache/native/txd/*.txd.<hash>`, which puts a 16-byte `RSCK` header before the chunk);
- an IMG version 2 archive (`models/gta3.img`), every `.txd` entry in it.

RenderWare Direct3D 9 native texture (chunk 0x15, struct 0x01, platform 9): filter and
addressing, name[32], mask[32], raster format, D3D format, width, height, depth, level count,
raster type, flags (bit 0 alpha, 1 cube map, 2 automatic mipmaps, 3 compressed). A raster with
the automatic-mipmap flag stores one level and the D3D9 driver creates the chain on load
(D3DUSAGE_AUTOGENMIPMAP); docs/notes/world-render-bugs.ru.md, bug 32.

    python tools/txd_mip_report.py "%SA_GAME_DIR%/cache/native/txd"
    python tools/txd_mip_report.py "%SA_REFERENCE_DIR%/models/gta3.img" --list-single
"""
import argparse
import collections
import struct
import sys
from pathlib import Path

CHUNK_TXD = 0x16
CHUNK_NATIVE = 0x15
CHUNK_STRUCT = 0x01
RASTER_MIPMAP = 0x8000
RASTER_AUTOMIPMAP = 0x1000


def chunks(data, offset, end):
    while offset + 12 <= end:
        kind, size, _version = struct.unpack_from("<III", data, offset)
        body = offset + 12
        if body + size > end:
            return
        yield kind, body, body + size
        offset = body + size


def native_textures(data):
    """Yields (name, platform, filter, raster format, width, height, levels, flags)."""
    start = 16 if data[:4] == b"RSCK" else 0
    for kind, body, end in chunks(data, start, len(data)):
        if kind != CHUNK_TXD:
            continue
        for child, child_body, child_end in chunks(data, body, end):
            if child != CHUNK_NATIVE:
                continue
            for part, part_body, _part_end in chunks(data, child_body, child_end):
                if part != CHUNK_STRUCT:
                    continue
                platform, filter_addressing = struct.unpack_from("<II", data, part_body)
                name = data[part_body + 8:part_body + 40].split(b"\0", 1)[0].decode("latin-1")
                if platform == 9:
                    raster, _d3d, width, height, _depth, levels, _type, flags = struct.unpack_from(
                        "<IIHHBBBB", data, part_body + 72)
                elif platform == 8:
                    raster, _alpha, width, height, _depth, levels, _type, flags = struct.unpack_from(
                        "<IIHHBBBB", data, part_body + 72)
                    flags = 0x4 if raster & RASTER_AUTOMIPMAP else 0
                else:
                    break
                yield name, platform, filter_addressing & 0xFF, raster, width, height, levels, flags
                break


def txd_sources(path):
    """Yields (label, bytes) for every TXD in a directory or an IMG v2 archive."""
    if path.is_dir():
        for file in sorted(path.iterdir()):
            if ".txd" in file.name.lower():
                yield file.name, file.read_bytes()
        return
    with path.open("rb") as archive:
        header = archive.read(8)
        if header[:4] != b"VER2":
            raise SystemExit(f"{path}: not an IMG version 2 archive")
        count = struct.unpack_from("<I", header, 4)[0]
        directory = archive.read(32 * count)
        for index in range(count):
            offset, streaming, _archive_size = struct.unpack_from("<IHH", directory, 32 * index)
            name = directory[32 * index + 8:32 * index + 32].split(b"\0", 1)[0].decode("latin-1")
            if not name.lower().endswith(".txd"):
                continue
            archive.seek(offset * 2048)
            yield name, archive.read(streaming * 2048)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("source", type=Path, help="directory of TXD files or an IMG v2 archive")
    parser.add_argument("--list-single", action="store_true",
                        help="print the textures drawn without mip levels (one level, no automatic flag)")
    arguments = parser.parse_args()

    totals = collections.Counter()
    filters = collections.Counter()
    single = []
    files = 0
    for label, data in txd_sources(arguments.source):
        files += 1
        for name, _platform, filter_mode, raster, width, height, levels, flags in native_textures(data):
            totals["textures"] += 1
            automatic = bool(flags & 0x4) or bool(raster & RASTER_AUTOMIPMAP)
            if levels > 1:
                totals["stored chain"] += 1
            elif automatic:
                totals["automatic chain"] += 1
            else:
                totals["single level"] += 1
                if width > 1 or height > 1:
                    single.append((label, name, width, height, filter_mode))
            filters[(filter_mode, "mips" if levels > 1 or automatic else "one level")] += 1
    print(f"{arguments.source}: {files} TXD files, {totals['textures']} textures")
    for key in ("stored chain", "automatic chain", "single level"):
        print(f"  {key:16} {totals[key]}")
    print("  filter mode x mips:")
    for (mode, mips), count in sorted(filters.items()):
        print(f"    {mode} {mips:9} {count}")
    if arguments.list_single:
        for label, name, width, height, mode in single:
            print(f"  single {label} {name} {width}x{height} filter {mode}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
