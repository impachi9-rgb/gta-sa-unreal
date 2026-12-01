"""Resolves a merge conflict in tools/scenarios.json by taking the union of both sides.

Every feature branch appends its scenarios at the end of the list, so two merges in a row conflict
there. This keeps "ours" (HEAD) in order and appends each scenario of "theirs" (MERGE_HEAD) whose
name HEAD does not have; a scenario both sides changed keeps HEAD's version and is reported.

Usage (during a conflicted merge): python tools/merge_scenarios.py && git add tools/scenarios.json
"""
import json
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parent.parent
PATH = "tools/scenarios.json"


def side(ref):
    text = subprocess.check_output(["git", "-C", str(ROOT), "show", f"{ref}:{PATH}"], text=True, encoding="utf-8")
    return json.loads(text)


def main() -> int:
    ours, theirs = side("HEAD"), side("MERGE_HEAD")
    names = {scenario["name"]: scenario for scenario in ours["scenarios"]}
    added = []
    for scenario in theirs["scenarios"]:
        mine = names.get(scenario["name"])
        if mine is None:
            ours["scenarios"].append(scenario)
            added.append(scenario["name"])
        elif mine != scenario:
            print(f"kept HEAD's version of {scenario['name']} (both sides changed it)")
    (ROOT / PATH).write_text(json.dumps(ours, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"added from MERGE_HEAD: {', '.join(added) or 'nothing'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
