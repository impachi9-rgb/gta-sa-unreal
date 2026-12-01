"""Compares two converted content folders file by file (relative path, size, SHA-256).

    python tools/compare_content.py <reference content> <new content> [--list N] [--json out.json]

Prints how many files are equal, differ, or exist on one side only, grouped by the first two
path components, with up to N example paths per group (default 10). Both folders are only read.
Used to check that tools/setup_content.ps1 reproduces an existing conversion (docs/bootstrap.md,
"Step 0"). Exit code 0 when the trees are identical, 1 otherwise.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import sys
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path


def list_files(root: Path) -> dict[str, int]:
    files: dict[str, int] = {}
    for folder, _, names in os.walk(root):
        for name in names:
            path = Path(folder, name)
            files[path.relative_to(root).as_posix()] = path.stat().st_size
    return files


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def group(path: str) -> str:
    parts = path.split("/")
    return "/".join(parts[:2]) if len(parts) > 2 else parts[0] if len(parts) > 1 else "."


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("reference", type=Path)
    parser.add_argument("new", type=Path)
    parser.add_argument("--list", type=int, default=10, help="example paths per group")
    parser.add_argument("--json", type=Path, help="write every differing path here")
    args = parser.parse_args()

    ref, new = list_files(args.reference), list_files(args.new)
    only_ref = sorted(set(ref) - set(new))
    only_new = sorted(set(new) - set(ref))
    common = sorted(set(ref) & set(new))
    sized = [p for p in common if ref[p] != new[p]]
    same_size = [p for p in common if ref[p] == new[p]]

    def pair(p: str) -> tuple[str, bool]:
        return p, sha256(args.reference / p) == sha256(args.new / p)

    with ThreadPoolExecutor(max_workers=8) as pool:
        hashed = list(pool.map(pair, same_size))
    content_differs = [p for p, equal in hashed if not equal]
    differs = sorted(sized + content_differs)
    equal = len(common) - len(differs)

    print(f"reference: {args.reference} ({len(ref)} files)")
    print(f"new:       {args.new} ({len(new)} files)")
    print(f"equal {equal}, differ {len(differs)} ({len(sized)} by size), "
          f"only in reference {len(only_ref)}, only in new {len(only_new)}")
    for title, paths in (("differ", differs), ("only in reference", only_ref), ("only in new", only_new)):
        groups: dict[str, list[str]] = defaultdict(list)
        for p in paths:
            groups[group(p)].append(p)
        for key in sorted(groups):
            print(f"  {title}: {key}: {len(groups[key])}")
            for p in groups[key][: args.list]:
                note = f" ({ref[p]} -> {new[p]} bytes)" if p in ref and p in new else ""
                print(f"      {p}{note}")
    if args.json:
        args.json.write_text(json.dumps({"differ": differs, "only_reference": only_ref,
                                         "only_new": only_new}, indent=1), encoding="utf-8")
    return 0 if not (differs or only_ref or only_new) else 1


if __name__ == "__main__":
    sys.exit(main())
