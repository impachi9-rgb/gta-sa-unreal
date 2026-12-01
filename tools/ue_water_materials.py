"""Makes the water materials the host draws with (Source/SaUnreal/Private/SaBootstrapWater.cpp).

CWaterLevel::RenderWater draws with RenderWare's immediate mode, unlit: the raster times the
vertex colour, fogged (rwRENDERSTATEFOGENABLE), the texture wrapped. It is the particles'
shader (tools/ue_fx_materials.py: the world shader without the building pipeline's ambient term),
so both materials are copies of M_GtaFx_Alpha:

    /Game/SaMaterials/Water/M_GtaWater         the surface and the water fog: source alpha over
                                               inverse source alpha, no depth write (render state
                                               8 = 0 before the surface pass)
    /Game/SaMaterials/Water/M_GtaWater_Seabed  the sea floor at the map edge (seabd32, colour
                                               0xFF505050): opaque, depth written, as the first
                                               pass of RenderWater leaves the depth write on

Copies rather than the FX asset itself, so that a change for the water does not reach the
particles. The host draws both windings (RenderWare culls nothing here), so the materials stay
one-sided. Without them the host falls back to M_GtaFx_Alpha and logs it.

Needs M_GtaFx_Alpha (run tools/ue_fx_materials.py first). Run through the editor's Python
commandlet in the main checkout (it changes Content/); it is idempotent:
    UnrealEditor-Cmd SaUnreal.uproject -run=pythonscript -script=tools/ue_water_materials.py -unattended -nosplash -nullrhi
"""
import unreal

SOURCE = "/Game/SaMaterials/Fx/M_GtaFx_Alpha"
SURFACE = "/Game/SaMaterials/Water/M_GtaWater"
SEABED = "/Game/SaMaterials/Water/M_GtaWater_Seabed"


def copy(target):
    if unreal.EditorAssetLibrary.does_asset_exist(target):
        material = unreal.EditorAssetLibrary.load_asset(target)
    else:
        material = unreal.EditorAssetLibrary.duplicate_asset(SOURCE, target)
    if material is None:
        raise RuntimeError(f"Could not make {target} from {SOURCE}")
    return material


def main():
    if not unreal.EditorAssetLibrary.does_asset_exist(SOURCE):
        raise RuntimeError(f"{SOURCE} is missing: run tools/ue_fx_materials.py first")
    names = [str(name) for name in unreal.MaterialEditingLibrary.get_texture_parameter_names(
        unreal.EditorAssetLibrary.load_asset(SOURCE))]
    if "BaseColorTexture" not in names:
        raise RuntimeError(f"{SOURCE} has no BaseColorTexture parameter (has {names})")
    surface = copy(SURFACE)
    surface.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    surface.set_editor_property("two_sided", False)
    seabed = copy(SEABED)
    seabed.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    seabed.set_editor_property("two_sided", False)
    for material, path in ((surface, SURFACE), (seabed, SEABED)):
        unreal.MaterialEditingLibrary.recompile_material(material)
        if not unreal.EditorAssetLibrary.save_asset(path, only_if_is_dirty=False):
            raise RuntimeError(f"Could not save {path}")
        unreal.log(f"ue_water_materials: {path} ({material.get_editor_property('blend_mode')})")


main()
