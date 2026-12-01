import copy
import math
from pathlib import Path
import random
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from world_coordinates import gta_position_to_unreal, gta_rotation_to_unreal, ipl_game_rotation, rotate
from world_glb import add_vertex_color_texcoords, srgb_byte, visible_document
from world_ipl import read_ipl


class WorldPipelineBehavior(unittest.TestCase):
    def test_coordinate_basis_and_units(self):
        self.assertEqual(gta_position_to_unreal([1,2,3]), [100,-200,300])
        self.assertEqual(gta_position_to_unreal([2496,-1683,16], [2495,-1685,13]), [100,-200,300])

    def test_heading_shortcut_and_dont_stream(self):
        raw = [0.01,0.02,0.4,math.sqrt(1-0.01**2-0.02**2-0.4**2)]
        shortcut = ipl_game_rotation(raw)
        self.assertEqual(shortcut[:2], [0,0])
        full = ipl_game_rotation(raw, 512)
        self.assertAlmostEqual(full[0], -0.01, places=7)
        self.assertAlmostEqual(full[1], -0.02, places=7)
        self.assertLess(shortcut[2], 0)
        self.assertGreater(gta_rotation_to_unreal(shortcut)[2], 0)

    def test_transformed_points_agree_across_basis(self):
        generator = random.Random(5341)
        for _ in range(2000):
            q = [generator.uniform(-1,1) for _ in range(4)]
            length = math.sqrt(sum(value*value for value in q))
            q = [value/length for value in q]
            point = [generator.uniform(-100,100) for _ in range(3)]
            original = gta_position_to_unreal(rotate(q, point))
            converted = rotate(gta_rotation_to_unreal(q), gta_position_to_unreal(point))
            self.assertLess(max(abs(left-right) for left,right in zip(original,converted)), 1e-8)

    def test_binary_ipl_offsets_and_identity(self):
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "sample.ipl"
            header = bytearray(76)
            header[:4] = b"bnry"
            struct.pack_into("<I", header, 4, 1)
            struct.pack_into("<I", header, 28, 76)
            path.write_bytes(header + struct.pack("<7fiIi", 1,2,3,0,0,0,1,17697,512,-1))
            rows = read_ipl(path, "maps/sample.ipl")
            self.assertEqual(rows[0]["model_id"], 17697)
            self.assertEqual(rows[0]["flags"], 512)
            self.assertEqual(rows[0]["position"], [1,2,3])
            path.write_bytes(path.read_bytes()[:-1])
            with self.assertRaisesRegex(ValueError, "Truncated"):
                read_ipl(path, "maps/sample.ipl")

    def test_render_mesh_filter_and_state_inheritance(self):
        document = {"scenes":[{"nodes":[0]}], "nodes":[
            {"mesh":0,"children":[1,2,4]},
            {"mesh":1,"extras":{"gtasa":{"collision":{"shape":"mesh"}}}},
            {"mesh":2,"children":[3],"extras":{"gtasa":{"state":"damaged"}}},
            {"mesh":3,"extras":{"gtasa":{"state":"ok"}}},
            {"mesh":4,"extras":{"gtasa":{"role":"breakable"}}}],
            "meshes":[{"primitives":[{"material":index}]} for index in range(5)],
            "materials":[{"name":str(index)} for index in range(5)]}
        original = copy.deepcopy(document)
        result, removed, nodes = visible_document(document)
        self.assertEqual(document, original)
        self.assertEqual(nodes, [0,3])
        self.assertEqual(len(removed), 3)
        self.assertEqual(len(result["meshes"]), 2)
        self.assertEqual([material["name"] for material in result["materials"]], ["0","3"])
        self.assertNotIn("mesh", result["nodes"][1])
        self.assertEqual(result["nodes"][3]["mesh"], 1)


    def test_night_colours_become_game_byte_texcoords(self):
        self.assertEqual([srgb_byte(value) for value in (0.0, 0.0031308, 0.214041, 1.0, 2.0)], [0, 10, 127, 255, 255])
        day = struct.pack("<4H", 0, 65535, 0, 65535)
        night = struct.pack("<4H", 14147, 0, 65535, 32768)
        document = {"buffers":[{"byteLength":16}],
            "bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":8},{"buffer":0,"byteOffset":8,"byteLength":8}],
            "accessors":[{"bufferView":index,"componentType":5123,"normalized":True,"count":1,"type":"VEC4"}
                         for index in range(2)],
            "meshes":[{"primitives":[{"attributes":{"COLOR_0":0,"_NIGHT_COLOR":1}},
                                     {"attributes":{"COLOR_0":0}}]}]}
        binary = add_vertex_color_texcoords(document, day + night)
        self.assertEqual(len(binary) % 4, 0)
        self.assertEqual(document["buffers"][0]["byteLength"], len(binary))
        def pair(primitive, name):
            view = document["bufferViews"][document["accessors"][primitive["attributes"][name]]["bufferView"]]
            return [round(value * 255) for value in struct.unpack_from("<2f", binary, view["byteOffset"])]
        first, second = document["meshes"][0]["primitives"]
        self.assertEqual(pair(first, "TEXCOORD_1") + pair(first, "TEXCOORD_2"), [128, 0, 255, 128])
        self.assertEqual(pair(second, "TEXCOORD_1") + pair(second, "TEXCOORD_2"), [0, 255, 0, 255])
        with self.assertRaisesRegex(ValueError, "collide"):
            add_vertex_color_texcoords(document, binary)


if __name__ == "__main__":
    unittest.main()

