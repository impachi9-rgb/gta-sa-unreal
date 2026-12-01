"""Run CPickup::SetPosn, GetRidOfObjects, ProcessGunShot and CShotInfo::GetFlameThrowerShotPosn
of gta_sa.exe 1.0 US in Unicorn and write a fixture.

Usage: python tools/prepare_pickup_shot_oracle.py <gta_sa.exe> <fixture> [--seed N]

  setposn  0x454960  thiscall on a synthetic CPickup; the three int16 of the CompressedVector
  getrid   0x454CF0  thiscall; CWorld::Remove (0x563280) and the object's deleting destructor are
                     stubs that count their calls
  flame    0x739DE0  cdecl (index, CVector*); the hundred CShotInfo at 0xC89690 filled at random
  gunshot  0x4588B0  thiscall (start, end) on a CPickup whose CObject has a matrix or only a
                     placement; CExplosion::AddExplosion (0x736A50) and CPickup::Remove
                     (0x4556C0) are stubs that record their arguments. Its body at 0x1562550 goes
                     through the copy protection's helper at 0xCB73E0, whose PUSH SS / POP SS
                     (a trap-flag probe Unicorn cannot run) is stepped over: the flag is clear in
                     a normal run.
Each line names the function, its inputs (floats as hex bits) and what the executable produced.
The fixture is derived data for tests/pickup_shot_comparison.cpp and stays in the build tree.
Needs unicorn.
"""
import argparse
import hashlib
from pathlib import Path
import random
import struct

from exe_disasm import Image
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_FPCW

EXE_HASH = '237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059'
STACK, STACK_SIZE = 0x3000000, 0x10000
SCRATCH = 0x3100000             # the CPickup, the CObject, its vtable, the CVector out
STOP = 0x3200000                # return address; the run stops there
SET_POSN, GET_RID, FLAME, GUN_SHOT = 0x454960, 0x454CF0, 0x739DE0, 0x4588B0
WORLD_REMOVE, ADD_EXPLOSION, PICKUP_REMOVE = 0x563280, 0x736A50, 0x4556C0
PUSH_SS = 0xCB73F2
SHOTS, SHOT_SIZE, SHOT_COUNT = 0xC89690, 0x2C, 100
OBJECT, VTABLE, DESTRUCTOR, OUT = SCRATCH + 0x100, SCRATCH + 0x200, SCRATCH + 0x300, SCRATCH + 0x400
MATRIX, LINE = SCRATCH + 0x500, SCRATCH + 0x600


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


class Exe:
    def __init__(self, path):
        image = Image(Path(path))
        self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        self.uc.mem_map(0x400000, 0x1200000)
        self.uc.mem_map(STACK, STACK_SIZE)
        self.uc.mem_map(SCRATCH, 0x1000)
        self.uc.mem_map(STOP, 0x1000)
        for va, size, raw in image.sections:
            self.uc.mem_write(va, image.data[raw:raw + size])
        self.calls = {}
        self.arguments = {}
        # The stubs: a RET in place of the first byte of the cdecl CWorld::Remove and
        # AddExplosion (the caller pops) and of CPickup::Remove (no arguments); RET 4 for the
        # object's deleting destructor.
        for stub in (WORLD_REMOVE, ADD_EXPLOSION, PICKUP_REMOVE):
            self.uc.mem_write(stub, b'\xC3')
            self.uc.hook_add(UC_HOOK_CODE, self._count, begin=stub, end=stub)
        self.uc.mem_write(DESTRUCTOR, b'\xC2\x04\x00')
        self.uc.mem_write(VTABLE, struct.pack('<I', DESTRUCTOR))
        self.uc.hook_add(UC_HOOK_CODE, self._count, begin=DESTRUCTOR, end=DESTRUCTOR)
        self.uc.hook_add(UC_HOOK_CODE, self._skip_push_ss, begin=PUSH_SS, end=PUSH_SS)

    def _count(self, uc, address, size, user):
        self.calls[address] = self.calls.get(address, 0) + 1
        esp = uc.reg_read(UC_X86_REG_ESP)
        self.arguments[address] = struct.unpack('<10I', uc.mem_read(esp + 4, 40))

    def _skip_push_ss(self, uc, address, size, user):
        uc.reg_write(UC_X86_REG_EIP, PUSH_SS + 2)

    def call(self, address, args, ecx=0):
        self.calls = {}
        self.arguments = {}
        esp = STACK + STACK_SIZE - 0x100 - 4 * len(args)
        self.uc.mem_write(esp, struct.pack('<I', STOP) + b''.join(struct.pack('<I', a) for a in args))
        self.uc.reg_write(UC_X86_REG_ESP, esp)
        self.uc.reg_write(UC_X86_REG_ECX, ecx)
        # The game runs with the x87 at 24-bit precision (Direct3D sets it), round to nearest.
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        self.uc.emu_start(address, STOP, count=10000)
        if self.uc.reg_read(UC_X86_REG_EIP) != STOP:
            raise RuntimeError(f'{address:x} did not return')
        return self.uc.reg_read(UC_X86_REG_EAX)


def interesting_float(rng):
    special = [0.0, -0.0, 0.0625, 0.124, 0.125, -0.125, -0.126, 1.0, -1.0, 2999.9, -2999.9,
               4095.875, 4096.0, -4096.0, -4096.125, 8191.9, 1e6, -1e6, 2.7e8, 1.2e9, 3e37,
               float('inf'), float('-inf'), float('nan')]
    pick = rng.random()
    if pick < 0.15:
        return bits(rng.choice(special))
    if pick < 0.25:
        return rng.getrandbits(32)
    if pick < 0.8:
        return bits(rng.uniform(-3000.0, 3000.0))
    return bits(rng.uniform(-1e5, 1e5))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe')
    parser.add_argument('fixture')
    parser.add_argument('--seed', type=int, default=6)
    args = parser.parse_args()
    if hashlib.sha256(Path(args.exe).read_bytes()).hexdigest() != EXE_HASH:
        raise ValueError('Executable bytes differ from the reviewed 1.0 US image')
    exe = Exe(args.exe)
    rng = random.Random(args.seed)
    lines = []

    for _ in range(6000):
        xyz = [interesting_float(rng) for _ in range(3)]
        exe.uc.mem_write(SCRATCH, bytes(0x20))
        exe.call(SET_POSN, xyz, ecx=SCRATCH)
        words = struct.unpack('<hhh', exe.uc.mem_read(SCRATCH + 0x10, 6))
        lines.append('setposn ' + ' '.join(f'{b:08x}' for b in xyz) + ' ' + ' '.join(map(str, words)))

    for present in (0, 1):
        for flags in (0x00, 0x01, 0x08, 0xF7, 0xFF):
            exe.uc.mem_write(SCRATCH, bytes(0x20))
            exe.uc.mem_write(SCRATCH + 4, struct.pack('<I', OBJECT if present else 0))
            exe.uc.mem_write(SCRATCH + 0x1D, bytes([flags]))
            exe.uc.mem_write(OBJECT, struct.pack('<I', VTABLE))
            exe.call(GET_RID, [], ecx=SCRATCH)
            after = struct.unpack('<I', exe.uc.mem_read(SCRATCH + 4, 4))[0]
            flags_after = exe.uc.mem_read(SCRATCH + 0x1D, 1)[0]
            lines.append(f'getrid {present} {flags} {exe.calls.get(WORLD_REMOVE, 0)} '
                         f'{exe.calls.get(DESTRUCTOR, 0)} {int(after != 0)} {flags_after}')

    for _ in range(40):
        shots = []
        for i in range(SHOT_COUNT):
            weapon = rng.choice([37, 37, 41, 42, 22, rng.randint(0, 60)])
            exist = int(rng.random() < 0.6)
            position = [bits(rng.uniform(-3000.0, 3000.0)) for _ in range(3)]
            shots.append((weapon, exist, position))
            record = bytearray(SHOT_SIZE)
            struct.pack_into('<i3I', record, 0, weapon, *position)
            record[0x28] = exist
            exe.uc.mem_write(SHOTS + i * SHOT_SIZE, bytes(record))
        for index in range(SHOT_COUNT):
            weapon, exist, position = shots[index]
            exe.uc.mem_write(OUT, struct.pack('<3I', *(rng.getrandbits(32) for _ in range(3))))
            found = exe.call(FLAME, [index | (rng.getrandbits(24) << 8), OUT]) & 0xFF
            out = struct.unpack('<3I', exe.uc.mem_read(OUT, 12))
            lines.append(f'flame {index} {weapon} {exist} ' + ' '.join(f'{b:08x}' for b in position) +
                         f' {found} ' + ' '.join(f'{b:08x}' for b in out))

    for _ in range(4000):
        centre = [rng.uniform(-3000.0, 3000.0) for _ in range(3)]
        has_object = rng.random() < 0.9
        has_matrix = rng.random() < 0.7
        start = [c + rng.uniform(-12.0, 12.0) for c in centre]
        end = list(start) if rng.random() < 0.1 else [c + rng.uniform(-12.0, 12.0) for c in centre]
        if rng.random() < 0.2:
            # A line passing near the 4 m radius.
            offset = rng.uniform(3.9, 4.1)
            start = [centre[0] - 10.0, centre[1] + offset, centre[2]]
            end = [centre[0] + 10.0, centre[1] + offset, centre[2]]
        centre_bits = [bits(v) for v in centre]
        line_bits = [bits(v) for v in start + end]
        exe.uc.mem_write(SCRATCH, bytes(0x20))
        exe.uc.mem_write(OBJECT, bytes(0x40))
        exe.uc.mem_write(SCRATCH + 4, struct.pack('<I', OBJECT if has_object else 0))
        if has_matrix:
            exe.uc.mem_write(MATRIX + 0x30, struct.pack('<3I', *centre_bits))
            exe.uc.mem_write(OBJECT + 0x14, struct.pack('<I', MATRIX))
            exe.uc.mem_write(OBJECT + 4, struct.pack('<3I', *(rng.getrandbits(32) for _ in range(3))))
        else:
            exe.uc.mem_write(OBJECT + 4, struct.pack('<3I', *centre_bits))
        exe.uc.mem_write(LINE, struct.pack('<3I', *line_bits[:3]))
        exe.uc.mem_write(LINE + 0x10, struct.pack('<3I', *line_bits[3:]))
        exe.call(GUN_SHOT, [LINE, LINE + 0x10], ecx=SCRATCH)
        explosion = exe.arguments.get(ADD_EXPLOSION)
        boom = ' '.join(f'{b:08x}' for b in explosion) if explosion else '-'
        lines.append(f'gunshot {int(has_object)} ' + ' '.join(f'{b:08x}' for b in centre_bits + line_bits) +
                     f' {exe.calls.get(PICKUP_REMOVE, 0)} {boom}')

    Path(args.fixture).parent.mkdir(parents=True, exist_ok=True)
    Path(args.fixture).write_text('\n'.join(lines) + '\n')
    print(f'{len(lines)} cases')


if __name__ == '__main__':
    main()
