"""Undo Interchange's normal-map detection on imported game textures (bug 163).

Every texture of the game is a colour texture: RenderWare has no normal maps, and the converter
writes each TXD texture as a glTF baseColorTexture. Unreal's Interchange texture pipeline still
runs bDetectNormalMapTexture on import and flags textures whose colours look like a tangent-space
normal map (mostly blue) as TC_Normalmap in a *_NormalMap LOD group, linear (sRGB off). Such a
texture is compressed to BC5: only red and green survive, blue and alpha are lost. bluepat_LAw2
(the blue wave signs of the Santa Maria apartment towers, SanCliff02Tr_LAw2) drew opaque, yellow
where it is white and green where it is blue, instead of blue waves at alpha 170 over the wall.

apply_texture() puts one such texture back to a colour texture: TC_Default, sRGB on, the LOD
group without "NormalMap", no green flip. The import scripts call it after each import; main()
fixes the textures already imported. It changes nothing else and is idempotent:

    UnrealEditor-Cmd SaUnreal.uproject -run=pythonscript "-script=tools/ue_texture_colour.py" -unattended -nosplash -nullrhi

-SaReportOnly lists the flagged textures without changing them; -SaRoots=/Game/WorldProbe,...
limits the search (the default is all of /Game).
"""
import sys

import unreal

DEFAULT_ROOTS = ["/Game"]


def argument(name, default=None):
    for item in sys.argv[1:]:
        for part in item.split():
            if part == f"-{name}":
                return True
            if part.startswith(f"-{name}="):
                return part.split("=", 1)[1]
    return default


def colour_group(group):
    # TEXTUREGROUP_WORLD_NORMAL_MAP -> TEXTUREGROUP_WORLD and so on for every *_NORMAL_MAP group.
    name = str(group).split(".")[-1].upper()
    if not name.endswith("_NORMAL_MAP"):
        return group
    return getattr(unreal.TextureGroup, name[:-len("_NORMAL_MAP")], unreal.TextureGroup.TEXTUREGROUP_WORLD)


def flagged(asset):
    return asset.get_editor_property("compression_settings") == unreal.TextureCompressionSettings.TC_NORMALMAP


def apply_texture(asset):
    """Puts a texture Interchange took for a normal map back to colour; returns True when it changed."""
    if not isinstance(asset, unreal.Texture2D) or not flagged(asset):
        return False
    asset.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT)
    asset.set_editor_property("srgb", True)
    asset.set_editor_property("lod_group", colour_group(asset.get_editor_property("lod_group")))
    asset.set_editor_property("flip_green_channel", False)
    return True


def main():
    report_only = bool(argument("SaReportOnly", False))
    roots = str(argument("SaRoots", ",".join(DEFAULT_ROOTS))).split(",")
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    registry.search_all_assets(True)
    search = unreal.ARFilter(class_paths=[unreal.TopLevelAssetPath("/Script/Engine", "Texture2D")],
                             package_paths=roots, recursive_paths=True)
    found = list(registry.get_assets(search))
    changed = []
    for index, data in enumerate(found):
        if index and index % 500 == 0:
            unreal.SystemLibrary.collect_garbage()
            unreal.log(f"Texture colour: {index} of {len(found)}, {len(changed)} flagged as normal maps.")
        # The registry carries the compression setting; only flagged textures are loaded.
        try:
            tag = str(data.get_tag_value("CompressionSettings") or "")
        except Exception:
            tag = ""
        if tag and "Normalmap" not in tag:
            continue
        asset = data.get_asset()
        if not isinstance(asset, unreal.Texture2D) or not flagged(asset):
            continue
        name = str(data.package_name)
        changed.append(name)
        unreal.log(f"Texture colour: {name} was imported as a normal map.")
        if not report_only and apply_texture(asset):
            unreal.EditorAssetLibrary.save_loaded_asset(asset, False)
    verb = "listed" if report_only else "put back to colour"
    unreal.log(f"Texture colour ({', '.join(roots)}): {len(found)} textures, {len(changed)} {verb}.")


if __name__ == "__main__":
    main()
