"""Give each new ADR of a merged branch its number and its line in the ADR index.

Outside contributors name a new decision record `docs/adr/new-<slug>.ru.md` and leave
`docs/adr/README.ru.md` alone (ADR 0212), so parallel pull requests never fight over the next
number. After merging such a branch the maintainer runs this tool (tools/merge_adr_index.py runs
it too); for each `new-*.md` in docs/adr, in the order of their slugs, it

  - takes the next free number (one above the highest in the folder and in the index),
  - renames the file to `NNNN-<slug>.ru.md` (`git mv` inside a work tree),
  - rewrites its title line to `# ADR NNNN: <title>`,
  - replaces links and mentions in every tracked text file: `new-<slug>.ru.md` becomes
    `NNNN-<slug>.ru.md`, `ADR new-<slug>` becomes `ADR NNNN`,
  - appends the index row: title, status (the record's **Статус:** line) and how to switch back
    (the backticked options of its "Как вернуть" section, else that section's first sentence).

    python tools/adr_numbering.py            number every new-*.md
    python tools/adr_numbering.py --dry-run  print what it would do, change nothing

Run it inside an unfinished merge (`git merge --no-ff --no-commit <branch>`) so the numbering is
part of the merge commit, then check `git diff --cached` and commit.
"""
from __future__ import annotations

import argparse
from dataclasses import dataclass
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parent.parent
NEW_FILE = re.compile(r"^new-([a-z0-9][a-z0-9-]*?)((?:\.[a-z]{2})?\.md)$")
NUMBERED_FILE = re.compile(r"^(\d{4})-")
INDEX_ROW = re.compile(r"^\| \[(\d{4})\]")
TITLE = re.compile(r"^#\s+(?:ADR\s+[^:\n]*:\s*)?(.+?)\s*$")
STATUS = re.compile(r"^\s*-?\s*\*\*Статус:\*\*\s*(.+?)\s*$", re.M)
SWITCH_BACK = re.compile(r"^##\s+(?:Как вернуть|How to switch back)[^\n]*\n(.*?)(?=^##\s|\Z)", re.M | re.S)
BACKTICKS = re.compile(r"`([^`\n]+)`")
TEXT_SUFFIXES = {".md", ".txt", ".py", ".ps1", ".cmake", ".cpp", ".h", ".inc", ".json", ".yml",
                 ".yaml", ".cs", ".ini", ".html", ".js"}


@dataclass
class NewAdr:
    path: Path
    slug: str
    suffix: str
    number: int = 0

    @property
    def old_name(self) -> str:
        return self.path.name

    @property
    def new_name(self) -> str:
        return f"{self.number:04d}-{self.slug}{self.suffix}"


def highest_number(adr_dir: Path, index_text: str) -> int:
    numbers = [int(m.group(1)) for p in adr_dir.iterdir() if (m := NUMBERED_FILE.match(p.name))]
    numbers += [int(m.group(1)) for line in index_text.splitlines() if (m := INDEX_ROW.match(line))]
    return max(numbers, default=0)


def find_new(adr_dir: Path) -> list[NewAdr]:
    found = []
    for path in sorted(adr_dir.iterdir()):
        m = NEW_FILE.match(path.name)
        if m and path.is_file():
            found.append(NewAdr(path, m.group(1), m.group(2)))
    return found


def read(path: Path) -> str:
    """The text as stored (line endings kept)."""
    return path.read_bytes().decode("utf-8")


def cell(text: str) -> str:
    return " ".join(text.split()).replace("|", "\\|")


def index_row(adr: NewAdr, text: str) -> str:
    lines = text.splitlines()
    title = TITLE.match(lines[0]).group(1) if lines and TITLE.match(lines[0]) else adr.slug
    status_match = STATUS.search(text)
    status = status_match.group(1).rstrip(".") if status_match else "предложено"
    switch = "—"
    section = SWITCH_BACK.search(text)
    if section:
        body = section.group(1).strip()
        options = list(dict.fromkeys(BACKTICKS.findall(body)))
        if options:
            switch = ", ".join(f"`{o}`" for o in options[:4])
        elif body:
            sentence = re.split(r"(?<=[.!?])\s", " ".join(body.split()), maxsplit=1)[0]
            switch = sentence if len(sentence) <= 120 else sentence[:117].rstrip() + "…"
    return f"| [{adr.number:04d}]({adr.new_name}) | {cell(title)} | {cell(status)} | {cell(switch)} |"


def retitle(adr: NewAdr, text: str) -> str:
    lines = text.split("\n")
    m = TITLE.match(lines[0]) if lines else None
    title = m.group(1) if m else adr.slug
    heading = f"# ADR {adr.number:04d}: {title}"
    if m:
        lines[0] = heading
    else:
        lines.insert(0, heading)
        lines.insert(1, "")
    return "\n".join(lines)


def tracked_files(root: Path) -> list[Path]:
    try:
        out = subprocess.run(["git", "-C", str(root), "ls-files", "-z"], capture_output=True,
                             check=True).stdout.decode("utf-8", "replace")
        return [root / p for p in out.split("\0") if p]
    except (OSError, subprocess.CalledProcessError):
        return [p for p in root.rglob("*") if p.is_file() and ".git" not in p.parts]


def mention_rewriter(adrs: list[NewAdr]):
    rules = []
    for adr in adrs:
        stem = re.escape(f"new-{adr.slug}")
        rules.append((re.compile(stem + re.escape(adr.suffix) + r"(?![\w.-])"), adr.new_name))
        rules.append((re.compile(r"\bADR\s+" + stem + r"(?![\w-])"), f"ADR {adr.number:04d}"))

    def rewrite(text: str) -> str:
        for pattern, replacement in rules:
            text = pattern.sub(replacement, text)
        return text
    return rewrite


def in_git(root: Path) -> bool:
    return subprocess.run(["git", "-C", str(root), "rev-parse", "--is-inside-work-tree"],
                          capture_output=True).returncode == 0


def number_new_adrs(root: Path = ROOT, dry_run: bool = False, log=print) -> list[NewAdr]:
    """Number every docs/adr/new-*.md under root; returns what was (or would be) numbered."""
    adr_dir = root / "docs" / "adr"
    index = adr_dir / "README.ru.md"
    index_text = read(index)
    adrs = find_new(adr_dir)
    if not adrs:
        log("no docs/adr/new-*.md to number")
        return []
    number = highest_number(adr_dir, index_text)
    for adr in adrs:
        number += 1
        adr.number = number
        if (adr_dir / adr.new_name).exists():
            raise FileExistsError(f"{adr.new_name} already exists")
        log(f"{adr.old_name} -> {adr.new_name}")
    rows = [index_row(adr, read(adr.path)) for adr in adrs]
    rewrite = mention_rewriter(adrs)
    changed = []
    for path in tracked_files(root):
        if path.suffix.lower() not in TEXT_SUFFIXES or not path.is_file():
            continue
        if path.parent == adr_dir and NEW_FILE.match(path.name):
            continue
        try:
            text = read(path)
        except UnicodeDecodeError:
            continue
        new_text = rewrite(text)
        if new_text != text:
            changed.append(path)
            if not dry_run:
                path.write_bytes(new_text.encode("utf-8"))
    for path in changed:
        log(f"  links fixed in {path.relative_to(root).as_posix()}")
    for row in rows:
        log(f"  index: {row}")
    if dry_run:
        return adrs

    git = in_git(root)
    for adr in adrs:
        text = rewrite(retitle(adr, read(adr.path)))
        target = adr_dir / adr.new_name
        if git and subprocess.run(["git", "-C", str(root), "ls-files", "--error-unmatch",
                                   str(adr.path)], capture_output=True).returncode == 0:
            subprocess.run(["git", "-C", str(root), "mv", str(adr.path), str(target)], check=True)
        else:
            adr.path.rename(target)
        target.write_bytes(text.encode("utf-8"))
        if git:
            subprocess.run(["git", "-C", str(root), "add", str(target)], check=True)

    index_text = read(index)   # the rewrite pass may have touched it
    lines = index_text.split("\n")
    last = max((i for i, line in enumerate(lines) if INDEX_ROW.match(line)), default=None)
    if last is None:
        lines += rows
    else:
        lines[last + 1:last + 1] = rows
    index.write_bytes("\n".join(lines).encode("utf-8"))
    if git:
        subprocess.run(["git", "-C", str(root), "add", str(index), *map(str, changed)], check=True)
    return adrs


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--dry-run", action="store_true", help="print the plan, change nothing")
    parser.add_argument("--root", type=Path, default=ROOT, help=argparse.SUPPRESS)
    args = parser.parse_args(argv)
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    number_new_adrs(args.root, args.dry_run)
    return 0


if __name__ == "__main__":
    sys.exit(main())
