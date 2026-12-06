"""SLOD levels of the world's LOD chain: remeshed, baked shells of whole blocks (docs/notes/world-slod.ru.md).

The owner's decision (2026-12-05): SA's hand-made LOD models are not drawn any more. The world is
drawn by a chain generated from the HD models, as in GTA V:

    HD     the instances themselves (the streamer), original textures
    LOD    one merged mesh per 250 m cell from the instances' LOD 0 and their own materials
           (tools/ue_world_hlod.py, Content/World/Hlod; bug 188 stage B)
    SLOD1  one remeshed shell per 500 m cell with baked textures       (this script)
    SLOD2  one remeshed shell per 1000 m cell with baked textures      (this script)

The SLOD levels do not simplify SA's meshes: those have split vertices, tristrips and non-manifold
pieces, and an earlier simplification in Unreal broke geometry everywhere (ADR 0042, 0085). A
cell's instances are merged into one triangle soup (Geometry Script, from each mesh's LOD 0), the
soup is voxel-wrapped (ApplyMeshSolidify: fast winding number on a grid, open shells such as
terrain and single walls thickened first) into a closed surface, and only that clean surface is
simplified to a geometric tolerance and given an xatlas UV layout. The look is then baked from
the soup onto the shell, as the inputs of the world shader (tools/ue_world_import.py WORLD_SHADER)
and not as its result, so that the shell is lit, fogged and clipped like the HD world at every
hour:

    albedo  the mean colour of each material's texture (sRGB bytes, as TexS in the shader),
            stored linear so that M_GtaSlod's encode gives the bytes back. Not the texels themselves: Geometry Script's texture bake samples with
            clamped UVs (TImageBuilder::BilinearSampleUV, EImageTilingMethod::Clamp) and SA's
            textures tile (UVs far outside 0..1), so a MultiTexture bake smears the edge texels
            over whole walls. The texture's mean is sampled with wrapping
            (GeometryScript_TextureUtils, bWrap). A shell texel at SLOD distances (650 m and more)
            covers about a metre, so a texture's own detail is mostly below a pixel there anyway.
    day     the day prelight (vertex colour; a DynamicMesh holds it sRGB-encoded, the byte value
            the HD shader reads from VertexColor)
    night   the night prelight (UV1 = RG, UV2 = BA of the HD meshes, byte values)
    param   rgb: the material colour sRGB-encoded (BaseColorFactor, as ColS in the shader),
            a: SaLit (1 where the timecycle ambient is added, tools/ue_world_unlit.py)

All four maps are vertex colour bakes. They are written to sRGB textures with the values converted to sRGB
(MeshBakeFunctions.cpp, FTexture2DBuilder::ETextureType::Color), so sampling returns the values
put in. M_GtaSlod (made here) evaluates the world shader from them: the albedo is sRGB-encoded as
TexS, the other maps are used as they are. A shell is one mesh with one section: one draw per cell.

Alpha-tested parts (tree crowns, palm leaves, fences, grilles: triangles of an M_GtaWorld_AlphaTest*
material) are left out of the shells. The LOD cells draw them up to the SLOD reach; beyond it they
are not drawn (in Los Santos that is 650-800 m deep in the fog: the far clip is at most 800 m).
Two ways of keeping them were tried and dropped:
  - as their original masked geometry with their own materials in a second mesh per cell: one
    section per material came to 333 sections (draw calls) in one Ganton cell;
  - wrapped with the soup when their texture is dense (at least 35 % of texels kept by the alpha
    test) and large: SA's palms and trees are crossed cards, and the wrap made each crown a slab,
    a dark box around every palm (the first over-slod frame, docs/notes/world-slod.ru.md).
Distant trees need impostors (a baked card per tree model); not made here. Models
smaller than the level's min_radius (lamp posts, bins: 2 m at SLOD1, 4 m at SLOD2) are left out:
below a pixel at those distances, and the wrap would make blobs.

The instances are those of the LOD cells (ue_world_hlod.eligible_rows: HD, not interiors, not
object.dat objects, not blended), so a SLOD cell holds exactly what the LOD cells it covers hold
and the streamer can hide those cells when it draws the SLOD (sa::WorldSlod).

Writes /Game/World/Slod/SM_Slod_<level>_<x>_<y> (shell), SM_SlodLandmarks_<level>_<x>_<y> (tall models
as they are, see LANDMARK_HEIGHT),
T_Slod_<level>_<x>_<y>_{Albedo,Day,Night,Param}, MI_Slod_<level>_<x>_<y>, and
Content/World/Slod/SlodRegistry.txt (one row per cell, read by the host).

Needs the Geometry Scripting plugin (enabled for the editor in SaUnreal.uproject; with an older
checkout pass -EnablePlugins=GeometryScripting). No renderer: the bake runs on the CPU.

    UnrealEditor-Cmd SaUnreal.uproject -run=pythonscript "-script=tools/ue_world_slod.py -SaSlodRegion=1500,-2000,3000,-1000" -unattended -nosplash -nullrhi
    UnrealEditor-Cmd SaUnreal.uproject -run=pythonscript "-script=tools/ue_world_slod.py -SaWorldSlod=restore" -unattended -nosplash -nullrhi

Options (inside the -script string):
    -SaWorldSlod=generate|restore     build the SLOD cells (default) or delete /Game/World/Slod
    -SaSlodRegion=<x0,y0,x1,y1>|map   only cells that overlap this GTA box (metres); default the
                                      Grove Street - Ganton - Idlewood prototype 1500,-2000,3000,-1000;
                                      map is the whole map -3000,-3000,3000,3000
    -SaSlodLevels=1,2                 which levels
    -SaSlodCell=<x,y>                 one cell (with one level)
    -SaContent=<dir>                  the converted content (the IPLs)
    -SaSlodResume=1                   skip cells already built: a registry row whose shell mesh
                                      exists, or a cell listed in SlodEmpty.txt (nothing for a shell)
    -SaSlodMaxCells=<n>               stop after building n cells (0: no limit); the editor's memory
                                      grows with every model loaded, so a long run is split into
                                      several editor runs (tools/slod_generate_all.ps1)
    -SaSlodMinFreeGB=<gb>             stop before a cell when the content's drive has less free (5)
    -SaSlodLandmarkHeight=<m>         models at least this tall go into the cell's landmark mesh as
                                      they are, not into the shell, when also taller than
                                      wide (40; 0: none)
    -SaSlodRebuildLandmarks=1         with -SaSlodResume=1, build again the cells that hold a landmark
                                      but have no landmark mesh (cells built before landmarks)
    -SaSlodRebuildTrees=1             with -SaSlodResume=1, build again the cells not listed in
                                      SlodTrees.txt (built before trees were kept out of the shell,
                                      bug 351); every build lists its cell there
    -SaSlodRetryFailed=1              with -SaSlodResume=1, build again the cells in SlodFailed.txt
                                      (a cell whose build raised is listed there with the error, and
                                      the run goes on with the next cell)

The registry is rewritten after every cell, so a run that stops (a crash, a reboot, the limits
above) keeps the cells it finished; the log ends with "World SLOD: all cells done" or "World SLOD:
stopped (<reason>)".
"""
from collections import defaultdict
import math
import os
import shutil
from pathlib import Path
import sys
import time

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from sa_paths import lookup as sa_lookup  # noqa: E402
import ue_world_hlod  # noqa: E402
import ue_world_lods  # noqa: E402
from world_coordinates import gta_position_to_unreal  # noqa: E402
from world_ipl import ContentPaths, definitions, records  # noqa: E402

NEEDS_RENDERER = False
ROOT = "/Game/World/Slod"
MATERIAL = "/Game/SaMaterials/World/M_GtaSlod"
TAG = "SaWorldSlod"
DISTRICT = "1500,-2000,3000,-1000"
MAP = "-3000,-3000,3000,3000"
TREES_HEADER = "# level\tx\ty: cells built with trees kept out of the shell (bug 351)\n"
REGISTRY_HEADER = ("# level\tx\ty\tshell mesh\tcutout mesh\tgta box\tgta pivot\tinstances\tshell triangles\t"
                   "cutout triangles\tcutout sections\ttexture KB\tbuild seconds\n")
CUTOUT_PARENTS = ("M_GtaWorld_AlphaTest", "M_GtaWorld_AlphaTestOpaque")
SAMPLES = 32                # texture means from a SAMPLES x SAMPLES grid
WHITE = "/Engine/EngineResources/WhiteSquareTexture"  # the samplers' default in M_GtaSlod

# Per level: cell size (m), voxel (m), simplification tolerance (m), albedo and light map sizes,
# and the smallest model radius (m) in the shell.
LEVELS = {
    1: dict(cell=500.0, voxel=1.0, tolerance=0.5, albedo=1024, light=512, min_radius=2.0, trees=True),
    2: dict(cell=1000.0, voxel=2.5, tolerance=1.25, albedo=512, light=256, min_radius=4.0, trees=False),
}
# Bug 351: a tree's trunk is opaque and its crown alpha-tested, so the shell kept the trunk and
# dropped the crown, and with SA's LOD models gone nothing drew the crown beyond the LOD cells: bare
# trunks ("needles") on the horizon. A tree (the exe's tree or palm type, IDE flag 0x2000 or 0x4000,
# CAtomicModelInfo::GetIsAnyTree 0x4212C0; or a model whose materials are at least half
# alpha-tested, as veg_tree3 without the type) is never in the shell. SLOD1 merges it as it is
# (LOD 0, own materials, crown and trunk) into the cell's second mesh; SLOD2 (from 1300 m) leaves it
# out whole. A trunk without its crown is never drawn.
IDE_TREE_TYPES = 0x2000 | 0x4000
# Towers (the City Hall tower, the downtown towers) are seen from far over everything else, and a
# shell makes them a pale stepped block: the voxel steps show along their outline and the albedo is
# one mean colour per material, so their windows are gone. A model at least this tall (its bounding
# box, metres) and taller than it is wide is left out of the shell and merged as it is, from its LOD
# 0 with its own materials, into the cell's second mesh (the registry's "cutout mesh" column, drawn
# and faded with the shell). In the City Hall's 500 m cell that is LAcityhall2_LAn and
# LanOfficeBlok1; hillsides (hillpalos01_LAs: 246 x 57 x 214 m) stay in the shell.
# -SaSlodLandmarkHeight=<m> sets it, 0 puts every model in the shell.
LANDMARK_HEIGHT = 40.0
RESOLUTION = {256: "RESOLUTION256", 512: "RESOLUTION512", 1024: "RESOLUTION1024", 2048: "RESOLUTION2048",
              4096: "RESOLUTION4096"}

# The world shader (tools/ue_world_import.py WORLD_SHADER) from baked inputs.
SLOD_SHADER = """
float3 TexS = saturate(Albedo.rgb);
TexS = select(TexS <= 0.0031308, TexS * 12.92, 1.055 * pow(TexS, 1.0 / 2.4) - 0.055);
float3 ColS = saturate(Param.rgb);
float3 Prelit = lerp(Day.rgb, Night.rgb, saturate(Balance));
Prelit = saturate(Prelit + Ambient.rgb * Param.a);
float3 Result = saturate(TexS * ColS * Prelit);
float FogFactor = saturate((FarClip - Depth) / max(FarClip - FogStart, 1e-4));
return lerp(saturate(FogColour.rgb), Result, FogFactor);
"""

GS = None  # filled in main(): the Geometry Script libraries


def argument(name, default):
    return ue_world_lods.argument(name, default)


def geometry_script():
    names = dict(asset="GeometryScript_AssetUtils", edit="GeometryScript_MeshEdits", voxel="GeometryScript_MeshVoxelProcessing",
                 simplify="GeometryScript_MeshSimplification", uvs="GeometryScript_UVs", bake="GeometryScript_Bake",
                 colours="GeometryScript_VertexColors", lists="GeometryScript_List", new="GeometryScript_NewAssetUtils",
                 normals="GeometryScript_Normals", repair="GeometryScript_MeshRepair", query="GeometryScript_MeshQueries",
                 materials="GeometryScript_Materials", textures="GeometryScript_TextureUtils")
    missing = [n for n in names.values() if not hasattr(unreal, n)]
    if missing:
        raise RuntimeError(f"Geometry Script is not loaded ({', '.join(missing)}): enable the GeometryScripting plugin "
                           "(SaUnreal.uproject) or pass -EnablePlugins=GeometryScripting to the editor")
    return type("GS", (), {k: getattr(unreal, v) for k, v in names.items()})


def parent_name(material):
    while isinstance(material, unreal.MaterialInstance):
        material = material.get_editor_property("parent")
    return material.get_name() if material is not None else ""


def is_cutout(mesh):
    return any(parent_name(slot.get_editor_property("material_interface")) in CUTOUT_PARENTS
               for slot in mesh.get_editor_property("static_materials"))


def radius(mesh):
    return mesh.get_bounds().sphere_radius / 100.0


# ---------------------------------------------------------------------------------------------
# Material


def slod_material():
    """M_GtaSlod: the world material's unlit shader, far clip, fog and dithered fade (per-instance
    custom data 0) from the four baked maps."""
    library = unreal.MaterialEditingLibrary
    if unreal.EditorAssetLibrary.does_asset_exist(MATERIAL) and argument("SaSlodMaterial", "") != "rebuild":
        return unreal.load_asset(MATERIAL)
    if unreal.EditorAssetLibrary.does_asset_exist(MATERIAL):
        unreal.EditorAssetLibrary.delete_asset(MATERIAL)
    folder, name = MATERIAL.rsplit("/", 1)
    material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    material.set_editor_property("used_with_instanced_static_meshes", True)
    collection = unreal.load_asset("/Game/SaMaterials/World/MPC_GtaWorld")
    connect = ue_world_import_connect()
    textures = {}
    for row, map_name in enumerate(("Albedo", "Day", "Night", "Param")):
        sample = library.create_material_expression(material, unreal.MaterialExpressionTextureSampleParameter2D, -900, -300 + 220 * row)
        sample.set_editor_property("parameter_name", f"Slod{map_name}")
        sample.set_editor_property("texture", unreal.load_asset(WHITE))
        sample.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
        textures[map_name] = sample
    params = {}
    for row, param in enumerate(("DNBalance", "Ambient", "FogStart", "FarClip", "FogColour")):
        node = library.create_material_expression(material, unreal.MaterialExpressionCollectionParameter, -900, 600 + 100 * row)
        node.set_editor_property("collection", collection)
        node.set_editor_property("parameter_name", param)
        params[param] = node
    pixel_depth = library.create_material_expression(material, unreal.MaterialExpressionPixelDepth, -900, 1150)
    metres = library.create_material_expression(material, unreal.MaterialExpressionDivide, -700, 1150)
    metres.set_editor_property("const_b", 100.0)
    connect(pixel_depth, "", metres, "A")
    shader = library.create_material_expression(material, unreal.MaterialExpressionCustom, -400, 100)
    shader.set_editor_property("code", SLOD_SHADER)
    shader.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    inputs = []
    for input_name in ("Albedo", "Day", "Night", "Param", "Balance", "Ambient", "Depth", "FogStart", "FarClip", "FogColour"):
        item = unreal.CustomInput()
        item.set_editor_property("input_name", input_name)
        inputs.append(item)
    shader.set_editor_property("inputs", inputs)
    for source, output, target in ((textures["Albedo"], "RGBA", "Albedo"), (textures["Day"], "RGBA", "Day"),
                                   (textures["Night"], "RGBA", "Night"), (textures["Param"], "RGBA", "Param"),
                                   (params["DNBalance"], "", "Balance"), (params["Ambient"], "", "Ambient"),
                                   (metres, "", "Depth"), (params["FogStart"], "", "FogStart"),
                                   (params["FarClip"], "", "FarClip"), (params["FogColour"], "", "FogColour")):
        connect(source, output, shader, target)
    clip = library.create_material_expression(material, unreal.MaterialExpressionCustom, -400, 400)
    clip.set_editor_property("code", ue_world_import_dither())
    clip.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    clip_inputs = []
    for input_name in ("Depth", "FarClip", "Fade"):
        item = unreal.CustomInput()
        item.set_editor_property("input_name", input_name)
        clip_inputs.append(item)
    clip.set_editor_property("inputs", clip_inputs)
    fade = library.create_material_expression(material, unreal.MaterialExpressionPerInstanceCustomData, -700, 1250)
    fade.set_editor_property("data_index", 0)
    fade.set_editor_property("const_default_value", 1.0)
    connect(metres, "", clip, "Depth")
    connect(params["FarClip"], "", clip, "FarClip")
    connect(fade, "", clip, "Fade")
    library.connect_material_property(shader, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    library.connect_material_property(clip, "", unreal.MaterialProperty.MP_OPACITY_MASK)
    library.recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material, False)
    return material


def ue_world_import_connect():
    def connect(source, output, target, target_input):
        if not unreal.MaterialEditingLibrary.connect_material_expressions(source, output, target, target_input):
            raise RuntimeError(f"Could not connect {output} to {target_input}")
    return connect


def ue_world_import_dither():
    # The opaque world materials' far clip and dithered fade (ue_world_import.FAR_CLIP_DITHER_SHADER);
    # read from the file so that the two never drift apart (the module needs the importer's environment).
    text = (Path(__file__).resolve().parent / "ue_world_import.py").read_text(encoding="utf-8")
    start = text.index('FAR_CLIP_DITHER_SHADER = """') + len('FAR_CLIP_DITHER_SHADER = """')
    return text[start:text.index('"""', start)]


# ---------------------------------------------------------------------------------------------
# Source meshes


class Source:
    """One HD model for the SLOD bake: its LOD 0 as DynamicMeshes with the same topology and four
    vertex colourings (day, night, param, albedo); the opaque triangles go into the shell's soup."""

    def __init__(self, mesh):
        self.mesh = mesh
        self.radius = radius(mesh)
        extent = mesh.get_bounds().box_extent
        self.height = extent.z * 2.0 / 100.0
        self.width = max(extent.x, extent.y) * 2.0 / 100.0
        lod = unreal.GeometryScriptMeshReadLOD()
        lod.set_editor_property("lod_index", 0)
        self.full = copy_from(mesh)
        self.materials = list(GS.asset.get_section_material_list_from_static_mesh(mesh, lod)[0])
        self.cut_ids = [i for i, m in enumerate(self.materials) if parent_name(m) in CUTOUT_PARENTS]
        self.means = [texture_mean(m) for m in self.materials]
        self.opaque = [i for i in range(len(self.materials)) if i not in self.cut_ids]
        self.day = only_materials(self.full, list(range(len(self.materials))))
        self.night = only_materials(self.full, list(range(len(self.materials))))
        self.param = only_materials(self.full, list(range(len(self.materials))))
        self.albedo = only_materials(self.full, list(range(len(self.materials))))
        self._night_colours()
        per_material = []
        for material in self.materials:
            colour = unreal.LinearColor(1, 1, 1, 1)
            lit = 1.0
            if isinstance(material, unreal.MaterialInstance):
                colour = unreal.MaterialEditingLibrary.get_material_instance_vector_parameter_value(material, "BaseColorFactor")
                lit = unreal.MaterialEditingLibrary.get_material_instance_scalar_parameter_value(material, "SaLit")
            per_material.append(unreal.LinearColor(srgb(colour.r), srgb(colour.g), srgb(colour.b), lit))
        self._material_colours(self.param, per_material)
        # The albedo soup holds the linear value whose sRGB encode is the texture's mean bytes.
        self._material_colours(self.albedo, [unreal.LinearColor(linear(c[0]), linear(c[1]), linear(c[2]), 1.0)
                                             for c in self.means])
        self._soups = None
        self.ide_tree = False  # set by main() from the IDE flags

    def tree(self):
        return self.ide_tree or (bool(self.cut_ids) and len(self.cut_ids) * 2 >= len(self.materials))

    def landmark(self, height):
        """A tower: at least height metres tall, taller than it is wide (hillsides and long
        buildings, also tall by their box, stay in the shell) and mostly opaque (tall trees, a bark
        and a leaf material, stay with the other alpha-tested parts in the LOD cells)."""
        return (height > 0 and self.height >= height and self.height >= self.width
                and len(self.cut_ids) * 2 < len(self.materials))

    def soups(self):
        """(day, night, param, albedo) of the model's opaque triangles (the shell's soup), or None."""
        if self._soups is None:
            if not self.opaque:
                self._soups = ()
            elif len(self.opaque) == len(self.materials):
                self._soups = (self.day, self.night, self.param, self.albedo)
            else:
                self._soups = tuple(only_materials(m, self.opaque) for m in (self.day, self.night, self.param, self.albedo))
        return self._soups if self._soups and self._soups[0].get_triangle_count() > 0 else None

    def _night_colours(self):
        # The night prelight is UV1 (r, g) and UV2 (b, a) as byte values / 255 (ue_world_import.py).
        # Python returns (mesh, out parameters...) for these functions.
        rg, valid1 = GS.uvs.get_mesh_per_vertex_u_vs(self.night, 1)[1:3]
        ba, valid2 = GS.uvs.get_mesh_per_vertex_u_vs(self.night, 2)[1:3]
        rg = GS.lists.convert_uv_list_to_array(rg)
        ba = GS.lists.convert_uv_list_to_array(ba)
        if not valid1 or not valid2 or len(rg) != len(ba):
            # A model imported without night colours (no UV1/UV2, e.g. LOD_lopolbrij1): the night
            # bake keeps its day colours (this mesh is a copy of the day one), as a model without
            # extra vertex colours has one prelight for day and night.
            unreal.log_warning(f"World SLOD: {self.mesh.get_name()}: no night colours in UV1/UV2, night = day")
            return
        colours = [unreal.LinearColor(a.x, a.y, b.x, b.y) for a, b in zip(rg, ba)]
        GS.colours.set_mesh_per_vertex_colors(self.night, GS.lists.convert_array_to_color_list(colours))

    def _material_colours(self, mesh, per_material):
        # One colour per material on its triangles' vertices. Every vertex of an imported SA mesh
        # belongs to one primitive, so to one material.
        count = GS.lists.get_color_list_length(GS.colours.get_mesh_per_vertex_colors(mesh)[1])
        colours = [unreal.LinearColor(1, 1, 1, 1)] * count
        triangles = GS.query.get_all_triangle_indices(mesh, False)[1]
        ids = GS.query.get_all_triangle_i_ds(mesh)[1]
        materials = GS.lists.convert_index_list_to_array(GS.materials.get_material_i_ds_of_triangles(mesh, ids)[1])
        for triangle, material in zip(GS.lists.convert_triangle_list_to_array(triangles), materials):
            if not 0 <= material < len(per_material):
                raise RuntimeError(f"{self.mesh.get_name()}: triangle material id {material} outside its {len(per_material)} sections")
            value = per_material[material]
            colours[triangle.x] = colours[triangle.y] = colours[triangle.z] = value
        GS.colours.set_mesh_per_vertex_colors(mesh, GS.lists.convert_array_to_color_list(colours))


TEXTURE_MEANS = {}


def texture_mean(material):
    """The mean sRGB colour (r, g, b, 0..1) of a material's BaseColorTexture, as TexS: the mean of the
    sRGB-encoded texels, sampled with wrapping. White for no texture."""
    texture = None
    if isinstance(material, unreal.MaterialInstance):
        texture = unreal.MaterialEditingLibrary.get_material_instance_texture_parameter_value(material, "BaseColorTexture")
    if not isinstance(texture, unreal.Texture2D):
        return (1.0, 1.0, 1.0)
    key = texture.get_path_name()
    if key not in TEXTURE_MEANS:
        uvs = [unreal.Vector2D((i + 0.5) / SAMPLES, (j + 0.5) / SAMPLES) for j in range(SAMPLES) for i in range(SAMPLES)]
        options = unreal.GeometryScriptSampleTextureOptions()
        options.set_editor_property("wrap", True)
        result = GS.textures.sample_texture2d_at_uv_positions(GS.lists.convert_array_to_uv_list(uvs), texture, options)
        colours = GS.lists.convert_color_list_to_array(result[0] if isinstance(result, tuple) else result)
        if len(colours) != len(uvs):
            raise RuntimeError(f"{texture.get_path_name()}: {len(colours)} samples for {len(uvs)}")
        TEXTURE_MEANS[key] = tuple(sum(srgb(getattr(c, ch)) for c in colours) / len(colours) for ch in "rgb")
    return TEXTURE_MEANS[key]


def copy_from(mesh):
    options = unreal.GeometryScriptCopyMeshFromAssetOptions()
    options.set_editor_property("apply_build_settings", False)
    options.set_editor_property("request_tangents", False)
    lod = unreal.GeometryScriptMeshReadLOD()
    lod.set_editor_property("lod_index", 0)
    out = unreal.DynamicMesh()
    GS.asset.copy_mesh_from_static_mesh_v2(mesh, out, options, lod, True)
    return out


def only_materials(mesh, keep):
    """A copy of the mesh with only the triangles of these material ids (ids unchanged)."""
    out = unreal.DynamicMesh()
    GS.edit.append_mesh(out, mesh, unreal.Transform())
    ids = GS.lists.convert_index_list_to_array(
        GS.materials.get_material_i_ds_of_triangles(out, GS.query.get_all_triangle_i_ds(out)[1])[1])
    for material_id in sorted(set(ids) - set(keep)):
        GS.materials.delete_triangles_by_material_id(out, material_id)
    return out


def srgb(value):
    value = min(max(value, 0.0), 1.0)
    return value * 12.92 if value <= 0.0031308 else 1.055 * value ** (1.0 / 2.4) - 0.055


def linear(value):
    value = min(max(value, 0.0), 1.0)
    return value / 12.92 if value <= 0.04045 else ((value + 0.055) / 1.055) ** 2.4


def relative_transform(row, pivot):
    transform = ue_world_hlod.transform(row)
    px, py, pz = gta_position_to_unreal(pivot)
    location = transform.translation
    transform.translation = unreal.Vector(location.x - px, location.y - py, location.z - pz)
    return transform


# ---------------------------------------------------------------------------------------------
# One cell


def bake_options(size, samples, projection):
    options = unreal.GeometryScriptBakeTextureOptions()
    options.set_editor_property("resolution", getattr(unreal.GeometryScriptBakeResolution, RESOLUTION[size]))
    options.set_editor_property("bit_depth", unreal.GeometryScriptBakeBitDepth.CHANNEL_BITS8)
    options.set_editor_property("samples_per_pixel", samples)
    options.set_editor_property("projection_distance", projection)
    options.set_editor_property("gutter_size", 4)
    return options


def save_texture(texture, path):
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        unreal.EditorAssetLibrary.delete_asset(path)
    options = unreal.GeometryScriptCreateNewTexture2DAssetOptions()
    options.set_editor_property("overwrite_if_exists", True)
    asset, outcome = GS.new.create_new_texture2d_asset(texture, path, options)
    if asset is None:
        raise RuntimeError(f"{path}: texture not created ({outcome})")
    # The bake writes colour maps as sRGB (FTexture2DBuilder Color): sampling gives back the value baked.
    if not asset.get_editor_property("srgb"):
        raise RuntimeError(f"{path}: the bake made a linear texture; M_GtaSlod samples its maps as sRGB colour")
    asset.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_WORLD)
    asset.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_FROM_TEXTURE_GROUP)
    unreal.EditorAssetLibrary.save_loaded_asset(asset, False)
    return asset


def save_mesh(dynamic, path, materials, level, recompute_normals):
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        unreal.EditorAssetLibrary.delete_asset(path)
    # The asset gets one slot per material id up to the highest one used; append_mesh_with_materials
    # may list materials after it whose triangles were all deleted (only_materials). Those carry no
    # triangles, so dropping them loses nothing; an unused id inside the range would still be an error.
    used = GS.lists.convert_index_list_to_array(
        GS.materials.get_material_i_ds_of_triangles(dynamic, GS.query.get_all_triangle_i_ds(dynamic)[1])[1])
    materials = list(materials[:max(used) + 1]) if used else list(materials)
    create = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
    create.set_editor_property("enable_recompute_normals", recompute_normals)
    create.set_editor_property("enable_recompute_tangents", False)
    create.set_editor_property("enable_collision", False)
    create.set_editor_property("enable_nanite", False)
    mesh, outcome = GS.new.create_new_static_mesh_asset_from_mesh(dynamic, path, create)
    if mesh is None:
        raise RuntimeError(f"{path}: not created ({outcome})")
    slots = mesh.get_editor_property("static_materials")
    if len(slots) != len(materials):
        raise RuntimeError(f"{path}: {len(slots)} material slots for {len(materials)} materials")
    # Setting the slots' material_interface on the copies get_editor_property returns and writing the
    # list back left WorldGridMaterial in the asset (the first district build drew black shells).
    for index, material in enumerate(materials):
        mesh.set_material(index, material)
    assigned = [slot.material_interface for slot in mesh.get_editor_property("static_materials")]
    if assigned != list(materials):
        raise RuntimeError(f"{path}: materials not assigned ({[m.get_name() if m else None for m in assigned]})")
    unreal.EditorAssetLibrary.set_metadata_tag(mesh, TAG, f"level={level}")
    unreal.EditorAssetLibrary.save_loaded_asset(mesh, False)
    return mesh.get_path_name()


def ide_flags(content):
    """{model id: IDE flags} of the level's objs and tobj rows (flags: the last column of objs, the
    third from last of tobj, which ends with the hours on and off)."""
    paths = ContentPaths(content)
    models, _, _ = definitions(paths, ["maps/default.dat", "maps/gta.dat"])
    flags = {}
    for ide in sorted({m["ide"] for m in models.values()}):
        for kind, row, _ in records(paths.resolve(ide), {"objs", "tobj"}):
            try:
                flags[int(row[0])] = int(row[-3] if kind == "tobj" else row[-1])
            except ValueError:
                pass
    return flags


def build_cell(level, cx, cy, rows, sources, config, material, landmark_height):
    started = time.time()
    cell = config["cell"]
    name = f"{level}_{cx}_{cy}".replace("-", "m")
    pivot = ((cx + 0.5) * cell, (cy + 0.5) * cell, 0.0)
    tree_rows = [r for r in rows if sources[int(r["model_id"])].tree()]
    tree_keys = {r["key"] for r in tree_rows}
    landmark_rows = [r for r in rows if r["key"] not in tree_keys and sources[int(r["model_id"])].landmark(landmark_height)]
    landmark_keys = {r["key"] for r in landmark_rows}
    shell_rows = [r for r in rows if sources[int(r["model_id"])].radius >= config["min_radius"]
                  and sources[int(r["model_id"])].soups() is not None and r["key"] not in landmark_keys
                  and r["key"] not in tree_keys]
    # Trees in SLOD1 above the level's smallest radius (shrubs and saplings stay out, as in the shell).
    kept_trees = [r for r in tree_rows if config["trees"] and sources[int(r["model_id"])].radius >= config["min_radius"]]
    landmark_rows = landmark_rows + kept_trees
    stats = dict(instances=len(rows), shell_instances=len(shell_rows), landmark_instances=len(landmark_rows) - len(kept_trees),
                 tree_instances=len(kept_trees), trees_left_out=len(tree_rows) - len(kept_trees),
                 dropped_cutout_parts=sum(len(sources[int(r["model_id"])].cut_ids) for r in rows))
    shell_triangles = 0
    texture_kb = 0
    shell_path = "-"
    if not shell_rows and not landmark_rows:
        unreal.log(f"World SLOD: level {level} cell {cx},{cy}: nothing large enough for a shell {stats}")
        return None, stats
    if shell_rows:
        # The soup, four times (day, night, param and albedo colours) with the same topology.
        soups = [unreal.DynamicMesh() for _ in range(4)]
        material_list = [[], [], [], []]
        for row in shell_rows:
            source = sources[int(row["model_id"])]
            transform = relative_transform(row, pivot)
            for index, mesh in enumerate(source.soups()):
                material_list[index] = list(GS.edit.append_mesh_with_materials(
                    soups[index], material_list[index], mesh, source.materials, transform, True)[1])
        stats["soup_triangles"] = soups[0].get_triangle_count()
        t = time.time()
        shell = unreal.DynamicMesh()
        GS.edit.append_mesh(shell, soups[0], unreal.Transform())
        solidify = unreal.GeometryScriptSolidifyOptions()
        grid = unreal.GeometryScript3DGridParameters()
        grid.set_editor_property("size_method", unreal.GeometryScriptGridSizingMethod.GRID_CELL_SIZE)
        grid.set_editor_property("grid_cell_size", config["voxel"] * 100.0)
        solidify.set_editor_property("grid_parameters", grid)
        solidify.set_editor_property("winding_threshold", 0.5)
        solidify.set_editor_property("solid_at_boundaries", True)
        solidify.set_editor_property("extend_bounds", config["voxel"] * 200.0)
        solidify.set_editor_property("thicken_shells", True)
        solidify.set_editor_property("shell_thickness", config["voxel"] * 60.0)
        GS.voxel.apply_mesh_solidify(shell, solidify)
        stats["voxel_triangles"] = shell.get_triangle_count()
        stats["voxel_s"] = round(time.time() - t, 1)
        t = time.time()
        simplify = unreal.GeometryScriptSimplifyMeshOptions()
        GS.simplify.apply_simplify_to_tolerance(shell, config["tolerance"] * 100.0, simplify)
        shell_triangles = shell.get_triangle_count()
        stats["simplify_s"] = round(time.time() - t, 1)
        t = time.time()
        xatlas = unreal.GeometryScriptXAtlasOptions()
        GS.uvs.auto_generate_x_atlas_mesh_u_vs(shell, 0, xatlas)
        stats["uv_s"] = round(time.time() - t, 1)
        t = time.time()
        target = unreal.GeometryScriptBakeTargetMeshOptions()
        target.set_editor_property("target_uv_layer", 0)
        source_options = unreal.GeometryScriptBakeSourceMeshOptions()
        projection = config["voxel"] * 300.0
        identity = unreal.Transform()
        maps = {}
        for map_name, soup, size in (("Albedo", soups[3], config["albedo"]), ("Day", soups[0], config["light"]),
                                     ("Night", soups[1], config["light"]), ("Param", soups[2], config["light"])):
            baked = GS.bake.bake_texture(shell, identity, target, soup, identity, source_options,
                                         [GS.bake.make_bake_type_vertex_color()],
                                         bake_options(size, unreal.GeometryScriptBakeSamplesPerPixel.SAMPLE4, projection))
            maps[map_name] = baked[0]
        stats["bake_s"] = round(time.time() - t, 1)
        instance_path = f"{ROOT}/MI_Slod_{name}"
        if unreal.EditorAssetLibrary.does_asset_exist(instance_path):
            unreal.EditorAssetLibrary.delete_asset(instance_path)
        instance = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            f"MI_Slod_{name}", ROOT, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        instance.set_editor_property("parent", material)
        for map_name, texture in maps.items():
            asset = save_texture(texture, f"{ROOT}/T_Slod_{name}_{map_name}")
            texture_kb += asset.blueprint_get_size_x() * asset.blueprint_get_size_y() // 1024
            unreal.MaterialEditingLibrary.set_material_instance_texture_parameter_value(instance, f"Slod{map_name}", asset)
        unreal.EditorAssetLibrary.save_loaded_asset(instance, False)
        shell_path = save_mesh(shell, f"{ROOT}/SM_Slod_{name}", [instance], level, recompute_normals=True)
    # The second mesh: the landmarks and (SLOD1) the trees as they are (LOD 0, own materials,
    # alpha-tested parts too). Other alpha-tested parts are left to the LOD cells.
    cut_path = "-"
    cut_triangles = 0
    cut_sections = 0
    if landmark_rows:
        merged = unreal.DynamicMesh()
        merged_materials = []
        for row in landmark_rows:
            source = sources[int(row["model_id"])]
            merged_materials = list(GS.edit.append_mesh_with_materials(
                merged, merged_materials, source.full, source.materials, relative_transform(row, pivot), True)[1])
        cut_triangles = merged.get_triangle_count()
        cut_path = save_mesh(merged, f"{ROOT}/SM_SlodLandmarks_{name}", merged_materials, level, recompute_normals=False)
        cut_sections = len(unreal.load_asset(cut_path).get_editor_property("static_materials"))
        stats["landmarks"] = sorted({sources[int(r["model_id"])].mesh.get_name() for r in landmark_rows
                                     if r["key"] not in tree_keys})
    seconds = round(time.time() - started, 1)
    stats.update(shell_triangles=shell_triangles, cut_triangles=cut_triangles, cut_sections=cut_sections,
                 texture_kb=texture_kb, seconds=seconds)
    unreal.log(f"World SLOD: level {level} cell {cx},{cy}: {stats}")
    line = "\t".join(map(str, [level, cx, cy, shell_path, cut_path, f"{cx * cell:g},{cy * cell:g},{(cx + 1) * cell:g},{(cy + 1) * cell:g}",
                               f"{pivot[0]:g},{pivot[1]:g},0", len(rows), shell_triangles, cut_triangles, cut_sections,
                               texture_kb, seconds]))
    return line, stats


def read_rows(path):
    """{(level, x, y): line} of a registry or an empty-cell list."""
    rows = {}
    if path.exists():
        for line in path.read_text(encoding="utf-8").splitlines():
            if line and not line.startswith("#"):
                rows[tuple(line.split("\t")[:3])] = line
    return rows


def write_rows(path, rows, header):
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_suffix(f".{os.getpid()}.tmp")
    temporary.write_text(header + "\n".join(sorted(rows.values())) + "\n", encoding="utf-8")
    temporary.replace(path)  # never a half-written registry


def update_row(path, key, line, header):
    """Sets (or with line None removes) one row of a list file, re-read under a lock file: several
    editors building disjoint regions (tools/slod_generate_all.ps1 -Region) share the lists."""
    lock = path.with_suffix(".lock")
    path.parent.mkdir(parents=True, exist_ok=True)
    for _ in range(600):
        try:
            handle = os.open(lock, os.O_CREAT | os.O_EXCL | os.O_WRONLY)
            break
        except FileExistsError:
            time.sleep(0.1)
    else:
        raise RuntimeError(f"{lock} held for a minute: remove it if no editor is running")
    try:
        rows = read_rows(path)
        if line is None:
            rows.pop(key, None)
        else:
            rows[key] = line
        write_rows(path, rows, header)
        return rows
    finally:
        os.close(handle)
        os.unlink(lock)


def main():
    global GS
    mode = argument("SaWorldSlod", "generate")
    library = unreal.EditorAssetLibrary
    project = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()))
    registry_path = project / "World" / "Slod" / "SlodRegistry.txt"
    if mode == "restore":
        removed = library.delete_directory(ROOT) if library.does_directory_exist(ROOT) else False
        if registry_path.exists():
            registry_path.unlink()
        unreal.log(f"World SLOD (restore): {ROOT} {'deleted' if removed else 'absent'}.")
        return
    GS = geometry_script()
    # ApplyMeshSolidify clamps a grid to 256 cells a side unless this is set (a 500 m cell at 1 m is ~600).
    unreal.SystemLibrary.execute_console_command(None, "geometry.GeometryScript.AllowUnclampedGridDimensions 1")
    material = slod_material()
    region_text = argument("SaSlodRegion", DISTRICT)
    region = [float(v) for v in (MAP if region_text == "map" else region_text).split(",")]
    resume = argument("SaSlodResume", "0") == "1"
    max_cells = int(argument("SaSlodMaxCells", "0"))
    min_free = float(argument("SaSlodMinFreeGB", "5"))
    empty_path = registry_path.parent / "SlodEmpty.txt"
    registry_rows = read_rows(registry_path)
    empty_rows = read_rows(empty_path)
    failed_path = registry_path.parent / "SlodFailed.txt"
    failed_rows = read_rows(failed_path)
    retry_failed = argument("SaSlodRetryFailed", "0") == "1"
    built_cells = 0
    stopped = None
    levels = [int(v) for v in argument("SaSlodLevels", "1,2").split(",")]
    only = argument("SaSlodCell", "")
    only = tuple(int(v) for v in only.split(",")) if only else None
    content = argument("SaContent", ue_world_hlod.CONTENT)
    landmark_height = float(argument("SaSlodLandmarkHeight", str(LANDMARK_HEIGHT)))
    rebuild_landmarks = argument("SaSlodRebuildLandmarks", "0") == "1"
    rebuild_trees = argument("SaSlodRebuildTrees", "0") == "1"
    trees_path = registry_path.parent / "SlodTrees.txt"
    trees_rows = read_rows(trees_path)
    tree_models = {model for model, flags in ide_flags(content).items() if flags & IDE_TREE_TYPES}

    registry = ue_world_lods.registry()
    objects = ue_world_hlod.object_dat_models(content)
    rows_all, lod_targets = ue_world_hlod.all_rows(content)
    eligible = [row for row in ue_world_hlod.eligible_rows(rows_all, lod_targets) if int(row["model_id"]) in registry]
    sources = {}
    skipped = defaultdict(int)
    totals = defaultdict(float)
    started = time.time()
    for level in levels:
        config = LEVELS[level]
        cell = config["cell"]
        cells = defaultdict(list)
        for row in eligible:
            x, y = row["position"][0], row["position"][1]
            key = (math.floor(x / cell), math.floor(y / cell))
            # A cell is built when it overlaps the region; it holds all its instances.
            if key[0] * cell < region[2] and (key[0] + 1) * cell > region[0] and key[1] * cell < region[3] and (key[1] + 1) * cell > region[1]:
                cells[key].append(row)
        for (cx, cy), rows in sorted(cells.items()):
            if only and (cx, cy) != only:
                continue
            key = (str(level), str(cx), str(cy))
            if resume and key in empty_rows:
                continue
            if resume and key in failed_rows and not retry_failed:
                continue
            built = resume and key in registry_rows and any(
                path != "-" and library.does_asset_exist(path.split(".")[0]) for path in registry_rows[key].split("\t")[3:5])
            # -SaSlodRebuildLandmarks=1: a built cell without a landmark mesh is built again when
            # it holds a landmark (decided below, once its models are loaded).
            recheck = built and rebuild_landmarks and registry_rows[key].split("\t")[4] == "-"
            # -SaSlodRebuildTrees=1: a built cell not in SlodTrees.txt (built before bug 351's
            # trees-out-of-the-shell) is built again.
            if built and rebuild_trees and key not in trees_rows:
                recheck = False
                built = False
            if built and not recheck:
                continue
            if stopped is None and max_cells and built_cells >= max_cells:
                stopped = f"{max_cells} cells built, more remain"
            if stopped is None and shutil.disk_usage(project).free / 2 ** 30 < min_free:
                stopped = f"less than {min_free:g} GB free on the content's drive"
            if stopped is not None:
                break
            try:
                kept = []
                for row in rows:
                    model = int(row["model_id"])
                    if model not in sources:
                        mesh = unreal.load_asset(registry[model])
                        if not isinstance(mesh, unreal.StaticMesh):
                            sources[model] = None
                        elif mesh.get_name().upper() in objects or ue_world_hlod.blends(mesh):
                            sources[model] = None
                        else:
                            sources[model] = Source(mesh)
                            sources[model].ide_tree = model in tree_models
                    if sources[model] is None:
                        skipped["not in LOD cells"] += 1
                    else:
                        kept.append(row)
                if not kept:
                    continue
                if recheck and not any(sources[int(r["model_id"])].landmark(landmark_height) for r in kept):
                    continue
                line, stats = build_cell(level, cx, cy, kept, sources, config, material, landmark_height)
                built_cells += 1
                if line is not None:
                    registry_rows[key] = line
                    update_row(registry_path, key, line, REGISTRY_HEADER)
                    if failed_rows.pop(key, None) is not None:
                        update_row(failed_path, key, None, "# level\tx\ty\terror: cells whose build failed (retried with -SaSlodRetryFailed=1)\n")
                else:
                    empty_rows[key] = "\t".join(key)
                    update_row(empty_path, key, empty_rows[key], "# level\tx\ty: cells with nothing large enough for a shell\n")
                    if registry_rows.pop(key, None) is not None:  # a rebuilt cell that only held trees
                        update_row(registry_path, key, None, REGISTRY_HEADER)
                update_row(trees_path, key, "\t".join(key), TREES_HEADER)
                for name, value in stats.items():
                    if not isinstance(value, (int, float)):
                        continue
                    totals[f"L{level}_{name}"] += value
                totals[f"L{level}_cells"] += 1
            except Exception as error:  # one bad model must not stop the map: the cell is listed
                built_cells += 1
                failed_rows[key] = "\t".join(key + (f"{type(error).__name__}: {error}".replace("\t", " "),))
                update_row(failed_path, key, failed_rows[key], "# level\tx\ty\terror: cells whose build failed (retried with -SaSlodRetryFailed=1)\n")
                unreal.log_error(f"World SLOD: level {level} cell {cx},{cy} failed: {error}")
            unreal.SystemLibrary.collect_garbage()
        if stopped is not None:
            break
    unreal.log(f"World SLOD (generate, levels {levels}, region {region}, {round(time.time() - started)} s): "
               f"{ {k: round(v, 1) for k, v in totals.items()} }; skipped {dict(skipped)}; registry {registry_path}.")
    if failed_rows:
        unreal.log_warning(f"World SLOD: {len(failed_rows)} cells failed (SlodFailed.txt): {sorted(failed_rows)}")
    unreal.log(f"World SLOD: stopped ({stopped})" if stopped else "World SLOD: all cells done")


if __name__ == "__main__":
    main()
