"""Builds an address -> name index of gta_sa.exe 1.0 US from a gta-reversed checkout.

gta-reversed is a name map for this project, never a source of behaviour: the index tells an
agent what a function at an address is called there and which file to open beside the
executable. It reads the hook registrations (`RH_ScopedInstall(Name, 0x...)` and its variants
under `RH_ScopedClass(CClass)`) and the `// 0x...` comments above definitions.

--find looks first in gtasa-pc-matching's names (data/compact-to-us.txt, tools/compact_map.py;
the first source of every port, ADR 0181), then in this index.

Usage: python tools/exe_names.py <gta-reversed> [output.json]
       python tools/exe_names.py --find <text or 0xADDRESS> [index.json]
"""
import json
import os
from pathlib import Path
import re
import sys
from sa_paths import sa_path  # noqa: E402


def default_index() -> Path:
    """Beside the Ghidra project, not in the checkout: every worktree and tools/exe_mcp.py share it.
    Looked up only when needed, so build() runs where SA_TOOLS_DIR is not set (CI)."""
    return sa_path("SA_TOOLS_DIR") / "exe-names.json"

CLASS = re.compile(r"RH_Scoped(?:Virtual)?Class\(\s*(\w+)")
NAMESPACE = re.compile(r"RH_ScopedNamespace(?:Name)?\(\s*\"?(\w+)")
INSTALL = re.compile(r"RH_Scoped\w*Install\w*\(\s*(\w+)\s*,(?:\s*\"[^\"]*\"\s*,)?\s*(0x[0-9A-Fa-f]{5,8})")
COMMENT = re.compile(r"^\s*//\s*(0x[0-9A-Fa-f]{6,8})\s*$")
DEFINITION = re.compile(r"([A-Za-z_]\w*(?:::~?\w+)+|\b[A-Za-z_]\w+)\s*\([^;{]*\)?[^;]*$")


def build(root: Path) -> dict:
    names = {}
    for path in sorted((root / "source").rglob("*.cpp")) + sorted((root / "source").rglob("*.h")):
        try:
            lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
        except OSError:
            continue
        relative = path.relative_to(root).as_posix()
        scope = ""
        pending = None
        for number, line in enumerate(lines, 1):
            found = CLASS.search(line) or NAMESPACE.search(line)
            if found:
                scope = found.group(1)
            found = INSTALL.search(line)
            if found:
                address = int(found.group(2), 16)
                name = f"{scope}::{found.group(1)}" if scope else found.group(1)
                names.setdefault(address, {"name": name, "file": relative, "line": number})
                continue
            found = COMMENT.match(line)
            if found:
                pending = int(found.group(1), 16)
                continue
            if pending is not None and line.strip():
                found = DEFINITION.search(line)
                if found and "::" in found.group(1):
                    entry = names.setdefault(pending, {"name": found.group(1), "file": relative, "line": number})
                    # The definition is the better place to read than the registration.
                    entry["file"], entry["line"] = relative, number
                pending = None
    return names


def main() -> int:
    arguments = sys.argv[1:]
    if not arguments:
        print(__doc__)
        return 2
    if arguments[0] == "--find":
        text = arguments[1]
        try:
            wanted = str(int(text, 16)) if text.lower().startswith("0x") else None
        except ValueError:
            wanted = None
        # gtasa-pc-matching first (ADR 0181): its names come from the committed
        # data/compact-to-us.txt, so they are there without SA_TOOLS_DIR.
        import compact_map
        if wanted is not None:
            entry = compact_map.at(int(wanted))
            matching = [entry] if entry else []
        else:
            matching = compact_map.find(text)
        for entry in matching[:200]:
            print(entry.describe())
        if len(matching) > 200:
            print(f"... {len(matching) - 200} more gtasa-pc-matching names")
        index_path = Path(arguments[2]) if len(arguments) > 2 else None
        if index_path is None:
            try:
                index_path = default_index()
            except (KeyError, SystemExit, OSError):
                index_path = None
        if index_path is None or not index_path.exists():
            print("(no gta-reversed index: build it with python tools/exe_names.py <gta-reversed>)")
            return 0
        index = json.loads(index_path.read_text(encoding="utf-8"))
        for address, entry in index.items():
            if address == wanted or (wanted is None and text.lower() in entry["name"].lower()):
                print(f"0x{int(address):X}  {entry['name']}  [gta-reversed {entry['file']}:{entry['line']}]")
        return 0
    root = Path(arguments[0])
    output = Path(arguments[1]) if len(arguments) > 1 else default_index()
    # An option or a folder that is not a gta-reversed checkout must not replace the shared
    # index with an empty one ("--help" once did).
    if arguments[0].startswith("-") or not (root / "source").is_dir():
        print(__doc__)
        return 2
    names = build(root)
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps({str(a): e for a, e in sorted(names.items())}, indent=0), encoding="utf-8")
    print(f"{len(names)} addresses -> {output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
