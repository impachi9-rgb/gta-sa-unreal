"""Picks the scenarios of tools/scenarios.json that cover a set of changed files.

A scenario is picked when
  - it is in the smoke set ("smoke": true), always;
  - one of its "covers" globs matches a changed file (fnmatch on the repository-relative path with
    forward slashes, case-insensitive; '*' also crosses '/', so "Source/*Fight*" matches any file
    under Source whose path contains "Fight");
  - its own entry in tools/scenarios.json is new, or its args, seconds, expect or forbid differ from
    the base's.
The changed files are those of `git diff --name-only <base>...HEAD` plus the uncommitted ones, or
the files given on the command line.

    python tools/select_scenarios.py                     names, one per line (the base is main)
    python tools/select_scenarios.py --base origin/main
    python tools/select_scenarios.py Source/SaGameCore/Private/Fight.cpp
    python tools/select_scenarios.py --why               each name with the reason it was picked

tools/run_scenarios.ps1 -Changed runs what this prints.
"""
import argparse
import fnmatch
import json
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parent.parent
PATH = "tools/scenarios.json"
# What a run depends on; a change in "kind", "smoke" or "covers" alone picks nothing.
RUN_KEYS = ("args", "seconds", "expect", "forbid")


def git(*args):
    return subprocess.run(["git", "-C", str(ROOT), *args], capture_output=True, text=True, encoding="utf-8")


def changed_files(base):
    files = set()
    committed = git("diff", "--name-only", f"{base}...HEAD")
    if committed.returncode != 0:
        sys.exit(f"git diff {base}...HEAD failed: {committed.stderr.strip()}")
    files.update(committed.stdout.split("\n"))
    files.update(git("diff", "--name-only", "HEAD").stdout.split("\n"))
    files.update(git("ls-files", "--others", "--exclude-standard").stdout.split("\n"))
    return sorted(f for f in files if f)


def base_scenarios(base):
    shown = git("show", f"{base}:{PATH}")
    if shown.returncode != 0:
        return {}
    return {s["name"]: s for s in json.loads(shown.stdout)["scenarios"]}


def select(scenarios, files, base_entries=None):
    """Returns [(name, reason)] in the order of the scenarios."""
    lowered = [f.replace("\\", "/").lower() for f in files]
    picked = []
    for scenario in scenarios:
        reason = None
        if scenario.get("smoke"):
            reason = "smoke"
        else:
            for glob in scenario.get("covers", []):
                hit = next((f for f in lowered if fnmatch.fnmatchcase(f, glob.lower())), None)
                if hit:
                    reason = f"{glob} matches {hit}"
                    break
        if reason is None and base_entries is not None:
            old = base_entries.get(scenario["name"])
            if old is None:
                reason = "new scenario"
            elif any(old.get(key) != scenario.get(key) for key in RUN_KEYS):
                reason = "scenario changed"
        if reason:
            picked.append((scenario["name"], reason))
    return picked


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("files", nargs="*", help="changed files (default: from git against --base)")
    parser.add_argument("--base", default="main")
    parser.add_argument("--why", action="store_true", help="print the reason beside each name")
    args = parser.parse_args()
    scenarios = json.loads((ROOT / PATH).read_text(encoding="utf-8"))["scenarios"]
    if args.files:
        files, entries = args.files, None
    else:
        files = changed_files(args.base)
        entries = base_scenarios(args.base) if PATH in files else None
    picked = select(scenarios, files, entries)
    for name, reason in picked:
        print(f"{name}\t{reason}" if args.why else name)
    print(f"{len(picked)} of {len(scenarios)} scenarios for {len(files)} changed files", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
