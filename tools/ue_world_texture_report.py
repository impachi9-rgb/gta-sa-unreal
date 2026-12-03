"""Read-only report of the imported textures: filter, mip generation, LOD group, compression.

Per root (the world, the peds, the resource probe) it counts the textures drawn with one level:
TMGS_NoMipmaps, or tagged SaTxdMipmaps=false and put back to one level by
ue_world_texture_mips.py -SaWorldMips=source. The textures the host makes at run time are counted
by tools/runtime_texture_report.py (statically) and by the console command sa.RuntimeTextureMips.

Counts the asset registry tags of every Texture2D under the world roots and loads a sample to
read the properties the registry does not carry (mip count of the platform data, streaming,
LOD bias). Changes and saves nothing. Writes its result to the log and, when given,
to -SaReport=<path> as JSON:

    UnrealEditor-Cmd SaUnreal.uproject -run=pythonscript "-script=tools/ue_world_texture_report.py -SaReport=<path>" -unattended -nosplash -nullrhi
"""
import collections
import json
import sys

import unreal

ROOTS = ["/Game/WorldProbe", "/Game/CoordinateProbe", "/Game/World", "/Game/Peds", "/Game/ResourceProbe",
         "/Game/SaMaterials"]
TAGS = ("Filter", "MipGenSettings", "LODGroup", "CompressionSettings", "NeverStream", "SRGB",
        "Dimensions", "Format", "NumMips", "LODBias", "MaxTextureSize")
SAMPLE = 400


def argument(name):
    for item in sys.argv[1:]:
        for part in item.split():
            if part.startswith(f"-{name}="):
                return part.split("=", 1)[1]
    return None


def property_or_none(asset, name):
    try:
        return str(asset.get_editor_property(name))
    except Exception:
        return None


def main():
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    registry.search_all_assets(True)
    search = unreal.ARFilter(class_paths=[unreal.TopLevelAssetPath("/Script/Engine", "Texture2D")],
                             package_paths=ROOTS, recursive_paths=True)
    found = list(registry.get_assets(search))
    counts = {tag: collections.Counter() for tag in TAGS}
    pairs = collections.Counter()
    per_root = {root: collections.Counter() for root in ROOTS}
    for data in found:
        root = next((r for r in ROOTS if str(data.package_name).startswith(r + "/")), None)
        if root:
            mipgen = data.get_tag_value("MipGenSettings")
            single = mipgen is not None and "NoMipmaps" in str(mipgen)
            per_root[root]["textures"] += 1
            per_root[root]["one_level" if single else "chain"] += 1
        values = {}
        for tag in TAGS:
            value = data.get_tag_value(tag)
            values[tag] = None if value is None else str(value)
            if tag != "Dimensions":
                counts[tag][values[tag]] += 1
        pairs[(values["Filter"], values["MipGenSettings"])] += 1
    sample = []
    step = max(1, len(found) // SAMPLE)
    for data in found[::step][:SAMPLE]:
        asset = data.get_asset()
        if not isinstance(asset, unreal.Texture2D):
            continue
        sample.append({
            "path": str(data.package_name),
            "filter": property_or_none(asset, "filter"),
            "mip_gen_settings": property_or_none(asset, "mip_gen_settings"),
            "lod_group": property_or_none(asset, "lod_group"),
            "lod_bias": property_or_none(asset, "lod_bias"),
            "never_stream": property_or_none(asset, "never_stream"),
            "compression_settings": property_or_none(asset, "compression_settings"),
            "size": [asset.blueprint_get_size_x(), asset.blueprint_get_size_y()],
            "tags": {tag: (None if data.get_tag_value(tag) is None else str(data.get_tag_value(tag)))
                     for tag in TAGS},
        })
    sample_counts = collections.Counter((item["filter"], item["mip_gen_settings"], item["lod_group"],
                                         item["never_stream"], item["lod_bias"]) for item in sample)
    report = {
        "textures": len(found),
        "per_root": {root: dict(counter) for root, counter in per_root.items()},
        "tags": {tag: dict(counter.most_common()) for tag, counter in counts.items()},
        "filter_x_mipgen": {f"{a} | {b}": n for (a, b), n in pairs.most_common()},
        "sample_size": len(sample),
        "sample_properties": {" | ".join(map(str, key)): n for key, n in sample_counts.most_common()},
        "sample": sample[:40],
    }
    text = json.dumps(report, indent=1)
    unreal.log(f"World texture report: {len(found)} textures")
    for line in text.splitlines()[:200]:
        unreal.log(line)
    path = argument("SaReport")
    if path:
        with open(path, "w", encoding="utf-8") as output:
            output.write(text)


if __name__ == "__main__":
    main()
