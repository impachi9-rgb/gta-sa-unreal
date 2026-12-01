"""Find instructions of the player's own gta_sa.exe 1.0 US by their operands.

Finds who writes a field nobody has named: a linear sweep of .text with capstone, printing each
instruction whose operand text contains every --has substring (case-insensitive), with the
function gta-reversed's name map gives for it when tools/exe_names.py can tell.

Usage: python tools/exe_find_insn.py <gta_sa.exe> --has 0x46c --has 0x10000000 [--mnemonic or]

A linear sweep resyncs after data in .text within a few instructions; a hit in such data is
possible, so confirm each with tools/exe_disasm.py. Nothing from the executable is stored.
"""
import argparse
from pathlib import Path
import struct

import capstone

from exe_disasm import Image


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("exe", type=Path)
    parser.add_argument("--has", action="append", default=[], help="substring the operands must contain")
    parser.add_argument("--mnemonic", action="append", default=[], help="allowed mnemonics (default any)")
    parser.add_argument("--start", type=lambda text: int(text, 16), default=0x401000)
    parser.add_argument("--end", type=lambda text: int(text, 16), default=0x857000)
    args = parser.parse_args()
    image = Image(args.exe)
    code = image.read(args.start, args.end - args.start)
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    md.skipdata = True
    wanted = [h.lower() for h in args.has]
    mnemonics = {m.lower() for m in args.mnemonic}
    for address, size, mnemonic, op_str in md.disasm_lite(code, args.start):
        text = op_str.lower()
        if mnemonics and mnemonic not in mnemonics:
            continue
        if all(w in text for w in wanted):
            print(f"{address:08x}  {mnemonic:6} {op_str}")


if __name__ == "__main__":
    main()
