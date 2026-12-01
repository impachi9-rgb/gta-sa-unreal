"""Makes the particle materials the FX host draws with (Source/SaUnreal/Private/SaBootstrapFx.cpp).

FxManager_c::Render draws the particles with RenderWare's immediate mode: texture times the
vertex colour (already scaled by the day and night brightness), fogged, no lighting. The world's
translucent materials add the building pipeline's ambient term (CTimeCycle ambient) to the
prelight; these copies leave it out and are otherwise the same shader (texture and colour in the
game's bytes, linear table fog, the far clip):

    /Game/SaMaterials/Fx/M_GtaFx_Alpha     from M_GtaWorld_Alpha    (source alpha, inverse source alpha)
    /Game/SaMaterials/Fx/M_GtaFx_Additive  from M_GtaWorld_Additive (source alpha, one)

The world materials made by the current importer multiply the ambient by a scalar parameter SaLit
(`Prelit.rgb = saturate(Prelit.rgb + Ambient.rgb * Lit);`, tools/ue_world_unlit.py); main's
copies were made before that parameter existed, so the copy drops the shader node's Lit input and
the SaLit expression with the ambient, and the graph is the same either way.

The host falls back to the world materials when these are missing and logs it. Run through the
editor's Python commandlet in the main checkout (it changes Content/); it is idempotent:
    UnrealEditor-Cmd SaUnreal.uproject -run=pythonscript -script=tools/ue_fx_materials.py -unattended -nosplash -nullrhi
"""
import unreal

PAIRS = [
    ("/Game/SaMaterials/World/M_GtaWorld_Alpha", "/Game/SaMaterials/Fx/M_GtaFx_Alpha"),
    ("/Game/SaMaterials/World/M_GtaWorld_Additive", "/Game/SaMaterials/Fx/M_GtaFx_Additive"),
]
AMBIENT = "Prelit.rgb = saturate(Prelit.rgb + Ambient.rgb);"
AMBIENT_LIT = "Prelit.rgb = saturate(Prelit.rgb + Ambient.rgb * Lit);"
NO_AMBIENT = "Prelit.rgb = saturate(Prelit.rgb);"
OUTPUTS = [unreal.MaterialProperty.MP_EMISSIVE_COLOR, unreal.MaterialProperty.MP_OPACITY,
           unreal.MaterialProperty.MP_OPACITY_MASK]


def custom_nodes(material):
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


def drop_lit_input(material, node):
    """Removes the shader node's Lit input and deletes the SaLit expression that fed it."""
    library = unreal.MaterialEditingLibrary
    names = [str(name) for name in library.get_material_expression_input_names(node)]
    sources = list(library.get_inputs_for_material_expression(material, node))
    source = sources[names.index("Lit")] if "Lit" in names else None
    node.set_editor_property("inputs", [item for item in node.get_editor_property("inputs")
                                        if str(item.get_editor_property("input_name")) != "Lit"])
    if isinstance(source, unreal.MaterialExpressionScalarParameter):
        library.delete_material_expression(material, source)


def main():
    for source, target in PAIRS:
        if unreal.EditorAssetLibrary.does_asset_exist(target):
            material = unreal.EditorAssetLibrary.load_asset(target)
        else:
            material = unreal.EditorAssetLibrary.duplicate_asset(source, target)
        if material is None:
            raise RuntimeError(f"Could not make {target} from {source}")
        changed = 0
        found = 0
        for node in custom_nodes(material):
            code = str(node.get_editor_property("code"))
            if AMBIENT_LIT in code:
                node.set_editor_property("code", code.replace(AMBIENT_LIT, NO_AMBIENT))
                drop_lit_input(material, node)
                changed += 1
            elif AMBIENT in code:
                node.set_editor_property("code", code.replace(AMBIENT, NO_AMBIENT))
                changed += 1
            if NO_AMBIENT in code or AMBIENT in code or AMBIENT_LIT in code:
                found += 1
        if not found:
            raise RuntimeError(f"{target}: the world shader's ambient line was not found")
        if changed:
            unreal.MaterialEditingLibrary.recompile_material(material)
        unreal.EditorAssetLibrary.save_loaded_asset(material, False)
        unreal.log(f"{target}: ambient removed from {changed} node(s)")


main()
