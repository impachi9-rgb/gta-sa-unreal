"""Turns the point-filtered world textures into bilinear ones, as the executable does on load.

RwTextureGtaStreamRead (0x730E60) changes the filter of every texture it reads from a TXD:
rwFILTERNEAREST (1) becomes rwFILTERLINEAR (2) and rwFILTERMIPNEAREST (3) becomes
rwFILTERMIPLINEAR (4) (0x730F58..0x730F71). The converter keeps the TXD's own filter in the glTF
sampler and the glTF import follows it, so 565 models (168 of them trees of vegepart) were drawn
with square texels. tools/ue_world_texture_mips.py supersedes this script: it gives every world
texture the anisotropic TF_Default the executable samples at high effects quality (bug 32).
Run through the editor's Python commandlet; it is idempotent:

    UnrealEditor-Cmd SaUnreal.uproject -run=pythonscript -script=tools/ue_world_texture_filter.py -unattended -nosplash -nullrhi
"""
import unreal

ROOTS = ["/Game/WorldProbe", "/Game/CoordinateProbe"]


def fix_texture(asset):
    """Returns True when the texture was point filtered and is bilinear now."""
    if not isinstance(asset, unreal.Texture2D):
        return False
    if asset.get_editor_property("filter") != unreal.TextureFilter.TF_NEAREST:
        return False
    asset.set_editor_property("filter", unreal.TextureFilter.TF_BILINEAR)
    return True


def main():
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    registry.search_all_assets(True)
    search = unreal.ARFilter(class_paths=[unreal.TopLevelAssetPath("/Script/Engine", "Texture2D")],
                             package_paths=ROOTS, recursive_paths=True)
    found = registry.get_assets(search)
    changed = 0
    untagged = 0
    for data in found:
        tag = data.get_tag_value("Filter")
        if tag is None:
            untagged += 1
        elif "Nearest" not in str(tag):
            continue
        asset = data.get_asset()
        if fix_texture(asset):
            unreal.EditorAssetLibrary.save_loaded_asset(asset, False)
            changed += 1
    unreal.log(f"World texture filter: {len(found)} textures, {untagged} without a Filter tag, {changed} changed to bilinear.")


if __name__ == "__main__":
    main()
