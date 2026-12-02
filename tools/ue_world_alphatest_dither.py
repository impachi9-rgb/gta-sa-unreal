"""Makes the alpha-tested world parents dither the LOD fade in their clip (docs/adr/0162-lod-fade-dither-temporal.ru.md).

M_GtaWorld_AlphaTest and M_GtaWorld_AlphaTestOpaque (tools/ue_world_blend_modes.py) are masked
copies of M_GtaWorld_Alpha: their far-clip node returns the fade, which multiplies the alpha the mask
tests against 100/255 or 140/255 (the executable's references). A fading fence or tree under that
test loses its coverage and vanishes below a fade of 0.4-0.55 instead of fading, so the host fades
such models alpha-blended even where the fade dithers (FSaWorldStreamer::ModelDithersFade).

This script dithers the clip instead of the tested alpha: the far-clip node of each alpha-tested
parent takes M_GtaWorld's dither (FAR_CLIP_DITHER_SHADER of tools/ue_world_import.py, the noise
moving with the temporal jitter) and returns 1 or 0, so the mask tests alpha >= reference exactly as
before and a dithered share of the pixels is dropped as the fade falls. At fade 1 the dither keeps
every pixel (the noise is below 1), so a model that is not fading, and every model while the fade
blends (the blended set draws M_GtaWorld_Alpha instead, FSaWorldStreamer::FadeMaterial), draws as
before. A scalar parameter SaFadeDithers = 1 multiplies the fade into the node (no change to the
value) and tells the host the parent dithers its clip (FSaWorldStreamer::BaseDithersClip): content
without this script keeps fading those models blended.

The lit copies of tools/ue_lit_materials.py (<parent>_Lit, <parent>_Lit_TwoSided) get the same
change when they exist; a later run of that script copies the changed parents. Idempotent.

Run in the main checkout (it changes Content/), then cook:

    tools\\run_content_scripts.ps1 ue_world_alphatest_dither.py
    tools\\run_content_scripts.ps1 "ue_world_alphatest_dither.py --dry-run"
    tools\\run_content_scripts.ps1 "ue_world_alphatest_dither.py --remove"

Script arguments (after the script name):
    --dry-run   report what would change, save nothing
    --remove    back to the tested faded alpha (the host then fades these models blended again)
"""
import sys

import unreal

ROOT = "/Game/SaMaterials/World"
PARENTS = ("M_GtaWorld_AlphaTest", "M_GtaWorld_AlphaTestOpaque")
SUFFIXES = ("", "_Lit", "_Lit_TwoSided")
MARKER = "SaFadeDithers"
# The two far-clip lines of tools/ue_world_import.py (blended and dithered), kept here as text so
# that this script runs without importing the import script.
FAR_CLIP_SHADER = "return Depth <= FarClip ? Fade : 0.0;"
FAR_CLIP_DITHER_SHADER = """
float2 P = Parameters.SvPosition.xy + View.TemporalAAParams.x * float2(47.0, 17.0);
float Noise = frac(52.9829189 * frac(dot(P, float2(0.06711056, 0.00583715))));
return Depth <= FarClip && Fade > Noise ? 1.0 : 0.0;
"""
MP = unreal.MaterialProperty


def lib():
    return unreal.MaterialEditingLibrary


def subgraph(material, prop):
    """Every expression feeding a material property (as tools/ue_lit_materials.py walks them)."""
    seen = []
    pending = [lib().get_material_property_input_node(material, prop)]
    while pending:
        node = pending.pop()
        if node is None or node in seen:
            continue
        seen.append(node)
        pending.extend(lib().get_inputs_for_material_expression(material, node))
    return seen


def clip_nodes(material):
    """(custom node, its input names, the nodes feeding them) of the far-clip nodes under the opacity."""
    found = []
    for prop in (MP.MP_OPACITY_MASK, MP.MP_OPACITY):
        for node in subgraph(material, prop):
            if not isinstance(node, unreal.MaterialExpressionCustom) or any(entry[0] is node for entry in found):
                continue
            names = [str(item.get_editor_property("input_name")) for item in node.get_editor_property("inputs")]
            if "Fade" in names and "FarClip" in names:
                found.append((node, names, lib().get_inputs_for_material_expression(material, node)))
    return found


def find_marker(material):
    for expression in material_expressions(material):
        if (isinstance(expression, unreal.MaterialExpressionScalarParameter) and
                str(expression.get_editor_property("parameter_name")) == MARKER):
            return expression
    return None


def material_expressions(material):
    seen = []
    for prop in (MP.MP_OPACITY_MASK, MP.MP_OPACITY):
        for node in subgraph(material, prop):
            if node not in seen:
                seen.append(node)
    return seen


def dither(material, path, dry):
    clips = clip_nodes(material)
    if not clips:
        return f"{path}: no far-clip node under the opacity (made by an older ue_world_blend_modes.py?), skipped"
    marker = find_marker(material)
    changes = []
    for node, names, sources in clips:
        code = node.get_editor_property("code").strip()
        if code == FAR_CLIP_SHADER:
            changes.append("dithered clip")
            if not dry:
                node.set_editor_property("code", FAR_CLIP_DITHER_SHADER)
        elif "Fade > Noise" not in code:
            return f"{path}: unknown far-clip code {code!r}, skipped"
        if marker is None:
            index = names.index("Fade")
            fade = sources[index] if index < len(sources) else None
            if fade is None:
                return f"{path}: the far-clip node has no Fade input, skipped"
            changes.append(f"{MARKER} = 1")
            if not dry:
                x = node.get_editor_property("material_expression_editor_x")
                y = node.get_editor_property("material_expression_editor_y")
                marker = lib().create_material_expression(material, unreal.MaterialExpressionScalarParameter, x - 450, y + 300)
                marker.set_editor_property("parameter_name", MARKER)
                marker.set_editor_property("default_value", 1.0)
                product = lib().create_material_expression(material, unreal.MaterialExpressionMultiply, x - 250, y + 250)
                if not (lib().connect_material_expressions(fade, "", product, "A") and
                        lib().connect_material_expressions(marker, "", product, "B") and
                        lib().connect_material_expressions(product, "", node, "Fade")):
                    raise RuntimeError(f"{path}: could not connect {MARKER}")
    if not changes:
        return f"{path}: already dithers its clip"
    if not dry:
        lib().recompile_material(material)
        unreal.EditorAssetLibrary.save_loaded_asset(material, False)
    return f"{path}: {', '.join(changes)}{' (dry run)' if dry else ''}"


def remove(material, path, dry):
    clips = clip_nodes(material)
    changes = []
    for node, names, sources in clips:
        if "Fade > Noise" in node.get_editor_property("code"):
            changes.append("tested faded alpha")
            if not dry:
                node.set_editor_property("code", FAR_CLIP_SHADER)
        index = names.index("Fade")
        product = sources[index] if index < len(sources) else None
        if isinstance(product, unreal.MaterialExpressionMultiply):
            inputs = lib().get_inputs_for_material_expression(material, product)
            markers = [item for item in inputs if isinstance(item, unreal.MaterialExpressionScalarParameter) and
                       str(item.get_editor_property("parameter_name")) == MARKER]
            fades = [item for item in inputs if item is not None and item not in markers]
            if markers and fades:
                changes.append(f"no {MARKER}")
                if not dry:
                    if not lib().connect_material_expressions(fades[0], "", node, "Fade"):
                        raise RuntimeError(f"{path}: could not reconnect the fade")
                    lib().delete_material_expression(material, product)
                    lib().delete_material_expression(material, markers[0])
    if not changes:
        return f"{path}: tests the faded alpha already"
    if not dry:
        lib().recompile_material(material)
        unreal.EditorAssetLibrary.save_loaded_asset(material, False)
    return f"{path}: {', '.join(changes)}{' (dry run)' if dry else ''}"


def main():
    args = sys.argv[1:]
    dry = "--dry-run" in args
    undo = "--remove" in args
    changed = 0
    for parent in PARENTS:
        for suffix in SUFFIXES:
            path = f"{ROOT}/{parent}{suffix}"
            if not unreal.EditorAssetLibrary.does_asset_exist(path):
                if not suffix:
                    unreal.log_warning(f"Alpha-test dither: {path} is missing (tools/ue_world_blend_modes.py makes it)")
                continue
            material = unreal.EditorAssetLibrary.load_asset(path)
            line = (remove if undo else dither)(material, path, dry)
            changed += 0 if ("already" in line or "skipped" in line) else 1
            (unreal.log_warning if "skipped" in line else unreal.log)(f"Alpha-test dither: {line}")
    unreal.log(f"Alpha-test dither: {changed} material(s) {'would change' if dry else 'changed'}")


main()
