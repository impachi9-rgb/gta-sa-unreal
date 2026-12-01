"""Write Content/World/WorldRegistry.txt and TxdRegistry.txt for the streamed world (roadmap P7).

WorldRegistry.txt: one line per imported model: legacy model id, the Unreal static mesh object
path and the model's streamed size in bytes. TxdRegistry.txt: one line per texture dictionary the
models name: its lower case name and its streamed size. The sizes are CStreamingInfo::m_CDSize
of the DFF and TXD entries: read from the directories of the player's own IMG archives when
--img names them (gta3.img, gta_int.img), else the converted files stand in (the GLB alone; each
texture of the dictionary once, DDS before PNG). The game reads the IDE and IPL files itself;
these files only say where each model's cooked mesh is and how much the streamer counts for it.
"""
import argparse
import json
import struct
from pathlib import Path

SECTOR = 2048


def img_directory(paths):
    """Lower case entry name -> size in bytes from VER2 IMG directories (later archives win)."""
    sizes = {}
    for path in paths:
        with path.open("rb") as archive:
            header = archive.read(8)
            if header[:4] != b"VER2":
                raise RuntimeError(f"{path} is not a VER2 IMG archive")
            count = struct.unpack("<I", header[4:8])[0]
            directory = archive.read(32 * count)
        for index in range(count):
            _, size, _, name = struct.unpack("<IHH24s", directory[index * 32:index * 32 + 32])
            sizes[name.split(b"\0")[0].decode("latin-1").casefold()] = size * SECTOR
    return sizes


def texture_dictionary(asset):
    for item in asset.get("gtasa_metadata", []):
        name = item.get("value", {}).get("textureDictionary")
        if name:
            return name.casefold()
    return None


def build(project, manifest_path, result_path, img_paths):
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    result = json.loads(result_path.read_text(encoding="utf-8"))
    img = img_directory(img_paths)
    sizes = {}
    dictionaries = {}
    from_img = 0
    for asset in manifest["assets"]:
        dff = Path(asset["relative"]).stem.casefold() + ".dff"
        from_img += dff in img
        sizes[asset["definition"]["id"]] = img.get(dff, Path(asset["source"]).stat().st_size)
        textures = dictionaries.setdefault(texture_dictionary(asset), {})
        for dependency in asset["dependencies"]:
            path = Path(dependency["source"])
            stem = str(path.with_suffix("")).casefold()
            if path.suffix.lower() == ".dds" or stem not in textures:
                textures[stem] = path.stat().st_size
    lines = []
    for asset in sorted(result["assets"], key=lambda item: item["model_id"]):
        identifier = asset["model_id"]
        lines.append(f"{identifier}\t{asset['mesh']}\t{sizes[identifier]}")
    txd_lines = [f"{name}\t{img.get(name + '.txd', sum(textures.values()))}"
                 for name, textures in sorted(dictionaries.items()) if name]
    output = project / "Content/World/WorldRegistry.txt"
    output.parent.mkdir(parents=True, exist_ok=True)
    for path, content in ((output, lines), (output.with_name("TxdRegistry.txt"), txd_lines)):
        # A new file: the old one may be a hard link shared with another checkout.
        path.unlink(missing_ok=True)
        path.write_text("\n".join(content) + "\n", encoding="utf-8", newline="\n")
    print(f"Registered {len(lines)} models and {len(txd_lines)} texture dictionaries in {output.parent}; "
          f"{from_img} model sizes from IMG directories")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--project", type=Path, default=Path("."))
    parser.add_argument("--manifest", type=Path, default=Path("references/full-world.json"))
    parser.add_argument("--result", type=Path, default=Path("references/full-world-import-result.json"))
    parser.add_argument("--img", type=Path, action="append", default=[],
                        help="the player's IMG archive for m_CDSize (repeat for gta3.img and gta_int.img)")
    args = parser.parse_args()
    build(args.project.resolve(), args.manifest, args.result, args.img)
