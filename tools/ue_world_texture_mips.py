"""Mip levels and the sampler of the imported world textures (bug 32, docs/notes/world-render-bugs.ru.md).

Filter. RwTextureGtaStreamRead (0x730E60) gives every texture it reads from a TXD the device's
maximum anisotropy (0x730F79..0x730FAF: when the device has D3DPRASTERCAPS_ANISOTROPY, flag
0xC87FFC set in 0x748C5B, and g_fx quality is above medium, the value is D3DCAPS9.MaxAnisotropy,
0x748F20). RwD3D9SetTexture (0x7FDE70) then samples a texture whose anisotropy is above 1 with
table entry 7 at 0x884950 whatever its TXD filter mode: anisotropic minification and
magnification, linear between mip levels. In Unreal that is TF_Default with the World LOD group
(MinMagFilter=aniso), which the D3D11 RHI samples as D3D11_FILTER_ANISOTROPIC (linear between
levels); the degree is r.MaxAnisotropy, which the host sets from the menu's effects quality.
The glTF import had kept the TXD filter instead (TF_Trilinear, TF_Bilinear), without anisotropy.

Mip levels. 22910 of the 29912 textures of the TXDs the content was converted from store one
level (tools/txd_mip_report.py) and the import builds them without mips (TMGS_NoMipmaps from the
converter's `mipmaps: false` hint). The user's reference installation draws the same textures
with full chains (all 26004 textures of its models/gta3.img). Mode "generate" (the default)
builds Unreal's chain (TMGS_FromTextureGroup, World: SimpleAverage) for them and tags each such
texture with SaTxdMipmaps=false; "source" puts the tagged textures back to a single level. This
is a deviation from the converted data, not from the executable, and the note records it.

Roots. Every root the content setup imports drawn textures into: the world (WorldProbe,
CoordinateProbe, World), the peds (Peds, whose 352 textures came in without mips as well) and the
resource probe. -SaMipRoots=/Game/A,/Game/B limits a run to some of them. /Game/SaMaterials holds
no imported texture. The textures the host makes at run time (vehicles, clothes, weapons, pickups,
water, plants...) get their chain from SaRuntimeTexture.h, with -SaRuntimeMips=off as the switch
(docs/notes/texture-mips.ru.md); HUD sprites and fonts are drawn 2D and keep one level.

Run through the editor's Python commandlet; it is idempotent:

    UnrealEditor-Cmd SaUnreal.uproject -run=pythonscript "-script=tools/ue_world_texture_mips.py -SaWorldMips=generate" -unattended -nosplash -nullrhi
"""
import sys

import unreal

ROOTS = ["/Game/WorldProbe", "/Game/CoordinateProbe", "/Game/World", "/Game/Peds", "/Game/ResourceProbe"]
SOURCE_TAG = "SaTxdMipmaps"
MODES = ("generate", "source")
DEFAULT_MODE = "generate"


def argument(name, default):
    for item in sys.argv[1:]:
        for part in item.split():
            if part.startswith(f"-{name}="):
                return part.split("=", 1)[1]
    return default


def apply_texture(asset, txd_has_mips, mode):
    """Sets the filter and mip generation of one world texture; returns True when it changed.

    txd_has_mips is False when the TXD stores one level, True when it stores a chain and None
    when the caller does not know (an existing asset: the tag or TMGS_NoMipmaps tells).
    """
    if mode not in MODES:
        raise RuntimeError(f"Unknown mip mode {mode}; expected one of {MODES}")
    changed = False
    if asset.get_editor_property("filter") != unreal.TextureFilter.TF_DEFAULT:
        asset.set_editor_property("filter", unreal.TextureFilter.TF_DEFAULT)
        changed = True
    library = unreal.EditorAssetLibrary
    tagged = library.get_metadata_tag(asset, SOURCE_TAG) == "false"
    settings = asset.get_editor_property("mip_gen_settings")
    single = (txd_has_mips is False or tagged or
              (txd_has_mips is None and settings == unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS))
    if single and not tagged:
        library.set_metadata_tag(asset, SOURCE_TAG, "false")
        changed = True
    if single:
        wanted = (unreal.TextureMipGenSettings.TMGS_FROM_TEXTURE_GROUP if mode == "generate"
                  else unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
        if settings != wanted:
            asset.set_editor_property("mip_gen_settings", wanted)
            changed = True
    return changed


def roots():
    given = argument("SaMipRoots", "")
    return [root for root in given.split(",") if root] if given else ROOTS


def main():
    mode = argument("SaWorldMips", DEFAULT_MODE)
    chosen = roots()
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    registry.search_all_assets(True)
    search = unreal.ARFilter(class_paths=[unreal.TopLevelAssetPath("/Script/Engine", "Texture2D")],
                             package_paths=chosen, recursive_paths=True)
    found = list(registry.get_assets(search))
    changed = 0
    per_root = {root: [0, 0] for root in chosen}
    for index, data in enumerate(found):
        if index and index % 500 == 0:
            unreal.SystemLibrary.collect_garbage()
            unreal.log(f"World texture mips: {index} of {len(found)}, {changed} changed.")
        asset = data.get_asset()
        if not isinstance(asset, unreal.Texture2D):
            continue
        root = next((r for r in chosen if str(data.package_name).startswith(r + "/")), None)
        if root:
            per_root[root][0] += 1
        if apply_texture(asset, None, mode):
            unreal.EditorAssetLibrary.save_loaded_asset(asset, False)
            changed += 1
            if root:
                per_root[root][1] += 1
    for root, (count, root_changed) in per_root.items():
        unreal.log(f"World texture mips ({mode}): {root}: {count} textures, {root_changed} changed.")
    unreal.log(f"World texture mips ({mode}): {len(found)} textures, {changed} changed.")


if __name__ == "__main__":
    main()
