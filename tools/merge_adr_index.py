"""Resolve a merge conflict in docs/adr/README.ru.md where both sides appended rows.

Each conflict block keeps both sides (ours first), then the table rows are left in place.
Run it after `git merge` stops on the ADR index, check the output, then `git add`.

    python tools/merge_adr_index.py [path]
"""
import re
import sys

PATH = sys.argv[1] if len(sys.argv) > 1 else "docs/adr/README.ru.md"
BLOCK = re.compile(r"<<<<<<< [^\n]*\n(.*?)=======\n(.*?)>>>>>>> [^\n]*\n", re.S)


def main() -> int:
    with open(PATH, encoding="utf-8", newline="") as f:
        text = f.read()
    blocks = len(BLOCK.findall(text))
    merged = BLOCK.sub(lambda m: m.group(1) + m.group(2), text)
    numbers = re.findall(r"^\| \[(\d{4})\]", merged, re.M)
    clashes = sorted({n for n in numbers if numbers.count(n) > 1})
    with open(PATH, "w", encoding="utf-8", newline="") as f:
        f.write(merged)
    print(f"{PATH}: {blocks} conflict block(s) resolved by keeping both sides")
    if clashes:
        print("ADR numbers used twice, renumber one of each: " + ", ".join(clashes))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
