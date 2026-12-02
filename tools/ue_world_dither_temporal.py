"""Makes the world's fade dither follow the temporal jitter (docs/adr/0156-deferred-package.ru.md, 0159).

M_GtaWorld (tools/ue_world_import.py) fades HLOD proxies, and every model with -SaFadeDither
(ADR 0152), by discarding pixels where an interleaved gradient noise in screen space is above the
fade. The noise was fixed on the screen. Under a temporal method (TSR, the default since the
renderer became deferred only, ADR 0159; TAA, DLAA and the vendor upscalers) a fixed pattern stays a
fixed pattern of holes, since the temporal resolve only averages what changes between frames. The
noise is offset by the jitter index, View.TemporalAAParams.x (Renderer/Private/SceneRendering.cpp),
as FAR_CLIP_DITHER_SHADER in ue_world_import.py does for every material a setup makes:

* without a temporal method (SMAA, FXAA, none) the index is always 0: the fixed pattern;
* with one, each jitter frame dithers with another threshold and the resolve shows a fade.

So the temporal line is right with every anti-aliasing, and there is no way back to keep. This
script brings content imported before it (the main checkout's, made by the forward era's
ue_world_import.py) to the same line: every material under /Game/SaMaterials whose custom node has
the old line (M_GtaWorld and the lit copies of tools/ue_lit_materials.py). Idempotent; a content
from a current setup has nothing to change.

    UnrealEditor-Cmd SaUnreal.uproject -run=pythonscript -script="tools/ue_world_dither_temporal.py" -unattended -nosplash -nullrhi
"""
import unreal

ROOT = "/Game/SaMaterials"
FIXED = "float2 P = Parameters.SvPosition.xy;"
TEMPORAL = "float2 P = Parameters.SvPosition.xy + View.TemporalAAParams.x * float2(47.0, 17.0);"
OUTPUTS = [unreal.MaterialProperty.MP_EMISSIVE_COLOR, unreal.MaterialProperty.MP_OPACITY,
           unreal.MaterialProperty.MP_OPACITY_MASK, unreal.MaterialProperty.MP_BASE_COLOR]


def custom_nodes(material):
    """The custom nodes reachable from the outputs (as tools/ue_display_space.py walks them)."""
    library = unreal.MaterialEditingLibrary
    seen = []
    pending = [library.get_material_property_input_node(material, output) for output in OUTPUTS]
    while pending:
        node = pending.pop()
        if node is None or node in seen:
            continue
        seen.append(node)
        pending.extend(library.get_inputs_for_material_expression(material, node))
    return [node for node in seen if isinstance(node, unreal.MaterialExpressionCustom)]


def main():
    old, new = FIXED, TEMPORAL
    library = unreal.MaterialEditingLibrary
    changed = 0
    for path in unreal.EditorAssetLibrary.list_assets(ROOT, recursive=True, include_folder=False):
        asset = unreal.EditorAssetLibrary.load_asset(path)
        if not isinstance(asset, unreal.Material):
            continue
        touched = False
        for node in custom_nodes(asset):
            code = node.get_editor_property("code")
            if old in code and "Parameters.SvPosition" in code:
                node.set_editor_property("code", code.replace(old, new))
                touched = True
        if touched:
            library.recompile_material(asset)
            unreal.EditorAssetLibrary.save_loaded_asset(asset, False)
            changed += 1
            unreal.log(f"World dither: {path} follows the temporal jitter")
    unreal.log(f"World dither: {changed} material(s) changed")


main()
