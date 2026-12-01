"""Summarize CTest's headless story scenarios, with optional baseline comparison.

Run CTest with -R "^scenario_story_", --output-junit and both
--test-output-size-passed 0 and --test-output-size-failed 0 to keep mission evidence.
The output is TSV. PASS describes a CTest assertion in the headless test world.
Exit 1 if a test did not pass or a previously passing scenario is missing, 2 for invalid input.
"""
import argparse
import csv
from dataclasses import dataclass
from pathlib import Path
import re
import sys
import xml.etree.ElementTree as ET


PREFIX = "scenario_story_"
FAULT = re.compile(r"^script .*?, command [0-9A-F]{4} at [0-9A-F]{8}")
POSITION = re.compile(r"^mission \S+ at [0-9A-F]{8}(?: \(halted\))?$")


@dataclass(frozen=True)
class Result:
    status: str
    evidence: str
    streamed: str


def describe(lines, status, outcome):
    positions = [line for line in lines if POSITION.match(line)]
    if status == "PASS":
        passed = next((line for line in lines if line.startswith("missions passed: ")), "")
        return passed or ", ".join(positions) or "CTest assertions passed"
    fault = next((line for line in lines if FAULT.match(line)), "")
    assertion = next((line for line in lines if line.startswith("FAIL: ")), "")
    detail = fault or assertion or (outcome.get("message", "") if outcome is not None else "")
    return " | ".join(part for part in [detail, *positions] if part) or "no diagnostic in CTest output"


def read_results(path):
    results = {}
    for case in ET.parse(path).iter("testcase"):
        name = case.get("name", "")
        if not name.startswith(PREFIX):
            continue
        if name in results:
            raise ValueError(f"{path}: duplicate scenario {name}")
        skipped = case.find("skipped")
        failed = case.find("failure")
        error = case.find("error")
        recorded = case.get("status")
        if skipped is not None or recorded in ("notrun", "disabled"):
            status, outcome = "SKIP", skipped
        elif failed is not None or error is not None or recorded == "fail":
            status, outcome = "FAIL", failed if failed is not None else error
        else:
            status, outcome = "PASS", None
        lines = (case.findtext("system-out") or "").splitlines()
        streamed = next((line for line in lines if re.fullmatch(r"\d+ of \d+ streamed scripts loaded", line)), "")
        results[name] = Result(status, describe(lines, status, outcome), streamed)
    if not results:
        raise ValueError(f"{path}: no {PREFIX}* tests found")
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("report", type=Path, help="JUnit XML from CTest")
    parser.add_argument("--baseline", type=Path, help="an earlier report from the same test configuration")
    args = parser.parse_args()
    try:
        current = read_results(args.report)
        baseline = read_results(args.baseline) if args.baseline else {}
    except (OSError, ET.ParseError, ValueError) as error:
        parser.error(str(error))

    writer = csv.writer(sys.stdout, delimiter="\t", lineterminator="\n")
    writer.writerow(("scenario", "status", "evidence", "streamed_scripts"))
    for name, result in current.items():
        writer.writerow((name, result.status, result.evidence, result.streamed))

    regressions = []
    for name, old in baseline.items():
        result = current.get(name)
        status = result.status if result is not None else "MISSING"
        if status != old.status:
            print(f"{name}: {old.status} -> {status}", file=sys.stderr)
        if old.status == "PASS" and status != "PASS":
            regressions.append(name)
    if baseline:
        print("regressions: " + (", ".join(regressions) or "none"), file=sys.stderr)
    return int(bool(regressions) or any(row.status != "PASS" for row in current.values()))


if __name__ == "__main__":
    sys.exit(main())
