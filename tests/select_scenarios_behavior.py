"""Exercise the scenario selector against a temporary Git repository."""
from contextlib import redirect_stderr, redirect_stdout
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
import select_scenarios as selector  # noqa: E402


class ScenarioSelection(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.manifest = self.root / selector.PATH
        self.manifest.parent.mkdir()
        self.config = {
            "common": "-d3d11",
            "scenarios": [
                {"name": "smoke-test", "smoke": True},
                {"name": "first", "kind": "logic", "nogpu": False, "covers": ["Source/first.cpp"]},
                {"name": "second", "kind": "logic", "nogpu": False},
            ],
        }
        self.write_manifest()
        self.git("init", "--quiet")
        self.git("add", selector.PATH)
        self.git("-c", "user.name=Scenario Test", "-c", "user.email=scenario-test@example.invalid",
                 "-c", "commit.gpgsign=false", "commit", "--quiet", "-m", "Add base manifest")

    def git(self, *args):
        subprocess.run(["git", "-C", str(self.root), *args], check=True, capture_output=True)

    def write_manifest(self):
        self.manifest.write_text(json.dumps(self.config), encoding="utf-8")

    def selected(self, *files):
        self.write_manifest()
        stdout = io.StringIO()
        with patch.object(selector, "ROOT", self.root), patch.object(
            sys, "argv", ["select_scenarios.py", "--base", "HEAD", "--why", *files]
        ), redirect_stdout(stdout), redirect_stderr(io.StringIO()):
            self.assertEqual(selector.main(), 0)
        return stdout.getvalue().splitlines()

    def test_common_arguments_select_every_scenario(self):
        self.config["common"] = "-d3d12"
        self.assertEqual(self.selected(), [
            "smoke-test\tsmoke", "first\tcommon arguments changed", "second\tcommon arguments changed",
        ])

    def test_runtime_option_changes_select_affected_scenario(self):
        scenario = self.config["scenarios"][1]
        for field, value in [("kind", "perf"), ("nogpu", True), ("seconds", 30)]:
            with self.subTest(field=field):
                self.config["scenarios"][1] = {**scenario, field: value}
                self.assertEqual(self.selected(), ["smoke-test\tsmoke", "first\tscenario changed"])

    def test_coverage_only_change_keeps_smoke_selection(self):
        self.config["scenarios"][1]["covers"] = ["Source/different.cpp"]
        self.assertEqual(self.selected(), ["smoke-test\tsmoke"])

    def test_explicit_files_use_coverage_instead_of_git_delta(self):
        self.config["common"] = "-d3d12"
        self.assertEqual(self.selected("Source/first.cpp"), [
            "smoke-test\tsmoke", "first\tSource/first.cpp matches source/first.cpp",
        ])


if __name__ == "__main__":
    unittest.main()
