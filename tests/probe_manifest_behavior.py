import hashlib
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from probe_manifest import describe


class ManifestBehavior(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name).resolve()
        (self.root / "objects").mkdir()
        (self.root / "textures").mkdir()

    def write_glb(self, document):
        payload = json.dumps({"asset": {"version": "2.0"}, **document}).encode()
        payload += b" " * (-len(payload) % 4)
        path = self.root / "objects/probe.glb"
        path.write_bytes(struct.pack("<5I", 0x46546C67, 2, 20 + len(payload),
                                     len(payload), 0x4E4F534A) + payload)
        return path

    def test_node_metadata_and_local_dependencies(self):
        texture = self.root / "textures/color test.png"
        texture.write_bytes(b"test fixture bytes, not a real texture")
        path = self.write_glb({"images": [{"uri": "../textures/color%20test.png"}],
            "nodes": [{"extras": {"gtasa": {"legacyId": 1362}}}],
            "meshes": [{"primitives": [{"mode": 5}]}]})
        result = describe(self.root, "objects/probe.glb")
        self.assertEqual(result["sha256"], hashlib.sha256(path.read_bytes()).hexdigest())
        self.assertEqual(result["primitive_modes"], [5])
        self.assertEqual(result["gtasa_metadata"][0]["value"]["legacyId"], 1362)
        self.assertEqual(result["dependencies"][0]["sha256"],
                         hashlib.sha256(texture.read_bytes()).hexdigest())

    def test_dependency_escape_rejected(self):
        with tempfile.NamedTemporaryFile(dir=self.root.parent, delete=False) as outside:
            outside_path = Path(outside.name)
        self.addCleanup(outside_path.unlink)
        self.write_glb({"images": [{"uri": "../../" + outside_path.name}]})
        with self.assertRaisesRegex(ValueError, "escapes"):
            describe(self.root, "objects/probe.glb")

    def test_remote_dependency_rejected(self):
        self.write_glb({"images": [{"uri": "https://example.invalid/test.png"}]})
        with self.assertRaisesRegex(ValueError, "local relative"):
            describe(self.root, "objects/probe.glb")

    def test_animated_asset_rejected(self):
        self.write_glb({"skins": [{"joints": [0]}]})
        with self.assertRaisesRegex(ValueError, "static geometry"):
            describe(self.root, "objects/probe.glb")

    def test_truncated_asset_rejected(self):
        path = self.write_glb({})
        path.write_bytes(path.read_bytes()[:-4])
        with self.assertRaisesRegex(ValueError, "length"):
            describe(self.root, "objects/probe.glb")


if __name__ == "__main__":
    unittest.main()

