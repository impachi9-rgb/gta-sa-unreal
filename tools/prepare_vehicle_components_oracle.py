"""Run the 1.0 US vehicle extra-component choice in Unicorn; fixture for tests/vehicle_components_comparison.cpp.

Original code: CVehicleModelInfo::ChooseComponent (0x4C8040), ChooseSecondComponent (0x4C8120),
GetListOfComponentsNotUsedByRules (0x4C7E50), IsValidCompRule (0x4C7E10), CountCompsInRule (0x4C7F80),
::ChooseComponent (0x4C7FB0), CGeneral::GetRandomNumberInRange(int, int) (0x407180) and the CRT's ftol. The
model info is a zeroed block with m_nCompRules (+0x54) and the vehicle structure pointer (+0x5C) whose
m_nNumExtras (+0x30C) the code reads; the weather (0xC81320, 0xC8131C) and ms_compsToUse (0x8A6458) are
written into the image's data; rand() (0x821B1E) is a stub that hands out the case's values. Each case runs
ChooseComponent then ChooseSecondComponent on the same state, as CreateInstance (0x4C9680) does, then
GetListOfComponentsNotUsedByRules on its own. A basic block outside the reviewed ranges stops the run. Only
generated data is written. Needs unicorn.

Usage: python tools/prepare_vehicle_components_oracle.py <gta_sa.exe> <fixture.txt> [--cases N] [--seed N]
"""
import argparse
import hashlib
import json
from pathlib import Path
import random
import struct

from exe_disasm import Image
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE, UC_HOOK_BLOCK, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_FPCW

EXE_HASH = '237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059'
RETURN = 0x3000000
STACK = 0x20F0000
HEAP = 0x5000000
RAND = 0x821B1E
CHOOSE, CHOOSE_SECOND, NOT_USED = 0x4C8040, 0x4C8120, 0x4C7E50
COMPS_TO_USE, OLD_WEATHER, NEW_WEATHER = 0x8A6458, 0xC81320, 0xC8131C

REAL = [
    (0x407180, 0x4071C0),    # CGeneral::GetRandomNumberInRange(int, int)
    (0x40810B, 0x408115),    # its rand() & 0xFFFF, placed out of line
    (0x4C7E10, 0x4C8200),    # IsValidCompRule .. ChooseSecondComponent
    (0x821B40, 0x821C00),    # ftol
    (RETURN, RETURN + 0x1000),
]

# Rule words of the shapes vehicles.ide uses (one or two rules, unused nibbles 0xF), besides the
# random ones below.
KNOWN_RULES = [0x0, 0x1F10, 0x2FF0, 0x3210, 0x3012, 0x4FFF, 0x354F1210, 0x3543F210, 0x1210, 0x30123345,
               0x3FF0, 0x3F10, 0x2FF1, 0x1FF0, 0x4000, 0x13FF4FFF]


class Stop(Exception):
    pass


class Oracle:
    def __init__(self, executable):
        if hashlib.sha256(executable.read_bytes()).hexdigest() != EXE_HASH:
            raise ValueError('Executable bytes differ from the reviewed 1.0 US image')
        image = Image(executable)
        self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        self.uc.mem_map(0, 0x1000)
        self.uc.mem_map(0x400000, 0x1200000)
        self.uc.mem_map(0x2000000, 0x100000)
        self.uc.mem_map(RETURN, 0x100000)
        self.uc.mem_map(HEAP, 0x100000)
        for va, size, raw in image.sections:
            self.uc.mem_write(va, image.data[raw:raw + size])
        self.uc.mem_write(RETURN, b'\xC3' * 0x200)
        self.uc.hook_add(UC_HOOK_CODE, self.rand, begin=RAND, end=RAND)
        self.uc.hook_add(UC_HOOK_BLOCK, self.block)
        self.info, self.vehicle_struct, self.list = HEAP, HEAP + 0x100, HEAP + 0x800
        self.rands, self.used, self.stray = [], 0, None

    def write(self, address, f, *values):
        self.uc.mem_write(address, struct.pack(f, *values))

    def read(self, address, f):
        return struct.unpack(f, self.uc.mem_read(address, struct.calcsize(f)))

    def block(self, uc, address, size, _):
        if address == RAND:
            return
        if not any(low <= address < high for low, high in REAL):
            self.stray = address
            uc.emu_stop()

    def rand(self, uc, address, size, _):
        if self.used >= len(self.rands):
            raise Stop('the case ran out of rand() values')
        value = self.rands[self.used]
        self.used += 1
        sp = uc.reg_read(UC_X86_REG_ESP)
        uc.reg_write(UC_X86_REG_EAX, value)
        uc.reg_write(UC_X86_REG_EIP, self.read(sp, '<I')[0])
        uc.reg_write(UC_X86_REG_ESP, sp + 4)

    def call(self, address, *args, ecx=0):
        self.write(STACK, f'<{1 + len(args)}I', RETURN, *[a & 0xFFFFFFFF for a in args])
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        self.uc.reg_write(UC_X86_REG_ECX, ecx)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        self.uc.emu_start(address, RETURN, count=100_000)
        if self.stray is not None:
            raise Stop(f'code outside the reviewed ranges at {self.stray:#x}')
        if self.uc.reg_read(UC_X86_REG_EIP) != RETURN:
            raise Stop(f'did not return: eip {self.uc.reg_read(UC_X86_REG_EIP):#x}')
        value = self.uc.reg_read(UC_X86_REG_EAX)
        return value - (1 << 32) if value & 0x80000000 else value


def random_rules(rng):
    def half():
        rule = rng.choice([0, 1, 2, 3, 4, rng.randrange(0, 16)])
        nibbles = [rng.choice([rng.randrange(0, 6), rng.randrange(0, 6), 0xF]) for _ in range(3)]
        return rule << 12 | nibbles[0] | nibbles[1] << 4 | nibbles[2] << 8
    a = half()
    b = half() if rng.random() < 0.5 else 0
    return a | b << 16


def prepare(args):
    oracle = Oracle(args.exe)
    rng = random.Random(args.seed)
    weathers = [0, 8, 16]
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        for case in range(args.cases):
            rules = rng.choice(KNOWN_RULES) if rng.random() < 0.4 else random_rules(rng)
            extras = rng.choice([0, 1, 2, 3, 4, 5, 6, 6, 4])
            old = rng.choice(weathers + [rng.randrange(0, 23)])
            new = rng.choice(weathers + [rng.randrange(0, 23)])
            forced = [rng.choice([-2, -2, -2, -2, -1, rng.randrange(0, 6)]) for _ in range(2)]
            rands = [rng.choice([rng.randrange(0, 0x8000), rng.choice([0, 0x7FFF, 0x5555, 0x5556, 0x2AAA, 0x2AAB])])
                     for _ in range(8)]
            oracle.write(oracle.info + 0x54, '<I', rules)
            oracle.write(oracle.info + 0x5C, '<I', oracle.vehicle_struct)
            oracle.write(oracle.vehicle_struct + 0x30C, '<b', extras)
            oracle.write(OLD_WEATHER, '<h', old)
            oracle.write(NEW_WEATHER, '<h', new)
            oracle.write(COMPS_TO_USE, '<2b', *forced)
            oracle.rands, oracle.used, oracle.stray = rands, 0, None
            first = oracle.call(CHOOSE, ecx=oracle.info)
            second = oracle.call(CHOOSE_SECOND, ecx=oracle.info)
            used = oracle.used
            after = oracle.read(COMPS_TO_USE, '<2b')
            oracle.write(oracle.list, '<6i', *([-7] * 6))
            count = oracle.call(NOT_USED, rules, extras, oracle.list)
            listed = oracle.read(oracle.list, '<6i')[:max(0, min(count, 6))]
            out.write(f'case {rules:08x} {extras} {old} {new} {forced[0]} {forced[1]} ' +
                      ' '.join(str(r) for r in rands) +
                      f' = {first} {second} {after[0]} {after[1]} {used} {count}' +
                      ''.join(f' {v}' for v in listed) + '\n')
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'cases': args.cases,
                'seed': args.seed, 'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original ChooseComponent, ChooseSecondComponent and '
                          'GetListOfComponentsNotUsedByRules with rand() stubbed'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{args.cases} component choices')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--cases', type=int, default=20000)
    parser.add_argument('--seed', type=int, default=0x4C8040)
    prepare(parser.parse_args())
