"""Prints the expression graph that feeds a material's outputs (read only).

Answers "what does this material compute for its opacity / colour" without opening the editor:
for each output it walks the connected expressions depth first and prints each node's class,
the parameters worth knowing (names, constants, texture, coordinate index, vertex colour) and
its inputs. Run through the editor's Python commandlet; it changes nothing:

    UnrealEditor-Cmd SaUnreal.uproject -run=pythonscript "-script=<repo>/tools/ue_material_report.py -SaMaterial=/Game/SaMaterials/Water/M_GtaWater" -unattended -nosplash -nullrhi

-SaMaterial= takes several paths separated by commas (a material parameter collection lists its
parameters); -SaReport=<file> also writes the text there.
"""
import sys
import unreal

lib = unreal.MaterialEditingLibrary
OUTPUTS = [
    ("Opacity", unreal.MaterialProperty.MP_OPACITY),
    ("OpacityMask", unreal.MaterialProperty.MP_OPACITY_MASK),
    ("Emissive", unreal.MaterialProperty.MP_EMISSIVE_COLOR),
    ("BaseColor", unreal.MaterialProperty.MP_BASE_COLOR),
]
PROPERTIES = ["parameter_name", "r", "constant", "default_value", "coordinate_index", "texture",
              "sampler_type", "const_a", "const_b", "const_default_value", "data_index", "input_name", "function", "code", "output_type"]


def argument(name, default=""):
    for arg in sys.argv[1:]:
        for part in arg.split():
            if part.startswith(f"-{name}="):
                return part.split("=", 1)[1]
    return default


def describe(node):
    text = node.get_class().get_name()
    for prop in PROPERTIES:
        try:
            value = node.get_editor_property(prop)
        except Exception:
            continue
        if value is None or value == "":
            continue
        if isinstance(value, unreal.Object):
            value = value.get_path_name()
        text += f" {prop}={value}"
    return text


def walk(material, node, depth, seen, lines):
    if node is None:
        return
    key = node.get_path_name()
    if key in seen:
        lines.append("  " * depth + f"(again) {node.get_class().get_name()}")
        return
    seen.add(key)
    lines.append("  " * depth + describe(node))
    names = list(lib.get_material_expression_input_names(node))
    inputs = list(lib.get_inputs_for_material_expression(material, node))
    for name, child in zip(names, inputs):
        if child is not None:
            lines.append("  " * (depth + 1) + f"[{name}]")
            walk(material, child, depth + 2, seen, lines)


def main():
    lines = []
    for path in argument("SaMaterial").split(","):
        material = unreal.EditorAssetLibrary.load_asset(path)
        if material is None:
            lines.append(f"{path}: missing")
            continue
        if isinstance(material, unreal.MaterialParameterCollection):
            lines.append(f"{material.get_path_name()}: parameter collection")
            for kind in ("scalar_parameters", "vector_parameters"):
                for parameter in material.get_editor_property(kind):
                    lines.append(f"  {parameter.get_editor_property('parameter_name')} = "
                                 f"{parameter.get_editor_property('default_value')}")
            continue
        parent = material
        while isinstance(parent, unreal.MaterialInstance):
            lines.append(f"{parent.get_path_name()}: instance of {parent.get_editor_property('parent').get_path_name()}")
            parent = parent.get_editor_property("parent")
        lines.append(f"{parent.get_path_name()}: blend {parent.get_editor_property('blend_mode')}, "
                     f"two sided {parent.get_editor_property('two_sided')}")
        for name in sorted(dir(parent)):
            if any(k in name for k in ("transluc", "alpha", "blend", "dither", "coverage", "depth", "responsive",
                                       "fog", "pass", "shading_model", "opacity")):
                try:
                    value = parent.get_editor_property(name)
                except Exception:
                    continue
                if callable(value):
                    continue
                lines.append(f"  {name} = {value}")
        for label, prop in OUTPUTS:
            node = lib.get_material_property_input_node(parent, prop)
            lines.append(f" {label}:")
            walk(parent, node, 2, set(), lines)
    text = "\n".join(lines)
    for line in lines:
        unreal.log(f"ue_material_report: {line}")
    report = argument("SaReport")
    if report:
        with open(report, "w", encoding="utf-8") as file:
            file.write(text + "\n")


main()
