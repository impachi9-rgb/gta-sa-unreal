"""Exercise the story report with synthetic CTest JUnit XML."""
import csv
import io
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET

TOOL = Path(__file__).resolve().parent.parent / "tools" / "story_run_report.py"


class StoryReport(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.folder = Path(work.name)

    def report(self, filename, cases):
        suite = ET.Element("testsuite")
        for name, status, output in cases:
            case = ET.SubElement(suite, "testcase", name=name, status=status)
            if status == "fail":
                ET.SubElement(case, "failure", message="Failed")
            if status == "notrun":
                ET.SubElement(case, "skipped", message="Unavailable")
            ET.SubElement(case, "system-out").text = output
        file = self.folder / filename
        ET.ElementTree(suite).write(file, encoding="utf-8")
        return file

    def run_report(self, *args):
        return subprocess.run([sys.executable, str(TOOL), *map(str, args)], capture_output=True, text=True)

    def test_completed_and_launch_only_tests_are_distinct(self):
        report = self.report("current.xml", [
            ("unrelated", "fail", ""),
            ("scenario_story_first", "run", "0 of 79 streamed scripts loaded\nmissions passed: FIRST"),
            ("scenario_story_launch", "run", "mission intro at 000100AA"),
        ])
        result = self.run_report(report)
        self.assertEqual(result.returncode, 0)
        rows = list(csv.DictReader(io.StringIO(result.stdout), delimiter="\t"))
        self.assertEqual([row["evidence"] for row in rows], ["missions passed: FIRST", "mission intro at 000100AA"])
        self.assertEqual(rows[0]["streamed_scripts"], "0 of 79 streamed scripts loaded")

    def test_fault_and_final_position_are_reported(self):
        fault = "script intro, command 00A1 at 00010400 (IP now 00010402): unported command 00A1"
        report = self.report("current.xml", [
            ("scenario_story_first", "fail", f"{fault}\nmission intro at 00010402 (halted)\nFAIL: mission not passed"),
        ])
        result = self.run_report(report)
        self.assertEqual(result.returncode, 1)
        rows = list(csv.DictReader(io.StringIO(result.stdout), delimiter="\t"))
        self.assertEqual(rows[0]["evidence"], f"{fault} | mission intro at 00010402 (halted)")

    def test_baseline_reports_recovery_and_regressions(self):
        names = ["scenario_story_" + name for name in ("first", "second", "third")]
        before = self.report("before.xml", [(names[0], "run", ""), (names[1], "fail", ""), (names[2], "run", "")])
        after = self.report("after.xml", [(names[0], "notrun", ""), (names[1], "run", "")])
        result = self.run_report(after, "--baseline", before)
        self.assertEqual(result.returncode, 1)
        self.assertIn(f"{names[1]}: FAIL -> PASS", result.stderr)
        self.assertIn(f"regressions: {names[0]}, {names[2]}", result.stderr)

    def test_report_without_story_tests_is_an_error(self):
        report = self.report("empty.xml", [("unrelated", "run", "")])
        result = self.run_report(report)
        self.assertEqual(result.returncode, 2)
        self.assertIn("no scenario_story_* tests found", result.stderr)


if __name__ == "__main__":
    unittest.main()
