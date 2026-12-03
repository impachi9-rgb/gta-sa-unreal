"""Blend modes of SA alpha materials, applied to the imported world materials.

CVisibilityPlugins::RenderEntity (0x732C1A) draws a draw-last entity that is not fading
with alpha test reference 100 (outside, without noZBufferWrite) and z writes on;
CEntity rendering of additive models sets the destination blend to ONE, so their
colour times alpha is added. Translucent UE materials write no depth, so draw-last
alpha materials get a masked parent at the same reference; additive models get an additive
parent. SA blends the draw-last pixels that pass the test by their alpha; a masked material
cannot blend, so a passing pixel is opaque (the deviation of ADR 0032). The forward renderer's
alpha to coverage (a passing pixel covering about alpha of the MSAA samples) is gone with forward
(ADR 0159): the renderer is deferred only and the anti-aliasing smooths the cut-out edges. The
mask node still writes the reference plus alpha times the rest for a passing pixel (what
DiscardMaterialWithPixelCoverage mapped onto coverage); against the clip value that is exactly
the executable's test, alpha >= reference.

Alpha materials of the other models (not draw-last, not additive) are drawn by
CRenderer::RenderEverythingBarRoads (0x553AA0) in the opaque lists, which sets z writes on
(state 0xE) and, outside interiors (CGame::currArea 0xB72914 == 0), alpha test reference 140
(state 0x1E); CCustomBuildingDNPipeline::CustomPipeRenderCB (0x5D6480) turns blending on for a
material with alpha and RW's _rwD3D9RenderStateVertexAlpha (0x7FE0A0) turns the alpha test
(D3DRS_ALPHATESTENABLE 0xF) on together with the blend (0x1B). They get a second masked parent,
M_GtaWorld_AlphaTestOpaque, at 140/255 (bug 183: the lattice of the Watts towers,
wattspark1_LAe2, drawn translucent without depth, showed its far cone over the near one).
noZBufferWrite models keep the translucent parent.

tools/ue_world_import.py calls apply() for each model it imports. Run on its own (Python
commandlet, it changes Content/), the script reparents every imported world model of
Content/World/WorldRegistry.txt by the IDE flags in the root node of the model's converted glb
(SA_CONTENT_ROOT): the migration for a Content/ imported before a rule here changed. Bug 344: until
then it walked only the grove probe (references/grove-world.json), so the full map imported before
bug 183 kept the translucent parent and M_GtaWorld_AlphaTestOpaque was never made. It is
idempotent; afterwards rerun ue_world_alphatest_dither.py, ue_world_alpha_coverage_mips.py and
ue_lit_materials.py (tools/setup_content.ps1 orders them), then cook:

    tools\run_content_scripts.ps1 -OneEditor ue_world_blend_modes.py ue_world_alphatest_dither.py ...
"""
import hashlib
import json
import struct
import sys
from pathlib import Path

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from sa_paths import lookup as sa_lookup  # noqa: E402

ROOT = "/Game/SaMaterials/World"
ALPHA = f"{ROOT}/M_GtaWorld_Alpha"
ADDITIVE = f"{ROOT}/M_GtaWorld_Additive"
ALPHA_TEST = f"{ROOT}/M_GtaWorld_AlphaTest"
ALPHA_TEST_OPAQUE = f"{ROOT}/M_GtaWorld_AlphaTestOpaque"
ALPHA_REFERENCE = 100.0 / 255.0         # CVisibilityPlugins::RenderEntity, draw-last list
OPAQUE_ALPHA_REFERENCE = 140.0 / 255.0  # CRenderer::RenderEverythingBarRoads, outside interiors
PARENTS = (ALPHA, ADDITIVE, ALPHA_TEST, ALPHA_TEST_OPAQUE)
COVERAGE_SHADER = "return Alpha >= Reference ? Reference + Alpha * (1.0 - Reference) : 0.0;"


def ensure_tested(path, reference):
    """A masked copy of M_GtaWorld_Alpha that passes alpha >= reference."""
    lib = unreal.MaterialEditingLibrary
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        return
    tested = unreal.EditorAssetLibrary.duplicate_asset(ALPHA, path)
    tested.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    tested.set_editor_property("opacity_mask_clip_value", reference)
    # Deferred only (ADR 0159): alpha to coverage is a forward + MSAA feature (MaterialTemplate.ush,
    # MATERIALBLENDING_MASKED_USING_COVERAGE needs FORWARD_SHADING), so the mask is a plain alpha
    # test and the anti-aliasing smooths its edges. A parent made before keeps the flag, which the
    # deferred shaders compile out.
    tested.set_editor_property("use_alpha_to_coverage", False)
    amount = lib.get_material_property_input_node(tested, unreal.MaterialProperty.MP_OPACITY)
    coverage = lib.create_material_expression(tested, unreal.MaterialExpressionCustom, 100, 400)
    coverage.set_editor_property("code", COVERAGE_SHADER)
    coverage.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    inputs = []
    for input_name in ("Alpha", "Reference"):
        item = unreal.CustomInput()
        item.set_editor_property("input_name", input_name)
        inputs.append(item)
    coverage.set_editor_property("inputs", inputs)
    constant = lib.create_material_expression(tested, unreal.MaterialExpressionConstant, -50, 500)
    constant.set_editor_property("r", reference)
    if not (lib.connect_material_expressions(amount, "", coverage, "Alpha") and
            lib.connect_material_expressions(constant, "", coverage, "Reference")):
        raise RuntimeError("Could not connect the coverage mask")
    lib.connect_material_property(coverage, "", unreal.MaterialProperty.MP_OPACITY_MASK)
    lib.recompile_material(tested)
    unreal.EditorAssetLibrary.save_loaded_asset(tested, False)


def ensure_parents():
    lib = unreal.MaterialEditingLibrary
    alpha = unreal.EditorAssetLibrary.load_asset(ALPHA)
    opacity = lib.get_material_property_input_node(alpha, unreal.MaterialProperty.MP_OPACITY)
    # Masked overrides read the opacity mask: the same alpha times far clip and fade.
    if lib.get_material_property_input_node(alpha, unreal.MaterialProperty.MP_OPACITY_MASK) is None:
        lib.connect_material_property(opacity, "", unreal.MaterialProperty.MP_OPACITY_MASK)
        lib.recompile_material(alpha)
        unreal.EditorAssetLibrary.save_loaded_asset(alpha, False)
    if not unreal.EditorAssetLibrary.does_asset_exist(ADDITIVE):
        additive = unreal.EditorAssetLibrary.duplicate_asset(ALPHA, ADDITIVE)
        additive.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
        colour = lib.get_material_property_input_node(additive, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
        amount = lib.get_material_property_input_node(additive, unreal.MaterialProperty.MP_OPACITY)
        product = lib.create_material_expression(additive, unreal.MaterialExpressionMultiply, 100, 100)
        lib.connect_material_expressions(colour, "", product, "A")
        lib.connect_material_expressions(amount, "", product, "B")
        lib.connect_material_property(product, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
        lib.recompile_material(additive)
        unreal.EditorAssetLibrary.save_loaded_asset(additive, False)
    ensure_tested(ALPHA_TEST, ALPHA_REFERENCE)
    ensure_tested(ALPHA_TEST_OPAQUE, OPAQUE_ALPHA_REFERENCE)
    return (unreal.EditorAssetLibrary.load_asset(ADDITIVE), unreal.EditorAssetLibrary.load_asset(ALPHA_TEST),
            unreal.EditorAssetLibrary.load_asset(ALPHA_TEST_OPAQUE))


def apply(mesh_path, flags, additive_parent, tested_parent, opaque_tested_parent):
    """Sets the blend of the alpha material instances of one imported model."""
    mesh = unreal.EditorAssetLibrary.load_asset(mesh_path)
    changed = 0
    for slot in mesh.get_editor_property("static_materials"):
        instance = slot.get_editor_property("material_interface")
        if not isinstance(instance, unreal.MaterialInstanceConstant):
            continue
        parent = instance.get_editor_property("parent")
        current = parent.get_path_name().split(".")[0] if parent is not None else None
        if current not in PARENTS:
            continue
        if "additive" in flags:
            target = additive_parent
        elif "noZBufferWrite" in flags:
            continue
        elif "drawLast" in flags:
            target = tested_parent
        else:
            # The opaque lists: z writes on, alpha test 140 (bug 183).
            target = opaque_tested_parent
        if target.get_path_name().split(".")[0] != current:
            unreal.MaterialEditingLibrary.set_material_instance_parent(instance, target)
        elif current == ADDITIVE:
            continue
        if target is not additive_parent:
            # The alpha test follows the parent material's blend mode and clip value, not an override.
            overrides = instance.get_editor_property("base_property_overrides")
            overrides.set_editor_property("override_blend_mode", False)
            overrides.set_editor_property("override_opacity_mask_clip_value", False)
            instance.set_editor_property("base_property_overrides", overrides)
        unreal.MaterialEditingLibrary.update_material_instance(instance)
        unreal.EditorAssetLibrary.save_loaded_asset(instance, False)
        changed += 1
    return changed


def glb_flags(path):
    """The IDE flags of a converted model: its root node's extras (none when the flags are 0)."""
    with path.open("rb") as source:
        header = source.read(20)
        length = struct.unpack_from("<I", header, 12)[0]
        document = json.loads(source.read(length))
    for node in document.get("nodes", []):
        gtasa = (node.get("extras") or {}).get("gtasa") or {}
        if gtasa.get("role") == "root":
            return gtasa.get("flags", [])
    return []


def refresh_digests(project):
    """The import cache and the scene check asset digests: record the new ones."""
    def digest(path):
        with Path(path).open("rb") as source:
            return hashlib.file_digest(source, "sha256").hexdigest()
    for result_name in ("world-import-result.json", "full-world-import-result.json"):
        result_path = project / "references" / result_name
        if not result_path.exists():
            continue
        imported = json.loads(result_path.read_text(encoding="utf-8"))
        for asset in imported["assets"]:
            if not all((project / name).exists() for name in asset["files"]):
                continue  # an asset of an earlier import, gone from Content/
            asset["files"] = {name: digest(project / name) for name in asset["files"]}
            checkpoint = project / "references/world-import-cache" / (asset["cache_key"] + ".json")
            if checkpoint.exists():
                record = json.loads(checkpoint.read_text(encoding="utf-8"))
                record["files"] = asset["files"]
                checkpoint.write_text(json.dumps(record, indent=2) + "\n", encoding="utf-8")
        result_path.write_text(json.dumps(imported, indent=2) + "\n", encoding="utf-8")


def main():
    project = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
    content = Path(sa_lookup("SA_CONTENT_ROOT"))
    glbs = {p.stem.lower(): p for p in (content / "objects").rglob("*.glb")}
    additive, tested, opaque_tested = ensure_parents()
    changed = models = 0
    missing = []
    for line in (project / "Content/World/WorldRegistry.txt").read_text(encoding="utf-8").splitlines():
        fields = line.split("	")
        if len(fields) != 3:
            continue
        mesh = fields[1]
        name = mesh.split("/")[-1].split(".")[0].lower()
        glb = glbs.get(name)
        if glb is None:
            missing.append(name)
            continue
        if not unreal.EditorAssetLibrary.does_asset_exist(mesh.split(".")[0]):
            continue
        changed += apply(mesh, glb_flags(glb), additive, tested, opaque_tested)
        models += 1
    unreal.log(f"Blend modes: {models} world models, {changed} alpha material instances set")
    if missing:
        unreal.log_warning(f"Blend modes: no converted glb for {len(missing)} registry models, e.g. {', '.join(missing[:5])}")
    refresh_digests(project)
    (project / "references/world-blend-modes.json").write_text(
        json.dumps({"models": models, "material_instances_changed": changed}, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
