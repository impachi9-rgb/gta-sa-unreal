"""Disassembles the case of script commands in gta_sa.exe 1.0 US.

The case addresses come from the commands.tsv that tools/scm_exe_commands.py writes (the
script_commands oracle, build/headless/script_vm_oracle/commands.tsv). The listing runs from the
case until its first jump back into the handler's common exit (the JMP after XOR AL,AL) or a
RET, at most --max instructions, with the gta-reversed command name in the header.

Usage: python tools/exe_case.py <gta_sa.exe> <commands.tsv> 0657 0672 ... [--names eScriptCommands.h]
"""
import argparse
import re

import capstone

TEXT_DELTA = 0x400C00  # file offset = VA - 0x400C00 for .text


def load_cases(path):
    cases = {}
    with open(path, encoding='utf-8') as f:
        for line in f:
            parts = line.rstrip('\n').split('\t')
            if len(parts) >= 3:
                cases[int(parts[0], 16)] = (int(parts[1], 16), parts[2])
    return cases


def load_names(path):
    names = {}
    if path:
        with open(path, encoding='utf-8', errors='replace') as f:
            for m in re.finditer(r'COMMAND_(\w+)\s*=\s*0x([0-9A-Fa-f]+)', f.read()):
                names[int(m.group(2), 16)] = m.group(1)
    return names


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('exe')
    ap.add_argument('commands')
    ap.add_argument('opcodes', nargs='+')
    ap.add_argument('--names')
    ap.add_argument('--max', type=int, default=60)
    args = ap.parse_args()
    image = open(args.exe, 'rb').read()
    cases = load_cases(args.commands)
    names = load_names(args.names)
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    for text in args.opcodes:
        opcode = int(text, 16)
        if opcode not in cases:
            print(f'== {opcode:04X}: no case in {args.commands}')
            continue
        va, layout = cases[opcode]
        print(f'== {opcode:04X} {names.get(opcode, "?")} case 0x{va:X} ({layout})')
        off = va - TEXT_DELTA
        previous = ''
        for i, ins in enumerate(md.disasm(image[off:off + args.max * 16], va)):
            if i >= args.max:
                break
            print(f'  {ins.address:08X}  {ins.mnemonic} {ins.op_str}')
            if ins.mnemonic == 'ret' or (ins.mnemonic == 'jmp' and previous == 'xor al, al'):
                break
            previous = f'{ins.mnemonic} {ins.op_str}'


if __name__ == '__main__':
    main()
