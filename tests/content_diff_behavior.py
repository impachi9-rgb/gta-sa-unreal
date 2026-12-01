"""Exercise the content dump verdict without starting Unreal Editor."""
import gzip
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

TOOL = Path(__file__).resolve().parent.parent / "tools" / "content_diff.py"
ASSET_NAME = "/Game/Test:Test"
ASSET = {"class": "StaticMesh", "mesh": {"lods": 2}}


class CompareDumps(unittest.TestCase):
    def compare(self, left, right):
        with tempfile.TemporaryDirectory() as work:
            folder = Path(work)
            paths = [Path("dump.json.gz"), Path("new") / "dump.json.gz"]
            for path, assets in zip(paths, (left, right)):
                target = folder / path
                target.parent.mkdir(exist_ok=True)
                with gzip.open(target, "wt", encoding="utf-8") as stream:
                    json.dump({"assets": assets, "files": {}}, stream)
            report = folder / "report.txt"
            result = subprocess.run([sys.executable, str(TOOL), "compare", *map(str, paths),
                                     "--report", str(report)], cwd=folder, capture_output=True, text=True)
            self.assertTrue(report.is_file(), result.stderr)
            self.assertEqual(report.read_text(encoding="utf-8"), result.stdout)
            return result

    def test_identical_readable_assets(self):
        result = self.compare({ASSET_NAME: ASSET}, {ASSET_NAME: ASSET})
        self.assertEqual(result.returncode, 0)
        self.assertEqual(result.stdout.splitlines()[-1], "IDENTICAL")

    def test_readable_assets_with_a_difference(self):
        result = self.compare({ASSET_NAME: ASSET}, {ASSET_NAME: {**ASSET, "mesh": {"lods": 3}}})
        self.assertEqual(result.returncode, 1)
        self.assertEqual(result.stdout.splitlines()[-1], "DIFFERENT")
        self.assertIn(f"{ASSET_NAME} (StaticMesh): mesh", result.stdout)

    def test_assets_only_in_one_dump_use_the_correct_side(self):
        result = self.compare(
            {"/Game/Left:Left": {"class": "Texture2D"}},
            {"/Game/Right:Right": {"class": "StaticMesh"}},
        )
        self.assertEqual(result.returncode, 1)
        self.assertIn("  /Game/Left:Left (Texture2D)", result.stdout)
        self.assertIn("  /Game/Right:Right (StaticMesh)", result.stdout)
        self.assertEqual(result.stdout.splitlines()[-1], "DIFFERENT")

    def test_unreadable_assets_make_the_result_incomplete(self):
        errored = {"class": "StaticMesh", "error": "did not load"}
        for left, right, counts in ((errored, errored, "1 / 1"), (ASSET, errored, "0 / 1")):
            with self.subTest(counts=counts):
                result = self.compare({ASSET_NAME: left}, {ASSET_NAME: right})
                self.assertEqual(result.returncode, 2)
                self.assertIn(f"dump errors {counts}", result.stdout)
                self.assertIn(ASSET_NAME, result.stdout)
                self.assertTrue(result.stdout.splitlines()[-1].startswith("INCOMPLETE:"))


if __name__ == "__main__":
    unittest.main()
