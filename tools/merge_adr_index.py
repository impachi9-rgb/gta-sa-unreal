"""After a merge: resolve the ADR index and number the merged branch's new ADRs.

1. A conflict in docs/adr/README.ru.md where both sides appended rows: each conflict block keeps
   both sides (ours first), the table rows are left in place.
2. Every `docs/adr/new-<slug>.ru.md` the merge brought in gets the next free number, its title,
   links to it and its index row (tools/adr_numbering.py, ADR 0212).

Run it inside the merge, before the commit:

    git merge --no-ff --no-commit <branch>
    python tools/merge_adr_index.py [--dry-run] [--no-number] [path]
    git diff --cached; git commit

It reports ADR numbers used twice; renumber one of each by hand.
"""
import argparse
import re
import sys
from pathlib import Path

from adr_numbering import ROOT, number_new_adrs

BLOCK = re.compile(r"<<<<<<< [^\n]*\n(.*?)=======\n(.*?)>>>>>>> [^\n]*\n", re.S)


def resolve(path: Path, dry_run: bool) -> int:
    text = path.read_bytes().decode("utf-8")
    blocks = len(BLOCK.findall(text))
    merged = BLOCK.sub(lambda m: m.group(1) + m.group(2), text)
    if not dry_run and merged != text:
        path.write_bytes(merged.encode("utf-8"))
    print(f"{path}: {blocks} conflict block(s) resolved by keeping both sides")
    return blocks


def clashes(path: Path) -> list[str]:
    numbers = re.findall(r"^\| \[(\d{4})\]", path.read_bytes().decode("utf-8"), re.M)
    return sorted({n for n in numbers if numbers.count(n) > 1})


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("path", nargs="?", type=Path, default=ROOT / "docs" / "adr" / "README.ru.md")
    parser.add_argument("--dry-run", action="store_true", help="print, change nothing")
    parser.add_argument("--no-number", action="store_true", help="only resolve the index conflict")
    args = parser.parse_args()
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    resolve(args.path, args.dry_run)
    if BLOCK.search(args.path.read_bytes().decode("utf-8")) and not args.dry_run:
        print("conflict markers remain; numbering skipped")
        return 1
    if not args.no_number:
        number_new_adrs(ROOT, args.dry_run)
    twice = clashes(args.path)
    if twice:
        print("ADR numbers used twice, renumber one of each: " + ", ".join(twice))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
