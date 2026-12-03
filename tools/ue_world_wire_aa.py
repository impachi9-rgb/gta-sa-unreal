"""Phone-wire anti-aliasing for the world's wire cards (docs/adr/0203-wire-aa.ru.md).

SA draws power and phone wires as cards 1.5-2 m wide (CE_wires, w_townwires_01) whose texture
holds the wire as a line one to four texels thick in a clear field (telewireslong 256x32,
telewires_law 32x32). The models are draw-last (alpha test 100, CVisibilityPlugins::RenderEntity
0x732C1A) or in the opaque lists (test 140, CRenderer::RenderEverythingBarRoads 0x553AA0), so
tools/ue_world_blend_modes.py gives their instances M_GtaWorld_AlphaTest or
M_GtaWorld_AlphaTestOpaque. Under that mask a wire farther than a texel per pixel is sampled at
one point per pixel: the line falls between pixel centres and the averaged mip levels fall under
the reference, so the wire breaks into dashes, and a temporal method rejects what is left.

Emil Persson's phone-wire AA (Humus, 2013) widens a wire to at least a pixel and scales its
opacity by its true width over the widened width. These wires are wide already: the thinness is in
the texture, so the same idea is applied in texture space. M_GtaWorld_Wire, a copy of the blended
world material M_GtaWorld_Alpha, samples the texture on a grid over the pixel's whole footprint
(about one tap per texel, 2 to 8 a side), tests each tap as the executable tests its pixel
(alpha >= reference) and blends the pixel by the mean: a pixel the wire crosses is drawn at the
share of it the wire covers, so the wire stays a continuous line one pixel wide at an opacity of
its true width, the same in every frame and every jitter. Beyond 8 texels per pixel a tap covers
several texels and samples a mip level whose average is the coverage; such taps are taken
untested. The pixels whose mean passes the reference write depth and velocity ("Output Depth and
Velocity", opacity mask clip value 100/255): the opaque core keeps depth as under the mask.

MPC_GtaWireAA.WireAA chooses at run time: 1 (default) the averaging above, 0 the executable's
pixel (the texel at the pixel's centre, blended where it passes the test). The host sets it from
-SaWireAAExe, which the graphics setting "Thin wires" Original gives (SaBootstrapWireAA.cpp).

Which instances: those whose BaseColorTexture is named in references/wire-textures.json, written
by tools/wire_textures.py from the content's own textures (thin open strokes that cross the card;
no names by hand), and whose parent is one of the alpha-tested world parents. Each keeps its old
parent in the metadata tag SaWireOriginalParent and gets SaWireReference = its old parent's
reference (100 or 140 / 255).

Run in the main checkout (it changes Content/), after the other world material scripts (it copies
M_GtaWorld_Alpha as they left it), then cook:

    python tools/wire_textures.py --content "%SA_CONTENT_ROOT%" --out references/wire-textures.json
    tools\\run_content_scripts.ps1 ue_world_wire_aa.py
    tools\\run_content_scripts.ps1 "ue_world_wire_aa.py -SaWireAA=off"

-SaWireAA=on (default) builds the material and reparents; -SaWireAA=off puts every instance back
on its old parent and deletes M_GtaWorld_Wire and MPC_GtaWireAA (the content before this script);
off then on rebuilds the copy after M_GtaWorld_Alpha changed. --dry-run reports, saves nothing.
Assets it writes: /Game/SaMaterials/World/M_GtaWorld_Wire, /Game/SaMaterials/MPC_GtaWireAA and
the matched instances under /Game/WorldProbe and /Game/CoordinateProbe; references/wire-aa.json.
"""
import json
import sys
from pathlib import Path

import unreal

ROOT = "/Game/SaMaterials/World"
SOURCE = f"{ROOT}/M_GtaWorld_Alpha"
WIRE = f"{ROOT}/M_GtaWorld_Wire"
COLLECTION_ROOT = "/Game/SaMaterials"
COLLECTION_NAME = "MPC_GtaWireAA"
COLLECTION = f"{COLLECTION_ROOT}/{COLLECTION_NAME}"
MODE_PARAMETER = "WireAA"
REFERENCE_PARAMETER = "SaWireReference"
TEXTURE_PARAMETER = "BaseColorTexture"
ORIGINAL_TAG = "SaWireOriginalParent"
CONTENT_ROOTS = ["/Game/WorldProbe", "/Game/CoordinateProbe"]
DRAW_LAST_REFERENCE = 100.0 / 255.0
TESTED_PARENTS = {
    f"{ROOT}/M_GtaWorld_AlphaTest": DRAW_LAST_REFERENCE,  # draw-last models
    f"{ROOT}/M_GtaWorld_AlphaTestOpaque": 140.0 / 255.0,  # the opaque lists outside interiors
}
MARKER = "// SaWireAA"
# HLSL 2021 (the ray tracing hit shaders compile it too, tools/ue_material_hlsl2021.py): scalar
# conditions only. DDX/DDY are 0 outside pixel shaders (Common.ush): one footprint-free tap.
WIRE_SHADER = MARKER + """ (tools/ue_world_wire_aa.py, ADR 0203)
float2 Size;
Tex.GetDimensions(Size.x, Size.y);
float2 Dx = DDX(UV);
float2 Dy = DDY(UV);
float4 Centre = Tex.SampleGrad(TexSampler, UV, Dx, Dy);
if (Mode < 0.5)
{
    // The executable: the texel at the pixel's centre, blended where it passes the test.
    return float4(Centre.rgb, Centre.a >= Reference ? Centre.a : 0.0);
}
// The pixel's footprint in texels; about one tap per texel across it, 2 to 8 a side.
float Footprint = max(length(Dx * Size), length(Dy * Size));
float Side = clamp(ceil(Footprint), 2.0, 8.0);
// Beyond 8 texels a tap covers several: its mip level averages the line and that average is the
// coverage, so it is taken untested (the test would drop it: the dashes this replaces).
float Untested = saturate(Footprint / Side - 1.0);
float4 Sum = 0.0;
[loop] for (float J = 0.5; J < Side; J += 1.0)
{
    [loop] for (float I = 0.5; I < Side; I += 1.0)
    {
        float2 At = UV + (I / Side - 0.5) * Dx + (J / Side - 0.5) * Dy;
        float4 Tap = Tex.SampleGrad(TexSampler, At, Dx / Side, Dy / Side);
        float Alpha = lerp(Tap.a >= Reference ? Tap.a : 0.0, Tap.a, Untested);
        Sum += float4(Tap.rgb * Alpha, Alpha);
    }
}
Sum /= Side * Side;
return float4(Sum.a > 0.0 ? Sum.rgb / Sum.a : Centre.rgb, Sum.a);
"""


def lib():
    return unreal.MaterialEditingLibrary


def argument(name, default):
    for item in sys.argv[1:]:
        for part in item.split():
            if part.startswith(f"-{name}="):
                return part.split("=", 1)[1]
    return default


def flag(name):
    return any(name in item.split() for item in sys.argv[1:])


def path_of(asset):
    return asset.get_path_name().split(".")[0] if asset is not None else None


def expressions(material):
    """Every expression feeding the material's colour, opacity and opacity mask."""
    found = []
    pending = [lib().get_material_property_input_node(material, prop)
               for prop in (unreal.MaterialProperty.MP_EMISSIVE_COLOR, unreal.MaterialProperty.MP_OPACITY,
                            unreal.MaterialProperty.MP_OPACITY_MASK)]
    while pending:
        node = pending.pop()
        if node is None or any(node == seen for seen in found):
            continue
        found.append(node)
        pending.extend(lib().get_inputs_for_material_expression(material, node))
    return found


def input_names(node):
    return [str(name) for name in lib().get_material_expression_input_names(node)]


def world_shader(material):
    """The world shader node (tools/ue_world_import.py WORLD_SHADER) and the node feeding its Tex."""
    for node in expressions(material):
        if isinstance(node, unreal.MaterialExpressionCustom):
            names = input_names(node)
            if "Tex" in names and "Colour" in names:
                inputs = lib().get_inputs_for_material_expression(material, node)
                return node, inputs[names.index("Tex")]
    raise RuntimeError(f"{path_of(material)} has no world shader node with a Tex input")


def ensure_collection(dry_run):
    if unreal.EditorAssetLibrary.does_asset_exist(COLLECTION):
        return unreal.EditorAssetLibrary.load_asset(COLLECTION)
    if dry_run:
        return None
    collection = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        COLLECTION_NAME, COLLECTION_ROOT, unreal.MaterialParameterCollection,
        unreal.MaterialParameterCollectionFactoryNew())
    mode = unreal.CollectionScalarParameter()
    mode.set_editor_property("parameter_name", MODE_PARAMETER)
    mode.set_editor_property("default_value", 1.0)
    collection.set_editor_property("scalar_parameters", [mode])
    unreal.EditorAssetLibrary.save_loaded_asset(collection, False)
    return collection


def ensure_wire_parent(dry_run):
    """M_GtaWorld_Wire: M_GtaWorld_Alpha whose world shader reads the footprint mean."""
    library = unreal.EditorAssetLibrary
    if library.does_asset_exist(WIRE):
        material = library.load_asset(WIRE)
        _shader, feeding = world_shader(material)
        if not (isinstance(feeding, unreal.MaterialExpressionCustom) and
                feeding.get_editor_property("code").startswith(MARKER)):
            raise RuntimeError(f"{WIRE} exists without the wire node; run -SaWireAA=off first")
        if feeding.get_editor_property("code") != WIRE_SHADER and not dry_run:
            feeding.set_editor_property("code", WIRE_SHADER)
            lib().recompile_material(material)
            library.save_loaded_asset(material, False)
            unreal.log("Wire AA: updated the wire node of M_GtaWorld_Wire.")
        return material
    if dry_run:
        unreal.log(f"Wire AA (dry run): would copy {SOURCE} to {WIRE}.")
        return None
    collection = ensure_collection(dry_run)
    material = library.duplicate_asset(SOURCE, WIRE)
    shader, sample = world_shader(material)
    if not isinstance(sample, unreal.MaterialExpressionTextureSampleParameter2D):
        raise RuntimeError(f"The Tex input of {SOURCE}'s world shader is not the {TEXTURE_PARAMETER} sample")
    default_texture = sample.get_editor_property("texture")
    position = (sample.get_editor_property("material_expression_editor_x"),
                sample.get_editor_property("material_expression_editor_y"))
    lib().delete_material_expression(material, sample)
    texture = lib().create_material_expression(material, unreal.MaterialExpressionTextureObjectParameter,
                                               position[0] - 300, position[1])
    texture.set_editor_property("parameter_name", TEXTURE_PARAMETER)
    texture.set_editor_property("texture", default_texture)
    uv = lib().create_material_expression(material, unreal.MaterialExpressionTextureCoordinate,
                                          position[0] - 300, position[1] + 150)
    reference = lib().create_material_expression(material, unreal.MaterialExpressionScalarParameter,
                                                 position[0] - 300, position[1] + 250)
    reference.set_editor_property("parameter_name", REFERENCE_PARAMETER)
    reference.set_editor_property("default_value", DRAW_LAST_REFERENCE)
    mode = lib().create_material_expression(material, unreal.MaterialExpressionCollectionParameter,
                                            position[0] - 300, position[1] + 350)
    mode.set_editor_property("collection", collection)
    mode.set_editor_property("parameter_name", MODE_PARAMETER)
    wire = lib().create_material_expression(material, unreal.MaterialExpressionCustom, position[0], position[1])
    wire.set_editor_property("code", WIRE_SHADER)
    wire.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT4)
    inputs = []
    for input_name in ("Tex", "UV", "Reference", "Mode"):
        item = unreal.CustomInput()
        item.set_editor_property("input_name", input_name)
        inputs.append(item)
    wire.set_editor_property("inputs", inputs)
    for source, target in ((texture, "Tex"), (uv, "UV"), (reference, "Reference"), (mode, "Mode")):
        if not lib().connect_material_expressions(source, "", wire, target):
            raise RuntimeError(f"Could not connect the wire node's {target}")
    if not lib().connect_material_expressions(wire, "", shader, "Tex"):
        raise RuntimeError("Could not connect the wire node to the world shader")
    # The opaque core (mean >= the draw-last reference) writes depth and velocity.
    material.set_editor_property("output_translucent_velocity", True)
    material.set_editor_property("opacity_mask_clip_value", DRAW_LAST_REFERENCE)
    lib().recompile_material(material)
    library.save_loaded_asset(material, False)
    unreal.log(f"Wire AA: made {WIRE} from {SOURCE}.")
    return material


def wire_names(project):
    listing = project / "references/wire-textures.json"
    if not listing.is_file():
        raise RuntimeError(f"{listing} is missing: run tools/wire_textures.py --out references/wire-textures.json")
    return {name.lower() for name in json.loads(listing.read_text(encoding="utf-8"))["names"]}


def wire_instances(registry, names):
    """Material instances that reference a texture with one of the names (asset registry only)."""
    search = unreal.ARFilter(class_paths=[unreal.TopLevelAssetPath("/Script/Engine", "Texture2D")],
                             package_paths=CONTENT_ROOTS, recursive_paths=True)
    textures = [data for data in registry.get_assets(search) if str(data.asset_name).lower() in names]
    packages = set()
    options = unreal.AssetRegistryDependencyOptions()
    for data in textures:
        packages.update(str(name) for name in registry.get_referencers(data.package_name, options))
    instances = []
    for package in sorted(packages):
        for data in registry.get_assets_by_package_name(package):
            asset = data.get_asset()
            if isinstance(asset, unreal.MaterialInstanceConstant):
                instances.append(asset)
    return len(textures), instances


def reparent(instance, parent, original, reference):
    lib().set_material_instance_parent(instance, parent)
    overrides = instance.get_editor_property("base_property_overrides")
    overrides.set_editor_property("override_blend_mode", False)
    overrides.set_editor_property("override_opacity_mask_clip_value", False)
    instance.set_editor_property("base_property_overrides", overrides)
    library = unreal.EditorAssetLibrary
    if original is None:
        library.remove_metadata_tag(instance, ORIGINAL_TAG)
    else:
        library.set_metadata_tag(instance, ORIGINAL_TAG, original)
        lib().set_material_instance_scalar_parameter_value(instance, REFERENCE_PARAMETER, reference)
    lib().update_material_instance(instance)
    library.save_loaded_asset(instance, False)


def turn_on(registry, project, dry_run):
    names = wire_names(project)
    wire = ensure_wire_parent(dry_run)
    texture_count, instances = wire_instances(registry, names)
    changed, kept, other = [], [], []
    for instance in instances:
        texture = lib().get_material_instance_texture_parameter_value(instance, TEXTURE_PARAMETER)
        if texture is None or texture.get_name().lower() not in names:
            continue
        parent = path_of(instance.get_editor_property("parent"))
        if parent == WIRE:
            kept.append(path_of(instance))
            continue
        if parent not in TESTED_PARENTS:
            other.append(f"{path_of(instance)} ({parent})")
            continue
        changed.append(path_of(instance))
        if not dry_run:
            reparent(instance, wire, parent, TESTED_PARENTS[parent])
    for line in other[:20]:
        unreal.log(f"Wire AA: left alone, not alpha-tested: {line}")
    return {"mode": "on", "names": sorted(names), "textures": texture_count, "reparented": changed,
            "already": len(kept), "left_alone": other}


def turn_off(registry, dry_run):
    library = unreal.EditorAssetLibrary
    restored = []
    if library.does_asset_exist(WIRE):
        options = unreal.AssetRegistryDependencyOptions()
        wire_package = WIRE
        for package in registry.get_referencers(wire_package, options):
            for data in registry.get_assets_by_package_name(package):
                instance = data.get_asset()
                if not isinstance(instance, unreal.MaterialInstanceConstant):
                    continue
                if path_of(instance.get_editor_property("parent")) != WIRE:
                    continue
                original = library.get_metadata_tag(instance, ORIGINAL_TAG) or f"{ROOT}/M_GtaWorld_AlphaTest"
                restored.append(path_of(instance))
                if not dry_run:
                    reparent(instance, library.load_asset(original), None, 0.0)
        if not dry_run:
            unreal.SystemLibrary.collect_garbage()
            if not library.delete_asset(WIRE):
                raise RuntimeError(f"Could not delete {WIRE}; something still references it")
    if library.does_asset_exist(COLLECTION) and not dry_run:
        library.delete_asset(COLLECTION)
    return {"mode": "off", "restored": restored}


def main():
    mode = argument("SaWireAA", "on")
    if mode not in ("on", "off"):
        raise RuntimeError(f"Unknown -SaWireAA={mode}; expected on or off")
    dry_run = flag("--dry-run")
    project = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    registry.search_all_assets(True)
    result = turn_on(registry, project, dry_run) if mode == "on" else turn_off(registry, dry_run)
    result["dry_run"] = dry_run
    count = len(result.get("reparented", result.get("restored", [])))
    unreal.log(f"Wire AA ({mode}{', dry run' if dry_run else ''}): {count} material instances "
               f"{'reparented' if mode == 'on' else 'restored'}.")
    if not dry_run:
        (project / "references/wire-aa.json").write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
