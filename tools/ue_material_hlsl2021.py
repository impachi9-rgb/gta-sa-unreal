"""Rewrites the materials' custom HLSL so it compiles as HLSL 2021 (bug 338, ADR 0180).

With r.RayTracing=True the cook also compiles each material's ray tracing hit shaders (the ray
tracing material CHS/AHS and the path tracer's, RayTracingMaterialHitShaders.usf and
PathTracingMaterialHitShader.usf). DXC builds those as HLSL 2021, where the conditional operator
and && / || short-circuit and take a scalar condition only: a vector condition is a compile error
("condition for short-circuiting ternary operator must be scalar, for non-scalar types use
'select'"). The raster shaders are still HLSL 2018 and accepted it, so the materials worked until
ray tracing was switched on; then every permutation of the material failed, the cook stored no
shader map and the game drew the default material (the black world of bug 338).

Engine/Shaders/Public/Platform.ush defines select(), and() and or() for every shader, so the
HLSL 2021 forms compile in both. They compute the same: a vector ?: in HLSL 2018 evaluates both
operands and picks per component, which is what select() does; and() of two comparisons is the
per-component && of HLSL 2018.

The custom nodes this changes (found by tools/material_compile_check.ps1, 2026-12-03):
  * the sRGB encode "X = X <= 0.0031308 ? X * 12.92 : 1.055 * pow(X, 1.0 / 2.4) - 0.055;" on a
    float3 (TexS, ColS: tools/ue_world_import.py, ue_ped_import.py; DayS: ue_world_day_colours.py;
    TexS, ColS, EnvS: ue_car_vertex_material.py; TexS: ue_ped_vertex_material.py), and the lit
    copies and FX / corona materials made from those parents;
  * "Inside *= (Stencil > 0.5 && Stencil < 1.5) ? 0.0 : 1.0;" of the ped shadow decals
    (tools/ue_ped_shadow_materials.py; Stencil is the capture's colour, a vector).
The generating scripts write the new forms themselves; this script converts content made before.

It walks every Material under the given content paths (default /Game/SaMaterials), rewrites the
matching lines of each Custom node, recompiles and saves the changed materials. Idempotent. Run in
the main checkout (it changes Content/), then prove it with the compile check:

    tools\\run_content_scripts.ps1 "ue_material_hlsl2021.py --dry-run"
    tools\\run_content_scripts.ps1 ue_material_hlsl2021.py
    tools\\material_compile_check.ps1

Script arguments (after the script name):
    --dry-run      report what would change, save nothing
    --audit        read only: a LogPython error line for each node still in the old form
    --path=/Game/X another content path to walk (repeatable; replaces the default)
"""
import re
import sys

import unreal

PATHS = ["/Game/SaMaterials"]
# "X = X <= 0.0031308 ? X * 12.92 : 1.055 * pow(X, 1.0 / 2.4) - 0.055;"
SRGB_ENCODE = re.compile(
    r"\b(\w+) = \1 <= 0\.0031308 \? \1 \* 12\.92 : 1\.055 \* pow\(\1, 1\.0 / 2\.4\) - 0\.055;")
SRGB_ENCODE_2021 = r"\1 = select(\1 <= 0.0031308, \1 * 12.92, 1.055 * pow(\1, 1.0 / 2.4) - 0.055);"
STENCIL = "Inside *= (Stencil > 0.5 && Stencil < 1.5) ? 0.0 : 1.0;"
STENCIL_2021 = "Inside *= select(and(Stencil > 0.5, Stencil < 1.5), 0.0, 1.0);"
MP = unreal.MaterialProperty
OUTPUTS = [getattr(MP, name) for name in (
    "MP_EMISSIVE_COLOR", "MP_BASE_COLOR", "MP_OPACITY", "MP_OPACITY_MASK", "MP_WORLD_POSITION_OFFSET",
    "MP_NORMAL", "MP_ROUGHNESS", "MP_METALLIC", "MP_SPECULAR", "MP_AMBIENT_OCCLUSION", "MP_REFRACTION",
    "MP_SUBSURFACE_COLOR", "MP_CUSTOM_DATA0", "MP_CUSTOM_DATA1", "MP_PIXEL_DEPTH_OFFSET",
    "MP_SHADING_MODEL", "MP_TANGENT", "MP_ANISOTROPY", "MP_DISPLACEMENT")
    if hasattr(MP, name)]


def lib():
    return unreal.MaterialEditingLibrary


def custom_nodes(material):
    """Every Custom node of the material: the whole list when the API gives it, else the nodes
    reachable from the material's outputs."""
    if hasattr(lib(), "get_material_expressions"):
        nodes = list(lib().get_material_expressions(material))
    else:
        nodes = []
    if not nodes:
        pending = [lib().get_material_property_input_node(material, output) for output in OUTPUTS]
        while pending:
            node = pending.pop()
            if node is None or node in nodes:
                continue
            nodes.append(node)
            pending.extend(lib().get_inputs_for_material_expression(material, node))
    return [node for node in nodes if isinstance(node, unreal.MaterialExpressionCustom)]


def rewritten(code):
    """(new code, number of lines changed)."""
    code, count = SRGB_ENCODE.subn(SRGB_ENCODE_2021, code)
    if STENCIL in code:
        count += code.count(STENCIL)
        code = code.replace(STENCIL, STENCIL_2021)
    return code, count


def materials(paths):
    for root in paths:
        for path in unreal.EditorAssetLibrary.list_assets(root, recursive=True, include_folder=False):
            data = unreal.EditorAssetLibrary.find_asset_data(path)
            if str(data.asset_class_path.asset_name) != "Material":
                continue
            yield path.split(".")[0], unreal.EditorAssetLibrary.load_asset(path)


def main(argv):
    dry = "--dry-run" in argv
    audit = "--audit" in argv
    paths = [arg.split("=", 1)[1] for arg in argv if arg.startswith("--path=")] or PATHS
    total = changed_materials = 0
    for path, material in materials(paths):
        changed = 0
        for node in custom_nodes(material):
            code = str(node.get_editor_property("code"))
            new, count = rewritten(code)
            if not count:
                continue
            changed += count
            if audit:
                unreal.log_error(f"HLSL 2021: {path}: {count} line(s) still in the HLSL 2018 form")
            elif not dry:
                node.set_editor_property("code", new)
        if not changed:
            continue
        total += changed
        changed_materials += 1
        if dry or audit:
            unreal.log(f"HLSL 2021: {path}: {changed} line(s) would change")
            continue
        lib().recompile_material(material)
        unreal.EditorAssetLibrary.save_loaded_asset(material, False)
        unreal.log(f"HLSL 2021: {path}: {changed} line(s) changed")
    mode = "audit" if audit else "dry run" if dry else "done"
    unreal.log(f"HLSL 2021 ({mode}): {total} line(s) in {changed_materials} material(s) under {', '.join(paths)}")


if __name__ == "__main__":
    main(sys.argv[1:])
