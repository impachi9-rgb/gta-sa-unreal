"""Disassemble the player's own gta_sa.exe 1.0 US for checking ports against it.

Usage: python tools/exe_disasm.py <gta_sa.exe> <hex address> [count] [--through-ret]
Needs the capstone package. Nothing from the executable is stored in the project.
"""
import argparse
from pathlib import Path
import re
import struct

import capstone


class Image:
    def __init__(self, path: Path):
        self.data = path.read_bytes()
        pe = struct.unpack_from("<I", self.data, 0x3C)[0]
        count = struct.unpack_from("<H", self.data, pe + 6)[0]
        optional = struct.unpack_from("<H", self.data, pe + 20)[0]
        self.base = struct.unpack_from("<I", self.data, pe + 52)[0]
        self.sections = []
        for index in range(count):
            header = pe + 24 + optional + 40 * index
            _, virtual, raw_size, raw = struct.unpack_from("<IIII", self.data, header + 8)
            self.sections.append((self.base + virtual, raw_size, raw))

    def read(self, address: int, size: int) -> bytes:
        for virtual, raw_size, raw in self.sections:
            if virtual <= address < virtual + raw_size:
                start = raw + address - virtual
                return self.data[start:start + size]
        raise ValueError(f"{address:#x} is not in a file-backed section")


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("exe", type=Path)
    parser.add_argument("address", type=lambda text: int(text, 16))
    parser.add_argument("count", type=int, nargs="?", default=80)
    parser.add_argument("--through-ret", action="store_true", help="continue past ret instructions")
    args = parser.parse_args()
    image = Image(args.exe)
    disassembler = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    code = image.read(args.address, args.count * 8)
    for number, instruction in enumerate(disassembler.disasm(code, args.address)):
        if number >= args.count:
            break
        note = ""
        for operand in re.findall(r"dword ptr \[(0x[0-9a-f]+)\]", instruction.op_str):
            try:
                value = struct.unpack("<f", image.read(int(operand, 16), 4))[0]
                note += f"  ; float {value:g}"
            except ValueError:
                pass
        print(f"{instruction.address:08x}  {instruction.mnemonic:6} {instruction.op_str}{note}")
        if instruction.mnemonic == "ret" and not args.through_ret:
            break


if __name__ == "__main__":
    main()
