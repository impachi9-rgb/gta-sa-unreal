"""Shows which functions of gta_sa.exe the port's source cites, and which it does not.

Every ported function carries the executable's address in a comment (AGENTS.md). This script
collects those addresses from Source/, maps each to the function that contains it (function
ranges come from the Ghidra analysis, names from gta-reversed) and reports per gta-reversed file
or per class. "Cited" means the address is written somewhere in the port, which is nearly but
not exactly "ported": a comment may also say that a function is left out.

Usage:
  python tools/port_coverage.py                    summary per gta-reversed file
  python tools/port_coverage.py CPad               every named function of a class or file
  python tools/port_coverage.py --missing CCamera  only the functions nothing cites
  python tools/port_coverage.py --where 0x540390   where the port cites a function
"""
import bisect
import json
import os
from pathlib import Path
import re
import sys
from sa_paths import sa_path_or  # noqa: E402

TOOLS = sa_path_or("SA_TOOLS_DIR", Path("SA_TOOLS_DIR-not-set"))
ROOT = Path(__file__).resolve().parent.parent
ADDRESS = re.compile(r"\b0x([0-9A-Fa-f]{6})\b")
TEXT_START, TEXT_END = 0x401000, 0x858000


def load():
    if not (TOOLS / "exe-names.json").exists():
        sys.exit(f"{TOOLS / 'exe-names.json'} not found: port_coverage needs SA_TOOLS_DIR with the sa-exe "
                 "Ghidra analysis (tools/exe_mcp.py). Without it, read functions with tools/exe_disasm.py.")
    names = {int(a): e for a, e in json.loads((TOOLS / "exe-names.json").read_text(encoding="utf-8")).items()}
    ranges_file = TOOLS / "exe-functions.json"
    ranges = sorted(json.loads(ranges_file.read_text(encoding="utf-8"))) if ranges_file.exists() else []
    return names, ranges


def containing(ranges, starts, address):
    """The entry point of the function whose body holds an address, or None."""
    index = bisect.bisect_right(starts, address) - 1
    if index >= 0 and ranges[index][0] <= address <= ranges[index][1]:
        return ranges[index][0]
    return None


def citations(root: Path = ROOT, names=None, ranges=None):
    """Function entry -> list of "file:line" where the port's source writes an address inside it.

    names (address -> {"name", "file", "line"}, tools/exe_names.py) and ranges (sorted (entry, last
    address) pairs) default to the Ghidra analysis in SA_TOOLS_DIR; tools/progress_report.py passes
    data/exe-functions.txt and a gta-reversed checkout instead, where that analysis is missing (CI)."""
    if names is None or ranges is None:
        loaded_names, loaded_ranges = load()
        names = loaded_names if names is None else names
        ranges = loaded_ranges if ranges is None else ranges
    starts = [entry for entry, _ in ranges]
    cited = {}
    for folder in ("Source", "tests"):
        for path in sorted((root / folder).rglob("*")):
            if path.suffix not in (".cpp", ".h"):
                continue
            for number, line in enumerate(path.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
                for match in ADDRESS.finditer(line):
                    address = int(match.group(1), 16)
                    if not TEXT_START <= address < TEXT_END:
                        continue
                    entry = containing(ranges, starts, address)
                    if entry is None:
                        entry = address if address in names else None
                    if entry is not None:
                        cited.setdefault(entry, []).append(f"{path.relative_to(root).as_posix()}:{number}")
    return names, cited


def main() -> int:
    arguments = sys.argv[1:]
    names, cited = citations()
    if arguments[:1] == ["--where"]:
        for place in cited.get(int(arguments[1], 16), []) or ["not cited"]:
            print(place)
        return 0
    only_missing = arguments[:1] == ["--missing"]
    if only_missing:
        arguments = arguments[1:]
    if arguments:
        wanted = arguments[0].lower()
        rows = [(a, e) for a, e in sorted(names.items())
                if e["name"].lower().startswith(wanted + "::") or Path(e["file"]).stem.lower() == wanted]
        done = sum(1 for a, _ in rows if a in cited)
        print(f"{arguments[0]}: {done} of {len(rows)} named functions cited")
        for address, entry in rows:
            places = cited.get(address)
            if only_missing and places:
                continue
            status = places[0] + (f" (+{len(places) - 1})" if places and len(places) > 1 else "") if places else "-"
            print(f"0x{address:X}  {entry['name']:<60} {status}")
        return 0
    files = {}
    for address, entry in names.items():
        total, done = files.get(entry["file"], (0, 0))
        files[entry["file"]] = (total + 1, done + (address in cited))
    unnamed = sum(1 for address in cited if address not in names)
    print(f"{sum(d for _, d in files.values())} of {len(names)} named functions cited; "
          f"{unnamed} cited functions have no gta-reversed name")
    for file, (total, done) in sorted(files.items(), key=lambda item: (-item[1][1], item[0])):
        if done:
            print(f"{done:4d} / {total:4d}  {file}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
