"""Mip levels that keep the alpha coverage of alpha-tested world textures (bug 310).

The executable draws the world's alpha materials with an alpha test: reference 100 for the
draw-last models (CVisibilityPlugins::RenderEntity, 0x732C1A) and 140 for the other models outside
interiors (CRenderer::RenderEverythingBarRoads, 0x553AA0); tools/ue_world_blend_modes.py gives
their instances M_GtaWorld_AlphaTest and M_GtaWorld_AlphaTestOpaque at the same references.

The textures of those TXDs store one level, and the executable samples that level (the power
lines' telewires_law / telewireslong in cunte_wires, hub_alpha and lahills_wiresnshit3: one level,
no automatic-mipmap flag, tools/txd_mip_report.py). tools/ue_world_texture_mips.py builds Unreal's
chain for such textures (ADR 0031, a deviation against the shimmer of bug 32). For a thin opaque
line in a clear texture (a wire two texels high in 32) the averaged levels fall under the
reference: 170 on level 0, about 85 two levels down, and the alpha test drops the wire where those
levels are sampled. The distant power lines turned into dashes while the original, sampling level
0, draws them whole (frames build/original-frames/310 against the port).

This script sets Unreal's bDoScaleMipsForAlphaCoverage on the textures of the alpha-tested world
materials whose mips are generated (tagged SaTxdMipmaps=false by ue_world_texture_mips.py), with
the material's reference as the alpha threshold (the lower one when a texture serves both): each
generated level keeps the share of texels that pass the test. Textures whose TXD stores its own
chain are left alone.

    UnrealEditor-Cmd SaUnreal.uproject -run=pythonscript "-script=tools/ue_world_alpha_coverage_mips.py -SaAlphaCoverageMips=on" -unattended -nosplash -nullrhi

-SaAlphaCoverageMips=off clears the setting again (the plain averaged chain of ADR 0031); the
script is idempotent. It finds the alpha-tested instances by the asset registry's Parent tags and
loads only those (ADR 0148; loading all 57 000 instances took 7 of its 9 minutes);
-SaAlphaCoverageVerify=1 compares that with the full load and changes nothing. Run it after ue_world_texture_mips.py and ue_world_blend_modes.py.
"""
import sys

import unreal

ROOTS = ["/Game/WorldProbe", "/Game/CoordinateProbe"]
SOURCE_TAG = "SaTxdMipmaps"
TEXTURE_PARAMETER = "BaseColorTexture"
REFERENCES = {
    "M_GtaWorld_AlphaTest": 100.0 / 255.0,        # draw-last models
    "M_GtaWorld_AlphaTestOpaque": 140.0 / 255.0,  # the opaque lists outside interiors
}
MODES = ("on", "off")


def argument(name, default):
    for item in sys.argv[1:]:
        for part in item.split():
            if part.startswith(f"-{name}="):
                return part.split("=", 1)[1]
    return default


def base_material_name(instance):
    parent = instance
    while isinstance(parent, unreal.MaterialInstance):
        parent = parent.get_editor_property("parent")
    return parent.get_name() if parent else ""


def tested_textures_loaded(registry):
    """Maps the path of each texture of an alpha-tested world material to its lowest reference,
    loading every material instance of the world (57 000; about 7 minutes)."""
    search = unreal.ARFilter(class_paths=[unreal.TopLevelAssetPath("/Script/Engine", "MaterialInstanceConstant")],
                             package_paths=ROOTS, recursive_paths=True)
    found = list(registry.get_assets(search))
    references = {}
    for index, data in enumerate(found):
        if index and index % 1000 == 0:
            unreal.SystemLibrary.collect_garbage()
            unreal.log(f"Alpha coverage mips: {index} of {len(found)} materials read.")
        instance = data.get_asset()
        if not isinstance(instance, unreal.MaterialInstanceConstant):
            continue
        add_reference(references, instance, REFERENCES.get(base_material_name(instance)))
    return references


def add_reference(references, instance, reference):
    if reference is None:
        return
    texture = unreal.MaterialEditingLibrary.get_material_instance_texture_parameter_value(instance, TEXTURE_PARAMETER)
    if not texture:
        return
    path = texture.get_path_name()
    references[path] = min(reference, references.get(path, reference))


def object_path(text):
    """The object path of a registry tag value: /Script/Engine.Material'/Game/A.A' or /Game/A.A."""
    text = str(text or "").strip()
    if "'" in text:
        text = text.split("'")[1]
    return text


def tested_textures(registry):
    """The same map as tested_textures_loaded, loading only the instances whose parent chain ends
    in an alpha-tested parent. The chain is read from the asset registry's Parent tag
    (UMaterialInstance::Parent is AssetRegistrySearchable); the registry has it from the files on
    disk, and an editor save updates it (UEditorEngine::Save -> IAssetRegistry::AssetsSaved), so
    it is the saved state either way. An instance without the tag is loaded and checked as before."""
    search = unreal.ARFilter(class_paths=[unreal.TopLevelAssetPath("/Script/Engine", "MaterialInstanceConstant")],
                             package_paths=ROOTS, recursive_paths=True)
    found = list(registry.get_assets(search))
    parents = {}
    untagged = []
    for data in found:
        path = f"{data.package_name}.{data.asset_name}"
        parent = object_path(data.get_tag_value("Parent"))
        if parent:
            parents[path] = parent
        else:
            untagged.append(data)

    def root_name(path):
        seen = set()
        while path in parents and path not in seen:
            seen.add(path)
            path = parents[path]
        return path.rsplit(".", 1)[-1] if path else ""

    references = {}
    candidates = [data for data in found
                  if REFERENCES.get(root_name(f"{data.package_name}.{data.asset_name}")) is not None]
    for index, data in enumerate(candidates + untagged):
        if index and index % 1000 == 0:
            unreal.SystemLibrary.collect_garbage()
        instance = data.get_asset()
        if isinstance(instance, unreal.MaterialInstanceConstant):
            add_reference(references, instance, REFERENCES.get(base_material_name(instance)))
    unreal.log(f"Alpha coverage mips: {len(found)} materials, {len(candidates)} with an alpha-tested parent by "
               f"their Parent tag, {len(untagged)} without the tag loaded.")
    return references


def main():
    mode = argument("SaAlphaCoverageMips", "on")
    if mode not in MODES:
        raise RuntimeError(f"Unknown mode {mode}; expected one of {MODES}")
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    registry.search_all_assets(True)
    references = tested_textures(registry)
    if argument("SaAlphaCoverageVerify", "0") == "1":
        # Checks the Parent-tag scan against loading every instance; changes nothing.
        loaded = tested_textures_loaded(registry)
        if loaded != references:
            missing = sorted(set(loaded) - set(references))[:10]
            extra = sorted(set(references) - set(loaded))[:10]
            raise RuntimeError(f"Parent-tag scan differs from the full scan: {len(loaded)} against "
                               f"{len(references)} textures; missing {missing}, extra {extra}")
        unreal.log(f"Alpha coverage mips: the Parent-tag scan matches the full scan ({len(loaded)} textures).")
        return
    library = unreal.EditorAssetLibrary
    changed = skipped = 0
    for path, reference in sorted(references.items()):
        texture = unreal.load_asset(path)
        if not isinstance(texture, unreal.Texture2D):
            continue
        if library.get_metadata_tag(texture, SOURCE_TAG) != "false":
            skipped += 1  # the TXD's own chain, or no generated mips
            continue
        wanted = mode == "on"
        thresholds = unreal.Vector4(0.0, 0.0, 0.0, reference if wanted else 0.0)
        current = texture.get_editor_property("do_scale_mips_for_alpha_coverage")
        current_thresholds = texture.get_editor_property("alpha_coverage_thresholds")
        if current == wanted and abs(current_thresholds.w - thresholds.w) < 1e-6:
            continue
        texture.set_editor_property("do_scale_mips_for_alpha_coverage", wanted)
        texture.set_editor_property("alpha_coverage_thresholds", thresholds)
        library.save_loaded_asset(texture, False)
        changed += 1
    unreal.log(f"Alpha coverage mips ({mode}): {len(references)} textures of alpha-tested world materials, "
               f"{skipped} without generated mips, {changed} changed.")


if __name__ == "__main__":
    main()
