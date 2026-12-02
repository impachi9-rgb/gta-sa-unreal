"""Maps gtasa-pc-matching's functions and data (the 1.0 compact exe) to gta_sa.exe 1.0 US.

gtasa-pc-matching (https://github.com/Almamu/gtasa-pc-matching, GPL-3.0; ADR 0181) decompiles the
1.0 compact executable byte for byte. Our gta_sa.exe 1.0 US (SHA-256 237dcd1b...e0e059) is the
cracked exe the compact one was made from: its first seven PE sections are the compact exe's
(same addresses, sizes and file offsets, checked against the clone's config/pe-header.bin), plus
the crack's own: a second .text/.data pair of SecuROM's and .HOODLUM. The crack moved 500
functions into .HOODLUM, leaving a jmp at the original entry, and patched single instructions of
707 more (the clone's config/rewritten.csv); the compact exe has all of them back in place.

So a compact address is the 1.0 US address of the same function or datum. This script does not
take that on trust: it checks every function of the clone's config/functions.csv against our
exe's bytes, by recursive-descent disassembly from the entry within the function's slot:

  same     decodes from the entry, and every direct call or jump that leaves the slot lands on
           the entry of a listed function (or in .HOODLUM, an import thunk or _TEXT_HA);
  patched  the same, for a function config/rewritten.csv lists as patched, with the ranges the
           crack replaced by a jmp to a stub skipped (our bytes differ there by design);
  moved    our exe has `jmp rel32` into .HOODLUM at the entry: the body column gives where the
           code is in our exe (the jmp stub keeps the entry address);
  and, as evidence independent of the clone that a function starts at that address in our exe:
  a direct call or jump to it from elsewhere, its address taken in code (an immediate) or stored
  in .rdata/.data (vtables, callback tables), or a function start of our Ghidra analysis
  (data/exe-functions.txt). A function with neither mark has passed both.
  "?" after the kind: the bytes check passed but nothing in our exe refers to the entry (mostly
       code nothing calls: the linker kept it); its address rests on the section layout alone.
  "!" after the kind: the bytes check failed (a call or jump to the middle of another function,
       an undecodable byte; the CRT's hand-written routines with shared tails), worth a look.
  --self-test shifts our side by 1, 16 or 4096 bytes: then only 0.1-7 % of the functions pass,
  which is what a wrong mapping looks like.

Data (config/data) has no code to check; it is listed when its section is one of the seven the
header check confirmed. Names come from the clone's MSVC symbols (config/matched, config/data),
undecorated with dbghelp, or from config/functions.csv where a function has no symbol.

Usage:
  python tools/compact_map.py [--matching DIR] [--exe PATH] [--out data/compact-to-us.txt]
      builds the table (needs the clone, our exe, pefile and capstone; Windows for dbghelp)
  python tools/compact_map.py --find <0xUS-address | text>
      looks an address or a name up in the committed table (needs nothing else)

Table format (data/compact-to-us.txt, one line per function or datum):
  COMPACT US SIZE KIND BODY UNIT NAME
  hexadecimal addresses of eight digits, SIZE hexadecimal (the slot, padding included), KIND as
  above or "data", BODY the .HOODLUM address of a moved function or "-", UNIT the clone's source
  file (src/...) or its library unit, NAME the rest of the line.
"""
import argparse
import bisect
import csv
import os
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parent.parent
TABLE = ROOT / "data" / "compact-to-us.txt"
LINE = re.compile(r"([0-9A-F]{8}) ([0-9A-F]{8}) ([0-9A-F]{1,8}) ((?:same|patched|moved)[?!]?|data) "
                  r"([0-9A-F]{8}|-) (\S+) (.+)")
COMPACT_SECTIONS = 7
KINDS = ("same", "patched", "moved")
EXE_SHA256 = "237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059"


# --- reading the committed table ---------------------------------------------------------------

class Entry:
    __slots__ = ("compact", "us", "size", "kind", "body", "unit", "name")

    def __init__(self, compact, us, size, kind, body, unit, name):
        self.compact, self.us, self.size, self.kind = compact, us, size, kind
        self.body, self.unit, self.name = body, unit, name

    @property
    def function(self) -> bool:
        return self.kind != "data"

    def describe(self) -> str:
        body = f", code at 0x{self.body:X} in .HOODLUM" if self.body else ""
        return f"0x{self.us:X}  {self.name}  [gtasa-pc-matching {self.unit}; {self.kind}{body}]"


_cache = {}


def load(path: Path = TABLE) -> list:
    """The committed table as a list of Entry, sorted by 1.0 US address; [] if it is missing."""
    key = str(path)
    if key not in _cache:
        entries = []
        if Path(path).exists():
            for line in Path(path).read_text(encoding="utf-8").splitlines():
                m = LINE.fullmatch(line)
                if m:
                    entries.append(Entry(int(m[1], 16), int(m[2], 16), int(m[3], 16), m[4],
                                         int(m[5], 16) if m[5] != "-" else 0, m[6], m[7]))
        entries.sort(key=lambda e: e.us)
        _cache[key] = entries
    return _cache[key]


def _index(path: Path = TABLE) -> dict:
    key = ("index", str(path))
    if key not in _cache:
        code = [e for e in load(path) if e.function]
        bodies = sorted((e for e in code if e.body), key=lambda e: e.body)
        _cache[key] = {"code": code, "starts": [e.us for e in code], "by_entry": {e.us: e for e in code},
                       "bodies": bodies, "body_starts": [e.body for e in bodies]}
    return _cache[key]


def functions(path: Path = TABLE) -> dict:
    """1.0 US entry -> Entry, functions only."""
    return _index(path)["by_entry"]


def containing(address: int, path: Path = TABLE):
    """The function whose slot (or whose .HOODLUM body) holds a 1.0 US address, or None."""
    index = _index(path)
    for entries, starts, start in ((index["code"], index["starts"], lambda e: e.us),
                                   (index["bodies"], index["body_starts"], lambda e: e.body)):
        i = bisect.bisect_right(starts, address) - 1
        if i >= 0 and start(entries[i]) <= address < start(entries[i]) + entries[i].size:
            return entries[i]
    return None


def at(address: int, path: Path = TABLE):
    """The function or datum that starts at, or holds, a 1.0 US address."""
    entry = containing(address, path)
    if entry:
        return entry
    data = [e for e in load(path) if not e.function]
    exact = [e for e in data if e.us == address]
    if exact:
        return min(exact, key=lambda e: e.size)  # a placed variable before the block it is in
    blocks = [e for e in data if e.size and e.us <= address < e.us + e.size]
    return min(blocks, key=lambda e: e.size) if blocks else None


def find(text: str, path: Path = TABLE, data: bool = True) -> list:
    """Entries whose name contains a text (case ignored); an exact name first."""
    wanted = text.lower()
    found = [e for e in load(path) if wanted in e.name.lower() and (data or e.function)]
    found.sort(key=lambda e: (e.name.lower() != wanted, not e.function, e.us))
    return found


def parse_address(text: str):
    try:
        return int(text, 16) if re.fullmatch(r"(0x)?[0-9A-Fa-f]{5,8}", text) else None
    except ValueError:
        return None


# --- building the table --------------------------------------------------------------------------

def undecorate(symbol: str) -> str:
    """An MSVC symbol's qualified name without its signature (dbghelp's UNDNAME_NAME_ONLY)."""
    initializer = re.fullmatch(r"_?\$E(d?)\[(.+)\]", symbol)
    if initializer:
        what = "atexit destructor" if initializer.group(1) else "initializer"
        return f"`dynamic {what} for '{undecorate(initializer.group(2))}''"
    if symbol.startswith("?"):
        try:
            import ctypes
            buffer = ctypes.create_string_buffer(2048)
            if ctypes.windll.dbghelp.UnDecorateSymbolName(symbol.encode(), buffer, 2048, 0x1000):
                # a function's static local (?lastTickTime) keeps dbghelp's leading "?"
                return buffer.value.decode().lstrip("?") or symbol
        except (AttributeError, OSError):
            pass
        return symbol
    name = symbol[1:] if symbol[:1] in "_@" else symbol
    return re.sub(r"@\d+$", "", name)


def itanium(name: str) -> str:
    """config/functions.csv's names are Itanium-mangled without the leading underscore
    (ZN4CPed14ProcessControlEv): this gives the qualified name, or the text unchanged."""
    m = re.match(r"Z(N?)(K?)", name)
    if not m or not (name[1:2] == "N" or name[1:2].isdigit()):
        return name
    i, parts = len(m.group(0)), []
    while i < len(name):
        c = name[i]
        if c.isdigit():
            j = i
            while j < len(name) and name[j].isdigit():
                j += 1
            n = int(name[i:j])
            parts.append(name[j:j + n])
            i = j + n
        elif c in "CD" and i + 1 < len(name) and name[i + 1].isdigit() and parts:
            parts.append(("~" if c == "D" else "") + re.sub(r"<.*", "", parts[-1]))
            i += 2
        elif c == "I" and parts:  # template arguments: kept out of the name
            depth, i = 1, i + 1
            while i < len(name) and depth:
                depth += {"I": 1, "E": -1}.get(name[i], 0)
                i += 1
            parts[-1] += "<>"
        else:
            break
        if not m.group(1):
            break
    return "::".join(parts) if parts else name


def read_csv(path: Path):
    with open(path, newline="", encoding="utf-8") as f:
        yield from csv.DictReader(f)


def build(matching: Path, exe: Path, shift: int = 0) -> tuple:
    """The table's rows, the counts per kind and the functions the check did not confirm.
    shift moves our side's addresses by a few bytes, for --self-test: a wrong mapping."""
    import hashlib
    import pefile
    from capstone import CS_ARCH_X86, CS_MODE_32, Cs, CS_GRP_CALL, CS_GRP_JUMP, CS_GRP_RET
    from capstone.x86 import X86_OP_IMM

    data = exe.read_bytes()
    digest = hashlib.sha256(data).hexdigest()
    if digest != EXE_SHA256:
        sys.exit(f"{exe} is not gta_sa.exe 1.0 US (sha256 {digest})")
    pe = pefile.PE(data=data, fast_load=True)
    header = pefile.PE(str(matching / "config" / "pe-header.bin"), fast_load=True)

    def layout(p, count):
        return [(s.Name.rstrip(b"\0"), s.VirtualAddress, s.Misc_VirtualSize, s.PointerToRawData, s.SizeOfRawData)
                for s in p.sections[:count]]
    if len(header.sections) != COMPACT_SECTIONS or layout(pe, COMPACT_SECTIONS) != layout(header, COMPACT_SECTIONS):
        sys.exit("the compact exe's sections are not our exe's first seven: the mapping is not the identity")
    base = pe.OPTIONAL_HEADER.ImageBase
    sections = {s.Name.rstrip(b"\0"): s for s in pe.sections}
    hoodlum = sections[b".HOODLUM"]
    hood_lo, hood_hi = base + hoodlum.VirtualAddress, base + hoodlum.VirtualAddress + hoodlum.Misc_VirtualSize
    compact_lo = base + pe.sections[0].VirtualAddress
    compact_hi = base + pe.sections[COMPACT_SECTIONS - 1].VirtualAddress + pe.sections[COMPACT_SECTIONS - 1].Misc_VirtualSize
    text_ha = sections[b"_TEXT_HA"]
    ha_lo, ha_hi = base + text_ha.VirtualAddress, base + text_ha.VirtualAddress + text_ha.Misc_VirtualSize
    image = pe.get_memory_mapped_image()

    config = matching / "config"
    listed = {int(r["address"], 16): r for r in read_csv(config / "functions.csv")}
    # Where the crack replaced instructions by a jmp to a stub of its own, our bytes differ from
    # the compact exe's by design: there the check steps over the crack's nops and jmp.
    rewritten, masked = {}, set()
    for r in read_csv(config / "rewritten.csv"):
        rewritten[int(r["address"], 16)] = r["kind"]
        for span in r["ranges"].split():
            lo, hi = (int(x, 16) for x in span.split("-"))
            masked.update(range(lo, hi + 1))
    thunks = {int(r["address"], 16) for r in read_csv(config / "import-thunks.csv")}
    symbols = {}
    for path in sorted((config / "matched").rglob("*.csv")):
        for r in read_csv(path):
            symbols[int(r["address"], 16)] = r
            if r.get("funclets"):
                for f in r["funclets"].split(";"):
                    if f:
                        thunks.add(int(f, 16))
    starts = sorted(listed)
    entry_set = set(starts) | thunks

    md = Cs(CS_ARCH_X86, CS_MODE_32)
    md.detail = True

    def allowed(target):
        return (target - shift in entry_set or hood_lo <= target < hood_hi or ha_lo <= target < ha_hi
                or not (compact_lo <= target < compact_hi))

    immediates = set()

    def check(address, end, moved=False):
        """Recursive descent within [address, end) of our exe: (why not, or None; the targets of
        its calls and of its jumps out of the slot)."""
        todo, seen, out = [address], set(), []
        while todo:
            pc = todo.pop()
            while pc not in seen:
                if not address <= pc < end:
                    break
                seen.add(pc)
                insn = next(md.disasm(image[pc - base:pc - base + 16], pc, 1), None)
                if insn is None:
                    return f"undecodable byte at {pc:X}", out
                if pc - shift in masked and not moved and insn.mnemonic in ("nop", "jmp"):
                    pc += insn.size
                    continue
                target = None
                if insn.operands and insn.operands[0].type == X86_OP_IMM:
                    target = insn.operands[0].imm & 0xFFFFFFFF
                if insn.group(CS_GRP_CALL):
                    if target is not None:
                        out.append(target)
                        if not allowed(target):
                            return f"call {target:X} not to an entry", out
                elif insn.group(CS_GRP_JUMP):
                    if target is not None:
                        if address <= target < end:
                            todo.append(target)
                        else:
                            out.append(target)
                            if not allowed(target):
                                return f"jump {target:X} out of the slot not to an entry", out
                    if insn.mnemonic == "jmp":
                        break
                elif insn.group(CS_GRP_RET) or insn.mnemonic in ("int3", "hlt", "ud2"):
                    break
                else:
                    # push offset f, mov [x], offset f: a function's address taken in code
                    immediates.update(o.imm & 0xFFFFFFFF for o in insn.operands if o.type == X86_OP_IMM)
                pc += insn.size
        return None, out

    # Evidence that a function starts at its 1.0 US address, independent of the clone: a direct
    # call or jump to it from code elsewhere in our exe, its address taken in code (an immediate) or
    # stored in .rdata or .data (vtables, callback tables), or a function the Ghidra analysis of our
    # exe found there.
    referenced = set()
    pointed = set()
    for section in pe.sections[:COMPACT_SECTIONS]:
        if section.Name.rstrip(b"\0") in (b".rdata", b".data"):
            raw = section.get_data()
            for offset in range(0, len(raw) - 3, 4):
                pointed.add(int.from_bytes(raw[offset:offset + 4], "little"))
    ghidra = set()
    exe_functions = ROOT / "data" / "exe-functions.txt"
    if exe_functions.exists():
        for line in exe_functions.read_text(encoding="utf-8").splitlines():
            if line and not line.startswith("#"):
                ghidra.add(int(line.split()[0], 16))

    checked = []
    for address in starts:
        r = listed[address]
        size = int(r["size"])
        us = address + shift
        kind, body, why, out = rewritten.get(address, "same"), 0, None, []
        if kind == "moved":
            stub = image[us - base:us - base + 5]
            target = (us + 5 + int.from_bytes(stub[1:5], "little", signed=True)) & 0xFFFFFFFF
            if stub[:1] == b"\xE9" and hood_lo <= target < hood_hi:
                body = target
                why, out = check(body, body + size, moved=True)
            else:
                why = "no jmp into .HOODLUM at the entry"
        else:
            why, out = check(us, us + size)
        referenced.update(t for t in out if not us <= t < us + size)
        checked.append((address, size, kind, body, why))

    rows, stats, problems, evidence = [], {}, [], {"call": 0, "pointer": 0, "ghidra": 0, "none": 0}
    for address, size, kind, body, why in checked:
        r = listed[address]
        us = address + shift
        symbol = symbols.get(address)
        name = undecorate(symbol["symbol"]) if symbol else itanium(r["name"])
        unit = symbol["source"] if symbol else (
            f"src/{r['unit']}" if (matching / "src" / r["unit"]).is_file() else r["unit"] or "-")
        found = ("call" if us in referenced else "pointer" if us in pointed or us in immediates
                 else "ghidra" if us in ghidra else None)
        evidence[found or "none"] += 1
        if why:
            problems.append(f"{address:08X} {name}: {why}")
            kind += "!"
        elif not found:
            kind += "?"
        stats[kind] = stats.get(kind, 0) + 1
        rows.append((address, us, size, kind, body, unit, name))
    stats.update({f"evidence:{k}": v for k, v in evidence.items()})

    data_count = 0
    seen_data = set()
    for path in sorted((config / "data").rglob("*.csv")):
        for r in read_csv(path):
            symbol, address = r["symbol"], int(r["address"], 16)
            # Named variables and vtables only: no literal pools, strings or EH tables.
            if symbol.startswith(("__real@", "__xmm@", "??_C@", "$", "__", "??_R")) or address in seen_data:
                continue
            if symbol.startswith("?") and not symbol.startswith("??_7"):
                after = symbol.split("@@", 1)[1][:1] if "@@" in symbol else ""
                if after not in "0123" or not after:
                    continue
            if not compact_lo <= address < compact_hi:
                continue
            seen_data.add(address)
            name = undecorate(symbol)
            if not name or re.search(r"\s", name.replace("`vftable'", "")):
                continue
            rows.append((address, address, int(r["size"] or 0), "data", 0, r["source"], name))
            data_count += 1
    # Variables the clone places inside a block of data (CTimer's statics inside timerDef): a
    # label at an offset from a __placed_d<address> base. Their size is not recorded (0).
    seen_labels = set()
    for path in sorted((config / "labels").rglob("*.csv")):
        stem = path.relative_to(config / "labels").with_suffix("")
        unit = next((f"src/{stem.as_posix()}{x}" for x in (".cpp", ".c") if (matching / "src" / f"{stem}{x}").is_file()),
                    f"src/{stem.as_posix()}")
        for r in read_csv(path):
            if not r["base"].startswith("__placed_d"):
                continue
            address = int(r["base"][len("__placed_d"):], 16) + int(r["offset"] or 0)
            label = r["label"]
            name = itanium(label[1:]) if label.startswith("_Z") else undecorate(label)
            if (not compact_lo <= address < compact_hi or (address, name) in seen_labels
                    or address in seen_data or re.search(r"\s", name) or name.startswith("_")):
                continue
            seen_labels.add((address, name))
            rows.append((address, address, 0, "data", 0, unit, name))
            data_count += 1
    # No names that say nothing: IDA's placeholders (unk_86c284), compiler temporaries ($S2) and
    # names the clone gives to many unrelated places (per-file statics, stand-ins for constants).
    # IDA's names of string literals (aRearrotor) would carry the game's text: left out as well.
    placeholder = re.compile(r"(unk|dword|byte|word|qword|off|flt|dbl|stru|asc|xmmword)_[0-9a-fA-F]+$|\$|eh_|a[A-Z0-9]")
    uses = {}
    for row in rows:
        if row[3] == "data":
            uses[row[6]] = uses.get(row[6], 0) + 1
    rows = [row for row in rows if row[3] != "data" or (uses[row[6]] <= 8 and not placeholder.match(row[6]))]
    stats["data"] = sum(1 for row in rows if row[3] == "data")
    rows.sort()
    return rows, stats, problems


def write(rows, out: Path, revision: str, stats: dict) -> None:
    head = [
        "# gtasa-pc-matching (1.0 compact exe) -> gta_sa.exe 1.0 US: functions and named data.",
        f"# Made by tools/compact_map.py from gtasa-pc-matching {revision} (GPL-3.0; names and",
        "# source paths are that project's) and our exe's bytes. Compact and 1.0 US addresses are",
        "# the same; KIND says how the function was checked (see the script). Counts: "
        + ", ".join(f"{k} {v}" for k, v in sorted(stats.items())) + ".",
        "# COMPACT US SIZE KIND BODY UNIT NAME",
    ]
    lines = [f"{c:08X} {u:08X} {s:X} {k} {f'{b:08X}' if b else '-'} {unit} {name}"
             for c, u, s, k, b, unit, name in rows]
    out.write_bytes(("\n".join(head + lines) + "\n").encode("utf-8"))  # LF on Windows too


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--find", help="look a 1.0 US address or a name up in the committed table")
    ap.add_argument("--matching", type=Path, help="the gtasa-pc-matching clone (default SA_REFS_DIR/gtasa-pc-matching)")
    ap.add_argument("--exe", type=Path, help="gta_sa.exe 1.0 US (default SA_EXE)")
    ap.add_argument("--out", type=Path, default=TABLE)
    ap.add_argument("--problems", type=Path, help="write the functions the check did not confirm here")
    ap.add_argument("--self-test", action="store_true",
                    help="build with our side shifted by a few bytes and show that the check rejects it")
    args = ap.parse_args()
    if args.find:
        address = parse_address(args.find)
        found = [at(address)] if address is not None else find(args.find)
        found = [e for e in found if e]
        for e in found[:100]:
            print(e.describe())
        if len(found) > 100:
            print(f"... {len(found) - 100} more")
        return 0 if found else 1
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from sa_paths import sa_path
    matching = args.matching or sa_path("SA_REFS_DIR") / "gtasa-pc-matching"
    exe = args.exe or sa_path("SA_EXE")
    import subprocess
    revision = subprocess.run(["git", "rev-parse", "--short=12", "HEAD"], cwd=matching,
                              capture_output=True, text=True).stdout.strip() or "unknown revision"
    if args.self_test:
        for shift in (1, 0x10, -0x10, 0x1000):
            _, stats, _ = build(matching, exe, shift)
            total = sum(v for k, v in stats.items() if k.rstrip("?!") in KINDS)
            confirmed = sum(v for k, v in stats.items() if k in KINDS)
            print(f"shift {shift:+#x}: {confirmed} of {total} functions confirmed")
        return 0
    rows, stats, problems = build(matching, exe)
    write(rows, args.out, revision, stats)
    if args.problems:
        args.problems.write_text("\n".join(problems) + "\n", encoding="utf-8")
    functions_total = sum(v for k, v in stats.items() if k.rstrip("?!") in KINDS)
    confirmed = sum(v for k, v in stats.items() if k in KINDS)
    print(f"{functions_total} functions: {confirmed} confirmed, {functions_total - confirmed} not confirmed; "
          f"{stats.get('data', 0)} data -> {args.out}")
    for k, v in sorted(stats.items()):
        print(f"  {k:9} {v}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
