"""List gta_sa.exe 1.0 US addresses that the player's own samp.dll embeds, named via gta-reversed.

Usage:
  python tools/samp_dll_refs.py <samp.dll> <gta-reversed root> [--plugin-sdk <root>] [--summary]
  python tools/samp_dll_refs.py <samp.dll> <gta-reversed root> --opcodes <ScriptCommand RVA, R1: ABCD0>

A linear capstone sweep of the executable sections reports every immediate or absolute memory
operand in 0x400000..0xD00000. Each address is named from gta-reversed RH_Scoped*Install and
StaticRef declarations (optionally plugin-sdk direct calls); an address inside a named function
is printed as Function+offset, which usually marks a patched call site. The sweep is heuristic:
constants that only look like addresses appear too, and code that a protector hides from a
static view (0.3.7-R1 keeps part of its code in .poop sections) is not seen; only .text is
swept unless --all-sections is given. Nothing from the
binaries is stored in the project; run it against local files and read the output.
"""
import argparse
import bisect
import collections
import re
from pathlib import Path

import capstone
import pefile

GR_CLASS = re.compile(r"RH_Scoped(?:Virtual)?(?:Class|NamespaceName|Namespace)\s*\(\s*([\w:]+)")
GR_INSTALL = re.compile(r"RH_Scoped\w*Install\s*\(\s*([^,]+),[^;]*?(0x[0-9A-Fa-f]{5,7})")
GR_STATIC = re.compile(r"(\w+)\s*=\s*StaticRef\s*<[^;]*?>\s*\(\s*(0x[0-9A-Fa-f]{5,7})")
PS_FUNC = re.compile(r"^[\w\s\*&<>:,]*?\b(\w+::~?\w+)\s*\(")
PS_ADDR = re.compile(r"\)\s*(0x[0-9A-Fa-f]{5,7})\s*\)")
CODE_END = 0x858000  # end of gta_sa.exe 1.0 US .text
LOW, HIGH = 0x400000, 0xD00000


def build_names(gr: Path, ps: Path | None) -> dict[int, tuple[str, str]]:
    names: dict[int, tuple[str, str]] = {}
    for path in sorted((gr / "source").rglob("*")):
        if path.suffix not in (".cpp", ".h"):
            continue
        area = path.parent.relative_to(gr / "source").as_posix()
        cls = ""
        for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
            if m := GR_CLASS.search(line):
                cls = m.group(1)
            if m := GR_INSTALL.search(line):
                fn = m.group(1).strip().strip('"')
                names.setdefault(int(m.group(2), 16), (f"{cls}::{fn}" if cls else fn, area))
            elif m := GR_STATIC.search(line):
                names.setdefault(int(m.group(2), 16), (f"{m.group(1)} (data)", area))
    if ps:
        for path in sorted((ps / "plugin_sa" / "game_sa").rglob("*.cpp")):
            func = ""
            for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
                m = PS_FUNC.match(line)
                if m and not line.strip().startswith(("return", "if", "//")):
                    func = m.group(1)
                for m in PS_ADDR.finditer(line):
                    if func:
                        names.setdefault(int(m.group(1), 16), (func, "plugin-sdk"))
    return names


def sweep(path: Path, all_sections: bool):
    pe = pefile.PE(str(path), fast_load=True)
    image = pe.get_memory_mapped_image()
    base = pe.OPTIONAL_HEADER.ImageBase
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    md.detail = True
    md.skipdata = True
    hits = collections.defaultdict(list)
    for section in pe.sections:
        if not section.Characteristics & 0x20000000:
            continue
        if not all_sections and section.Name.rstrip(b"\x00") != b".text":
            continue
        va, size = section.VirtualAddress, section.Misc_VirtualSize
        for ins in md.disasm(image[va:va + size], base + va):
            if ins.id == 0:
                continue
            for op in ins.operands:
                value = None
                if op.type == capstone.x86.X86_OP_IMM:
                    value = op.imm & 0xFFFFFFFF
                elif op.type == capstone.x86.X86_OP_MEM and op.mem.base == 0 and op.mem.index == 0:
                    value = op.mem.disp & 0xFFFFFFFF
                if value is not None and LOW <= value < HIGH:
                    hits[value].append((ins.address, ins.mnemonic))
    return hits


def resolve(addr: int, names, keys) -> tuple[str, str]:
    if addr in names:
        return names[addr]
    i = bisect.bisect_right(keys, addr) - 1
    if i < 0:
        return "?", "?"
    near, area = names[keys[i]]
    is_data = near.endswith("(data)")
    if addr < CODE_END and not is_data and addr - keys[i] < 0x1000:
        return f"{near}+{addr - keys[i]:#x}", area
    if addr >= CODE_END and is_data and addr - keys[i] < 0x40:
        return f"{near}+{addr - keys[i]:#x}", area
    return "?", "?"


def list_opcodes(dll: Path, gr: Path, helper_rva: int) -> None:
    """Print SCM opcodes passed to samp.dll's ScriptCommand helper (0.3.7-R1: RVA 0xABCD0).

    Each call pushes an OpcodeInfo {u16 opcode; char params[16]} pointer as its first argument.
    """
    enum = {}
    enum_text = (gr / "source/game_sa/Enums/eScriptCommands.h").read_text(encoding="utf-8", errors="replace")
    for m in re.finditer(r"(COMMAND_\w+)\s*=\s*(0x[0-9A-Fa-f]+)", enum_text):
        enum.setdefault(int(m.group(2), 16), m.group(1))
    pe = pefile.PE(str(dll), fast_load=True)
    image = pe.get_memory_mapped_image()
    base = pe.OPTIONAL_HEADER.ImageBase
    text = next(s for s in pe.sections if s.Name.rstrip(b"\x00") == b".text")
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    md.skipdata = True
    code = list(md.disasm(image[text.VirtualAddress:text.VirtualAddress + text.Misc_VirtualSize],
                          base + text.VirtualAddress))
    target = hex(base + helper_rva)
    found: dict[int, list] = {}
    for index, ins in enumerate(code):
        if ins.mnemonic != "call" or ins.op_str != target:
            continue
        for back in range(index - 1, max(0, index - 40), -1):
            prev = code[back]
            if prev.mnemonic == "push" and prev.op_str.startswith("0x"):
                rva = int(prev.op_str, 16) - base
                if 0 <= rva < len(image) - 18:
                    params = image[rva + 2:rva + 18].split(b"\x00")[0]
                    if re.fullmatch(rb"[ifvsz]*", params):
                        opcode = int.from_bytes(image[rva:rva + 2], "little")
                        found.setdefault(opcode, [params.decode(), []])[1].append(ins.address)
                break
    for opcode in sorted(found):
        params, sites = found[opcode]
        print(f"{opcode:04X}  {enum.get(opcode, '?'):<45s} '{params}'  calls={len(sites)}  first={sites[0]:08x}")
    print(f"{len(found)} opcodes")


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("dll", type=Path)
    parser.add_argument("gta_reversed", type=Path)
    parser.add_argument("--plugin-sdk", type=Path)
    parser.add_argument("--all-sections", action="store_true",
                        help="also sweep other executable sections (R1 .poop* holds protector code; mostly noise)")
    parser.add_argument("--summary", action="store_true", help="count addresses per gta-reversed area")
    parser.add_argument("--opcodes", type=lambda text: int(text, 16), metavar="HELPER_RVA",
                        help="list SCM opcodes run through the ScriptCommand helper at this RVA (R1: ABCD0)")
    args = parser.parse_args()
    if args.opcodes is not None:
        list_opcodes(args.dll, args.gta_reversed, args.opcodes)
        return
    names = build_names(args.gta_reversed, args.plugin_sdk)
    keys = sorted(names)
    hits = sweep(args.dll, args.all_sections)
    if args.summary:
        areas = collections.Counter(resolve(a, names, keys)[1] for a in hits)
        for area, count in areas.most_common():
            print(f"{count:4d}  {area}")
        return
    for addr in sorted(hits):
        uses = hits[addr]
        name, area = resolve(addr, names, keys)
        kinds = ",".join(f"{k}:{v}" for k, v in collections.Counter(m for _, m in uses).items())
        print(f"{addr:08x}  refs={len(uses):<3d} {kinds:<20s} first={uses[0][0]:08x}  {name}  [{area}]")


if __name__ == "__main__":
    main()
