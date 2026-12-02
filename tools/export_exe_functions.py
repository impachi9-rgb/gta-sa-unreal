"""Writes data/exe-functions.txt: where each function of gta_sa.exe 1.0 US starts and ends.

The list is what tools/port_coverage.py needs from the Ghidra analysis to map an address the port
cites to the function that contains it. Committed, it lets CI count the port's coverage without
Ghidra (.github/workflows/pages.yml, tools/progress_report.py --exe-functions). It holds
addresses only: no names, no bytes, no values of the game (ADR 0160 says why that is not exe
data, and tools/public_audit.py checks that the file stays that way).

Run on a machine with the analysis (SA_TOOLS_DIR/exe-functions.json, which tools/exe_mcp.py
writes from Ghidra), after the analysis changed:

    python tools/export_exe_functions.py                    writes data/exe-functions.txt
    python tools/export_exe_functions.py --check            exit 1 if the committed file differs
"""
from __future__ import annotations

import argparse
import datetime as dt
import hashlib
import json
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
from sa_paths import sa_path, sa_path_or  # noqa: E402

OUTPUT = ROOT / "data" / "exe-functions.txt"
EXE_HASH = "237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059"


def ranges_from_file(path: pathlib.Path) -> list[tuple[int, int]]:
    """The (entry, last address) pairs of a data/exe-functions.txt, sorted by entry."""
    ranges = []
    for line in path.read_text(encoding="utf-8").splitlines():
        if line.strip() and not line.startswith("#"):
            start, end = line.split()
            ranges.append((int(start, 16), int(end, 16)))
    return sorted(ranges)


def render(ranges: list[tuple[int, int]], analysed: str, ghidra: str) -> str:
    head = [
        "# Functions of gta_sa.exe 1.0 US (SHA-256 " + EXE_HASH + ")",
        f"# as found by the Ghidra analysis of tools/exe_mcp.py ({ghidra}, analysis of {analysed}),",
        f"# exported by tools/export_exe_functions.py on {dt.date.today().isoformat()}.",
        "# One function per line: its entry point and the last address of its body, hexadecimal",
        "# virtual addresses. Addresses only, no names, bytes or values of the game (ADR 0160).",
        f"# {len(ranges)} functions.",
    ]
    return "\n".join(head + [f"{start:08X} {end:08X}" for start, end in ranges]) + "\n"


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--check", action="store_true", help="only compare the addresses with the committed file")
    args = ap.parse_args()
    tools = sa_path("SA_TOOLS_DIR")
    source = tools / "exe-functions.json"
    if not source.exists():
        sys.exit(f"{source} not found: run the sa-exe analysis (tools/exe_mcp.py) first")
    exe = sa_path_or("SA_EXE")
    if exe and exe.exists():
        digest = hashlib.sha256(exe.read_bytes()).hexdigest()
        if digest != EXE_HASH:
            sys.exit(f"{exe} is not gta_sa.exe 1.0 US (SHA-256 {digest})")
    ranges = sorted({(int(a), int(b)) for a, b in json.loads(source.read_text(encoding="utf-8"))})
    if any(end < start for start, end in ranges):
        sys.exit("a function ends before it starts; the analysis is broken")
    if args.check:
        same = OUTPUT.exists() and ranges_from_file(OUTPUT) == ranges
        print("data/exe-functions.txt matches the analysis" if same else "data/exe-functions.txt differs")
        return 0 if same else 1
    analysed = dt.date.fromtimestamp(source.stat().st_mtime).isoformat()
    ghidra = next((p.name.removesuffix("_PUBLIC").replace("_", " ").capitalize()
                   for p in sorted(tools.glob("ghidra_*")) if p.is_dir()), "Ghidra")
    OUTPUT.parent.mkdir(parents=True, exist_ok=True)
    OUTPUT.write_text(render(ranges, analysed, ghidra), encoding="utf-8", newline="\n")
    print(f"{len(ranges)} functions -> {OUTPUT.relative_to(ROOT).as_posix()}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
