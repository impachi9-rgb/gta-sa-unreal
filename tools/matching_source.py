"""Prints the gtasa-pc-matching source of a function (or the definition of a variable) of
gta_sa.exe 1.0 US.

gtasa-pc-matching (https://github.com/Almamu/gtasa-pc-matching, GPL-3.0) is the first source of
every port (ADR 0181): C++ that compiles back into the executable byte for byte. Its 1.0 compact
addresses are our 1.0 US addresses; data/compact-to-us.txt (tools/compact_map.py) gives each
function's name and source file. This script finds the definition in the local clone,
SA_REFS_DIR/gtasa-pc-matching, with the comment block above it.

Usage:
  python tools/matching_source.py 0x5E8CD0                  the function that holds an address
  python tools/matching_source.py CPed::ProcessControl      by name (exact, else every match)
  python tools/matching_source.py --list CTimer::           the table's entries for a name, no source
Options: --matching DIR (the clone), --context N (comment lines kept above, default 30).
"""
import argparse
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import compact_map  # noqa: E402


def clone() -> Path:
    from sa_paths import sa_path
    return sa_path("SA_REFS_DIR") / "gtasa-pc-matching"


def definition_pattern(name: str) -> re.Pattern:
    """A definition at the start of a line: the qualified name (template arguments of the class
    may be spelled differently in the source) followed by "(", or for a variable "=" / ";" / "[".
    """
    leaf = name.split("::")[-1]
    scopes = [re.escape(re.sub(r"<.*", "", part)) + r"(?:<[^()]*>)?" for part in name.split("::")[:-1]]
    if leaf.startswith("~"):
        leaf_re = "~" + re.escape(leaf[1:])
    elif leaf.startswith("operator"):
        leaf_re = r"operator\s*" + re.escape(leaf[len("operator"):].strip())
    else:
        leaf_re = re.escape(leaf)
    qualified = r"\s*::\s*".join(scopes + [leaf_re])
    return re.compile(r"^(?![ \t]|#|//|/\*|\*)[^;(]*?(?<![\w:])" + qualified + r"\s*(\(|=|;|\[)")


def body_end(lines: list, start: int) -> int:
    """The line after a definition: a function's closing brace at column 0, a variable's ";"."""
    depth, opened = 0, False
    for i in range(start, len(lines)):
        code = re.sub(r"//.*|\"(?:\\.|[^\"\\])*\"|'(?:\\.|[^'\\])*'", "", lines[i])
        depth += code.count("{") - code.count("}")
        opened = opened or "{" in code
        if opened and depth <= 0:
            return i + 1
        if not opened and code.rstrip().endswith(";"):
            return i + 1
    return min(len(lines), start + 200)


def comment_start(lines: list, start: int, context: int) -> int:
    i = start
    while i > 0 and start - i < context and re.match(r"\s*(//|/\*|\*)", lines[i - 1]):
        i -= 1
    return i


def find_definitions(root: Path, entry, context: int = 30) -> list:
    """(path, first line, text) for each definition of entry.name, its own file searched first,
    then the clone's other sources and headers."""
    pattern = definition_pattern(entry.name)
    own = root / entry.unit
    candidates = [own] if own.is_file() else []
    found = []
    for path in candidates + [p for p in sorted((root / "src").rglob("*")) if p.suffix in (".cpp", ".c", ".h", ".hpp")
                              and p != own]:
        try:
            lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
        except OSError:
            continue
        for number, line in enumerate(lines):
            if pattern.search(line):
                first = comment_start(lines, number, context)
                found.append((path, first + 1, "\n".join(lines[first:body_end(lines, number)])))
        if found:  # stop at the first file that has it: the unit itself, as a rule
            break
    return found or find_inline(root, entry, context)


def find_inline(root: Path, entry, context: int = 30) -> list:
    """A member function defined inside its class (GetTaskType() { ... } in a header)."""
    parts = entry.name.split("::")
    if len(parts) < 2:
        return []
    owner = re.sub(r"<.*", "", parts[-2])
    leaf = re.sub(r"<.*", "", parts[-1])
    head = re.compile(r"^\s*(?:template\s*<[^>]*>\s*)?(?:class|struct)\s+(?:\w+\s+)?" + re.escape(owner) + r"\b[^;]*$")
    member = re.compile(r"^\s+[^;=]*?(?<![\w:~])" + re.escape(leaf) + r"\s*\(")
    found = []
    for path in sorted((root / "src").rglob("*")):
        if path.suffix not in (".h", ".hpp", ".cpp"):
            continue
        try:
            lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
        except OSError:
            continue
        for number, line in enumerate(lines):
            if not head.match(line):
                continue
            end = body_end(lines, number)
            for inner in range(number + 1, end):
                if member.match(lines[inner]) and not lines[inner].rstrip().endswith(";"):
                    first = comment_start(lines, inner, context)
                    found.append((path, first + 1, "\n".join(lines[first:body_end(lines, inner)])))
            if found:
                return found
    return found


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("what", help="a 1.0 US address (0x5E8CD0) or a name (CPed::ProcessControl)")
    ap.add_argument("--matching", type=Path, help="the gtasa-pc-matching clone")
    ap.add_argument("--context", type=int, default=30)
    ap.add_argument("--list", action="store_true", help="only list the table's entries")
    args = ap.parse_args()
    address = compact_map.parse_address(args.what)
    if address is not None:
        entry = compact_map.at(address)
        entries = [entry] if entry else []
    else:
        entries = compact_map.find(args.what)
        exact = [e for e in entries if e.name.lower() == args.what.lower()]
        entries = exact or entries
    if not entries:
        print(f"{args.what}: not in data/compact-to-us.txt")
        return 1
    if args.list or (address is None and len(entries) > 1 and not all(e.name == entries[0].name for e in entries)):
        for e in entries[:100]:
            print(e.describe())
        if len(entries) > 100:
            print(f"... {len(entries) - 100} more")
        return 0
    root = args.matching or clone()
    if not (root / "src").is_dir():
        print(f"{root} is not a gtasa-pc-matching clone: git clone https://github.com/Almamu/gtasa-pc-matching there")
        return 2
    status = 0
    for e in entries:
        print(f"// {e.describe()}")
        if e.function and e.us != address and address is not None:
            print(f"// 0x{address:X} is at +0x{address - (e.body or e.us) if e.body and e.body <= address else address - e.us:X} in it")
        found = [] if "`" in e.name else find_definitions(root, e, args.context)
        if not found:
            print(f"// no definition found in the clone (its own file: {e.unit}); a library function, a vtable, "
                  "one the compiler generated or one still in asm/ has none\n")
            status = 1
        for path, first, text in found:
            print(f"// {path.relative_to(root).as_posix()}:{first}")
            print(text + "\n")
    return status


if __name__ == "__main__":
    sys.exit(main())
