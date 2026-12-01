"""Read the parameter layout of every script command from the player's own gta_sa.exe 1.0 US.

Usage: python tools/scm_exe_commands.py <gta_sa.exe> <output.tsv> [--opcode HEX]

CRunningScript::ProcessOneCommand (inlined in Process, 0x469F00) calls one of 27 handlers from
the table at 0x8A6168, each a switch over a hundred commands. This walks every case statically
(capstone): it follows branches inside the handler and CRunningScript helper methods it calls
with the script in ECX, and records the calls to the parameter readers in order:

  C<n>  CollectParameters(n)              0x464080   n numeric values (int, float, var, array)
  S<n>  StoreParameters(n)                0x464370   n numeric variables written
  T     ReadTextLabelFromScript           0x463D50   one text label / string
  V     GetPointerToScriptVariable        0x464790   one variable by reference
  G     GetIndexOfGlobalVariable          0x464700   one global variable by reference
  A     ReadParametersForNewlyStartedScript 0x464500 numeric values up to an end-of-args byte
  P     CollectNextParameterWithoutIncreasingPC 0x464250 (peek, consumes nothing)
  I<n>  the case adds n to m_IP itself

Each output row is: opcode, handler case address, the distinct event sequences found on the
paths through the case (separated by '|'), and 'default' for commands the exe does not handle.
The table is derived data and stays in the build directory.
"""
import argparse
from pathlib import Path
import struct

import capstone
from capstone import x86_const

from exe_disasm import Image

HANDLERS = 0x8A6168
READERS = {0x464080: 'C', 0x464370: 'S', 0x463D50: 'T', 0x464790: 'V', 0x464700: 'G',
           0x464500: 'A', 0x464250: 'P'}
IP_OFFSET = 0x14
MAX_PATHS = 4000


class Walker:
    def __init__(self, image):
        self.image = image
        self.cs = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
        self.cs.detail = True
        self.cache = {}

    def insn(self, address):
        if address not in self.cache:
            code = self.image.read(address, 16)
            self.cache[address] = next(self.cs.disasm(code, address))
        return self.cache[address]

    def block(self, address):
        """Instructions from address up to and including the first control transfer."""
        out = []
        while True:
            i = self.insn(address)
            out.append(i)
            if i.mnemonic in ('ret', 'jmp') or i.mnemonic.startswith('j') or i.mnemonic == 'call':
                return out
            address += i.size

    def handler_cases(self, handler):
        """Map command -> case address for one handler, from its jump tables."""
        address = handler
        base = 0
        limit = None
        bytes_table = None
        this_reg = None
        default = None
        for _ in range(40):
            i = self.insn(address)
            ops = i.operands
            if i.mnemonic == 'add' and len(ops) == 2 and ops[0].type == x86_const.X86_OP_REG and ops[1].type == x86_const.X86_OP_IMM:
                imm = ops[1].imm & 0xFFFFFFFF
                base = -(imm - (1 << 32) if imm >= 1 << 31 else imm)
            elif i.mnemonic == 'lea' and ops[1].type == x86_const.X86_OP_MEM and ops[1].mem.index == 0:
                base = -ops[1].mem.disp
            elif i.mnemonic == 'cmp' and ops[1].type == x86_const.X86_OP_IMM and limit is None:
                limit = ops[1].imm
            elif i.mnemonic == 'ja':
                default = ops[0].imm
            elif i.mnemonic == 'mov' and ops[1].type == x86_const.X86_OP_REG and ops[1].reg == x86_const.X86_REG_ECX \
                    and ops[0].type == x86_const.X86_OP_REG:
                this_reg = ops[0].reg
            elif i.mnemonic == 'movzx' and ops[1].type == x86_const.X86_OP_MEM:
                bytes_table = ops[1].mem.disp
            elif i.mnemonic == 'jmp' and ops[0].type == x86_const.X86_OP_MEM:
                table = ops[0].mem.disp
                cases = {}
                for k in range(limit + 1):
                    slot = self.image.read(bytes_table + k, 1)[0] if bytes_table else k
                    target = struct.unpack('<I', self.image.read(table + 4 * slot, 4))[0]
                    cases[base + k] = target
                return cases, default, this_reg
            address += i.size
        raise ValueError(f'no jump table in handler {handler:x}')

    def paths(self, start, this_reg, default, command=None):
        """Distinct reader-event sequences over the paths from a case address.

        Shared case blocks and helpers branch on the command number (`cmp reg, 0x871`): a compare
        with an immediate in the command range followed by a conditional jump is decided with
        `command`.
        """
        results = set()
        conditions = {'je': lambda a, b: a == b, 'jne': lambda a, b: a != b, 'jg': lambda a, b: a > b,
                      'jge': lambda a, b: a >= b, 'jl': lambda a, b: a < b, 'jle': lambda a, b: a <= b,
                      'ja': lambda a, b: a > b, 'jae': lambda a, b: a >= b, 'jb': lambda a, b: a < b,
                      'jbe': lambda a, b: a <= b}
        count = [0]

        def walk(address, events, seen, pushes, this_in_ecx, depth, regs=None, compared=None):
            regs = {k: (dict(v) if isinstance(v, dict) else v) for k, v in (regs or {}).items()}
            if count[0] > MAX_PATHS:
                return
            while True:
                if address == default or address in seen:
                    count[0] += 1
                    results.add(tuple(events) + (('loop',) if address in seen and address != default else ()))
                    return
                seen = seen | {address}
                # Per path: where each instruction's events start (a loop's back edge replays the
                # body) and the immediates last moved into registers (loop counters).
                marks = regs.setdefault('marks', {})
                counters = regs.setdefault('counters', {})
                previous = None
                for i in self.block(address):
                    ops = i.operands
                    marks.setdefault(i.address, len(events))
                    if i.mnemonic == 'cmp' and ops[1].type == x86_const.X86_OP_IMM and command is not None                             and 0x50 <= ops[1].imm < 0xA90 and ops[0].type in (x86_const.X86_OP_REG, x86_const.X86_OP_MEM):
                        compared = ops[1].imm
                    elif i.mnemonic not in conditions and not i.mnemonic.startswith('mov') and i.mnemonic != 'push':
                        compared = None if i.mnemonic in ('cmp', 'test', 'sub', 'add', 'and', 'or', 'xor', 'dec', 'inc') else compared
                    if i.mnemonic == 'push':
                        if ops[0].type == x86_const.X86_OP_IMM:
                            pushes = pushes + [ops[0].imm]
                        elif ops[0].type == x86_const.X86_OP_REG:
                            pushes = pushes + [regs.get(ops[0].reg)]
                        else:
                            pushes = pushes + [None]
                    elif i.mnemonic == 'mov' and len(ops) == 2 and ops[0].type == x86_const.X86_OP_REG and ops[1].type == x86_const.X86_OP_IMM:
                        regs[ops[0].reg] = ops[1].imm
                        counters[ops[0].reg] = ops[1].imm
                    elif i.mnemonic == 'xor' and ops[0].type == x86_const.X86_OP_REG and ops[1].type == x86_const.X86_OP_REG and ops[0].reg == ops[1].reg:
                        regs[ops[0].reg] = 0
                    elif len(ops) >= 1 and ops[0].type == x86_const.X86_OP_REG and i.mnemonic not in ('cmp', 'test'):
                        regs.pop(ops[0].reg, None)
                    # Inline IP arithmetic: a register loaded from m_IP, adjusted, and stored back.
                    ipreg = regs.setdefault('ip', {})
                    is_ip_mem = lambda op: op.type == x86_const.X86_OP_MEM and op.mem.base == this_reg \
                        and op.mem.disp == IP_OFFSET and op.mem.index == 0
                    if i.mnemonic == 'mov' and len(ops) == 2 and ops[0].type == x86_const.X86_OP_REG and is_ip_mem(ops[1]):
                        ipreg[ops[0].reg] = 0
                    elif i.mnemonic in ('inc', 'dec') and ops[0].type == x86_const.X86_OP_REG and ops[0].reg in ipreg:
                        ipreg[ops[0].reg] += 1 if i.mnemonic == 'inc' else -1
                    elif i.mnemonic in ('add', 'sub') and ops[0].type == x86_const.X86_OP_REG and ops[0].reg in ipreg \
                            and ops[1].type == x86_const.X86_OP_IMM:
                        imm = ops[1].imm & 0xFFFFFFFF
                        imm = imm - (1 << 32) if imm >= 1 << 31 else imm
                        ipreg[ops[0].reg] += imm if i.mnemonic == 'add' else -imm
                    elif i.mnemonic == 'lea' and ops[1].mem.base in ipreg and ops[1].mem.index == 0:
                        ipreg[ops[0].reg] = ipreg[ops[1].mem.base] + ops[1].mem.disp
                    elif i.mnemonic == 'mov' and len(ops) == 2 and is_ip_mem(ops[0]) and ops[1].type == x86_const.X86_OP_REG \
                            and ops[1].reg in ipreg:
                        delta = ipreg[ops[1].reg]
                        events = events + [f'I{delta}']
                        for r in ipreg:
                            ipreg[r] -= delta
                    elif len(ops) >= 1 and ops[0].type == x86_const.X86_OP_REG and ops[0].reg in ipreg \
                            and i.mnemonic not in ('cmp', 'test', 'push'):
                        del ipreg[ops[0].reg]
                    if i.mnemonic == 'push':
                        pass
                    elif i.mnemonic == 'mov' and len(ops) == 2 and ops[0].type == x86_const.X86_OP_REG \
                            and ops[0].reg == x86_const.X86_REG_ECX:
                        this_in_ecx = ops[1].type == x86_const.X86_OP_REG and ops[1].reg == this_reg
                    elif i.mnemonic == 'add' and ops[0].type == x86_const.X86_OP_MEM and ops[0].mem.base == this_reg \
                            and ops[0].mem.disp == IP_OFFSET and ops[1].type == x86_const.X86_OP_IMM:
                        events = events + [f'I{ops[1].imm}']
                    writes_reg = len(ops) >= 1 and ops[0].type == x86_const.X86_OP_REG
                    if writes_reg and i.mnemonic not in ('cmp', 'test', 'push', 'dec') and not (
                            i.mnemonic == 'mov' and ops[1].type == x86_const.X86_OP_IMM):
                        counters.pop(ops[0].reg, None)
                    prior, previous = previous, i
                    if i.mnemonic == 'call':
                        target = ops[0].imm if ops[0].type == x86_const.X86_OP_IMM else None
                        if target in READERS:
                            kind = READERS[target]
                            if kind in 'CS':
                                n = pushes[-1] if pushes else None
                                events = events + [f'{kind}{n}']
                            else:
                                events = events + [kind]
                        elif target is not None and this_in_ecx and depth < 3:
                            sub = self.method_paths(target, depth + 1, command)
                            if len(sub) == 1:
                                events = events + list(next(iter(sub)))
                            elif sub:
                                events = events + ['{' + '|'.join(' '.join(s) for s in sorted(sub)) + '}']
                        pushes = []
                        this_in_ecx = False
                        for r in (x86_const.X86_REG_EAX, x86_const.X86_REG_ECX, x86_const.X86_REG_EDX):
                            regs.pop(r, None)
                            regs.get('ip', {}).pop(r, None)
                        address = i.address + i.size
                        break
                    if i.mnemonic == 'ret':
                        count[0] += 1
                        results.add(tuple(events))
                        return
                    if i.mnemonic == 'jmp':
                        if ops[0].type != x86_const.X86_OP_IMM:
                            count[0] += 1
                            results.add(tuple(events) + ('indirect',))
                            return
                        address = ops[0].imm
                        break
                    if i.mnemonic.startswith('j') and ops[0].type == x86_const.X86_OP_IMM and ops[0].imm in marks:
                        # A back edge inside this path. `mov reg, N` ... `dec reg; jnz head` runs the
                        # body N times; a loop whose body reads nothing (a strcpy) is left by its exit.
                        body = events[marks[ops[0].imm]:]
                        counted = (prior is not None and prior.mnemonic == 'dec' and i.mnemonic == 'jne'
                                   and prior.operands[0].type == x86_const.X86_OP_REG
                                   and counters.get(prior.operands[0].reg) is not None)
                        if counted:
                            events = events + body * (counters[prior.operands[0].reg] - 1)
                            address = i.address + i.size
                            break
                        if not body:
                            address = i.address + i.size
                            break
                    if i.mnemonic.startswith('j'):
                        if compared is not None and i.mnemonic in conditions:
                            taken = conditions[i.mnemonic](command, compared)
                            address = ops[0].imm if taken else i.address + i.size
                            break
                        walk(ops[0].imm, events, seen, pushes, this_in_ecx, depth, regs, compared)
                        address = i.address + i.size
                        break
                else:
                    raise AssertionError

        walk(start, [], frozenset(), [], False, 0)
        return results

    def method_paths(self, start, depth, command=None):
        key = ('m', start, command)
        if key in self.cache:
            return self.cache[key]
        self.cache[key] = {('recursive',)}
        # Inside a CRunningScript method `this` arrives in ECX and is usually moved to ESI/EDI/EBP.
        this_reg = None
        address = start
        for _ in range(30):
            i = self.insn(address)
            if i.mnemonic == 'mov' and len(i.operands) == 2 and i.operands[1].type == x86_const.X86_OP_REG \
                    and i.operands[1].reg == x86_const.X86_REG_ECX and i.operands[0].type == x86_const.X86_OP_REG:
                this_reg = i.operands[0].reg
                break
            if i.mnemonic in ('ret', 'call') or i.mnemonic.startswith('j'):
                break
            address += i.size
        result = self.paths(start, this_reg if this_reg is not None else x86_const.X86_REG_ECX, None, command)
        self.cache[key] = result
        return result


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path, nargs='?')
    parser.add_argument('--opcode', type=lambda s: int(s, 16))
    args = parser.parse_args()
    image = Image(args.exe)
    walker = Walker(image)
    handlers = struct.unpack('<27I', image.read(HANDLERS, 27 * 4))
    rows = []
    for index, handler in enumerate(handlers):
        cases, default, this_reg = walker.handler_cases(handler)
        for opcode in range(index * 100, index * 100 + 100):
            if args.opcode is not None and opcode != args.opcode:
                continue
            target = cases.get(opcode, default)
            if target == default:
                rows.append(f'{opcode:04X}\t{target:08x}\tdefault')
                continue
            seqs = walker.paths(target, this_reg, default, opcode)
            text = '|'.join(' '.join(s) for s in sorted(seqs)) or '-'
            rows.append(f'{opcode:04X}\t{target:08x}\t{text}')
    if args.output:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text('\n'.join(rows) + '\n', encoding='ascii', newline='\n')
    else:
        print('\n'.join(rows))


if __name__ == '__main__':
    main()
