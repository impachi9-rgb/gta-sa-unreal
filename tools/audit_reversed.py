import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import subprocess


def audit(root: Path) -> dict:
    revision = subprocess.check_output(["git", "-C", str(root), "rev-parse", "HEAD"], text=True).strip()
    dirty = subprocess.check_output(["git", "-C", str(root), "status", "--porcelain"], text=True)
    hooks_bytes = (root / "docs/hooks.json").read_bytes()
    hooks = json.loads(hooks_bytes)
    missing = Counter(hook["Category"] for hook in hooks if not hook["IsReversed"])
    patterns = {
        "fixed_storage": r"\bStaticRef\s*<",
        "original_call": r"\bplugin::Call\w*\s*<",
        "layout_assertion": r"\bVALIDATE_(?:SIZE|OFFSET)\s*\(",
    }
    files = []
    for path in sorted((root / "source").rglob("*")):
        if path.suffix not in (".cpp", ".h"):
            continue
        source = path.read_text(encoding="utf-8", errors="replace")
        counts = {name: len(re.findall(pattern, source)) for name, pattern in patterns.items()}
        if any(counts.values()):
            files.append({"path": path.relative_to(root).as_posix(), **counts})
    return {"revision": revision, "worktree_clean": not dirty,
            "hooks_sha256": hashlib.sha256(hooks_bytes).hexdigest(),
            "registered_functions": len(hooks), "reversed_functions": sum(h["IsReversed"] for h in hooks),
            "remaining_functions": sum(missing.values()), "remaining_by_category": dict(missing.most_common()),
            "lexical_occurrences": {name: sum(file[name] for file in files) for name in patterns},
            "files": files,
            "limits": "Lexical search includes comments and inactive code; it is not a call graph, completeness or effort estimate."}


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    report = audit(args.source.resolve())
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8", newline="\n")
    print(json.dumps({key: report[key] for key in ("revision", "worktree_clean", "registered_functions",
                     "reversed_functions", "remaining_functions", "lexical_occurrences")}, indent=2))

