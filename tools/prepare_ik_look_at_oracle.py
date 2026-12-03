"""Execute all eight 1.0 US CTaskSimpleIKLookAt functions on synthetic state.

Entity references, allocation and IK manager/chain services record their exact ordered
arguments. Task bodies, simple base construction, callback-free getters and the patched
base destructor run unchanged. Uninitialized constructor/chain-less clone timing and
pivot fields are excluded; the scheduler explicitly seeds them for other operations.
Generated output stays in the ignored build tree; only the user's EXE is required.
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
TASK, CLONE, CHAIN, OUT = 0x2000000, 0x2000100, 0x2000200, 0x2000300
ENTITIES, PEDS, STACK, STOP = 0x2001000, 0x2005000, 0x3000000, 0x3100000
CONSTRUCT, TYPE, DESTROY, COPY = 0x633E00, 0x633EE0, 0x633EF0, 0x633F00
CREATE, UPDATE, ENTITY, OFFSET = 0x633FC0, 0x634050, 0x634120, 0x634130
REGISTER, CLEANUP, ADD, REMOVE = 0x571B70, 0x571A00, 0x618750, 0x618170
CLAMP, UPDATE_ENTITY, UPDATE_OFFSET, UPDATE_TARGET, ALLOCATE = 0x618520, 0x617E00, 0x617E20, 0x617E50, 0x61A5A0
ARG_COUNTS = {REGISTER: 1, CLEANUP: 1, ADD: 15, REMOVE: 1, CLAMP: 5,
              UPDATE_ENTITY: 1, UPDATE_OFFSET: 4, UPDATE_TARGET: 1, ALLOCATE: 1}


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def entity_pointer(handle):
    return ENTITIES + handle * 0x100 if handle else 0


def ped_pointer(handle):
    return PEDS + handle * 0x100 if handle else 0


def handle(pointer):
    if not pointer:
        return 0
    value = (pointer - ENTITIES) // 0x100
    if pointer != entity_pointer(value) or value not in (1, 2):
        raise AssertionError(f'unknown entity pointer {pointer:x}')
    return value


class Oracle:
    def __init__(self, path):
        image = Image(path)
        self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        self.uc.mem_map(0, 0x1000)  # FS:[0] exception registration
        self.uc.mem_map(0x400000, 0x1200000)
        self.uc.mem_map(TASK, 0x10000)
        self.uc.mem_map(STACK, 0x10000)
        self.uc.mem_map(STOP, 0x1000)
        for va, size, raw in image.sections:
            self.uc.mem_write(va, image.data[raw:raw + size])
        for address in ARG_COUNTS:
            self.uc.hook_add(UC_HOOK_CODE, self.service, begin=address, end=address)
        self.events = []
        self.allow_add = True

    def words(self, address, count=1):
        return list(struct.unpack(f'<{count}I', self.uc.mem_read(address, count * 4)))

    def write(self, address, value):
        self.uc.mem_write(address, struct.pack('<I', value & 0xFFFFFFFF))

    def event(self, kind, args):
        self.events.extend([kind, len(args), *[a & 0xFFFFFFFF for a in args]])

    def service(self, uc, address, size, user):
        sp = uc.reg_read(UC_X86_REG_ESP)
        args = self.words(sp + 4, ARG_COUNTS[address])
        this = uc.reg_read(UC_X86_REG_ECX)
        result = 0
        if address in (REGISTER, CLEANUP):
            if args[0] not in (TASK + 0x28, CLONE + 0x28) or self.words(args[0])[0] != this:
                raise AssertionError('wrong registered reference address or entity')
            self.event(1 if address == REGISTER else 2, [handle(this), int(args[0] == CLONE + 0x28)])
        elif address == ADD:
            if this != 0xC15448 or args[0] != 0x858B54:
                raise AssertionError('wrong IK manager or name')
            ped = (args[2] - PEDS) // 0x100 if args[2] else 0
            if args[2] != ped_pointer(ped) or ped not in (0, 1, 2):
                raise AssertionError('wrong ped')
            self.event(3, [args[1], ped, *args[3:8], handle(args[8]), *args[9:]])
            result = CHAIN if self.allow_add else 0
        elif address == REMOVE:
            if this != 0xC15448 or args[0] != CHAIN:
                raise AssertionError('wrong chain removal')
            self.event(5, [1])
        elif address == ALLOCATE:
            if args != [0x5C]:
                raise AssertionError('wrong allocation size')
            result = CLONE
        else:
            if this != CHAIN:
                raise AssertionError('wrong chain receiver')
            if address == CLAMP:
                self.event(4, args)
            elif address == UPDATE_ENTITY:
                self.event(6, [handle(args[0])])
            elif address == UPDATE_OFFSET:
                self.event(7, args)
            elif address == UPDATE_TARGET:
                self.event(8, args)
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + (0 if address == ALLOCATE else 4 * len(args)))
        uc.reg_write(UC_X86_REG_EIP, self.words(sp)[0])

    def call(self, address, args=(), this=TASK):
        sp = STACK + 0xF000
        self.uc.mem_write(sp, struct.pack('<I', STOP) + b''.join(struct.pack('<I', a & 0xFFFFFFFF) for a in args))
        self.uc.reg_write(UC_X86_REG_ESP, sp)
        self.uc.reg_write(UC_X86_REG_ECX, this)
        self.uc.reg_write(UC_X86_REG_EAX, 0)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        self.uc.emu_start(address, STOP, count=4000)
        if self.uc.reg_read(UC_X86_REG_EIP) != STOP:
            raise RuntimeError(f'{address:x} did not return')
        return self.uc.reg_read(UC_X86_REG_EAX)

    def snapshot(self, task, progress_defined):
        if not task:
            return [0] * 22
        s16 = lambda offset: struct.unpack('<h', self.uc.mem_read(task + offset, 2))[0] & 0xFFFFFFFF
        b = lambda offset: self.uc.mem_read(task + offset, 1)[0]
        priority = struct.unpack('<b', self.uc.mem_read(task + 0x59, 1))[0] & 0xFFFFFFFF
        state = [*self.words(task + 8, 2), int(self.words(task + 0x10)[0] != 0), s16(0x18),
                 *self.words(task + 0x1C, 3), handle(self.words(task + 0x28)[0]),
                 *self.words(task + 0x2C, 5), b(0x40), *self.words(task + 0x44, 5),
                 b(0x58), priority, s16(0x16)]
        if len(state) != 22:
            raise AssertionError('snapshot field count')
        if not progress_defined:
            for index in (15, 16, 17, 21):
                state[index] = 0  # genuinely unspecified in the EXE constructor
        return state

    def case(self, data):
        op, has_chain, allow_add, invalidated, now, ped, priority, ignored = data[:8]
        initial, updated, progress = data[8:17], data[17:26], data[26:32]
        self.uc.mem_write(TASK, bytes([0xA5]) * 0x400)
        self.events = []
        self.allow_add = True
        args = [0, entity_pointer(initial[0]), *initial[1:], priority]
        self.call(CONSTRUCT, args)
        result = [0] * 4
        out, defined = TASK, op != 0
        if op != 0:
            if has_chain:
                self.call(CREATE, [ped_pointer(ped)])
            for offset, value in zip((0x44, 0x48, 0x4C, 0x50), progress[:4]):
                self.write(TASK + offset, value)
            self.uc.mem_write(TASK + 0x16, struct.pack('<H', progress[4] & 0xFFFF))
            self.write(TASK + 0x54, progress[5])
            if invalidated:
                self.write(TASK + 0x28, 0)
            self.events = []
            self.allow_add = bool(allow_add)
            if op == 1:
                result[0] = self.call(TYPE)
            elif op == 2:
                self.call(DESTROY)
                out = 0
            elif op == 3:
                out = self.call(COPY)
                if out != CLONE:
                    raise AssertionError('Clone did not return its allocation')
                defined = bool(has_chain)
            elif op == 4:
                result[0] = self.call(CREATE, [ped_pointer(ped)]) & 0xFF
            elif op == 5:
                self.write(0xB7CB84, now)
                self.call(UPDATE, [0, ped_pointer(ped), entity_pointer(updated[0]), *updated[1:], ignored])
            elif op == 6:
                result[0] = handle(self.call(ENTITY))
            elif op == 7:
                self.call(OFFSET, [OUT])
                result[1:] = self.words(OUT, 3)
        return result + self.snapshot(out, defined) + [len(self.events)] + self.events


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    args = parser.parse_args()
    if hashlib.sha256(args.exe.read_bytes()).hexdigest() != EXE_HASH:
        raise ValueError('Executable differs from the reviewed 1.0 US image')
    oracle = Oracle(args.exe)
    rng = random.Random(340)
    edges = (0, 1, 0xFFFFFFFF, 0x7FFFFFFF, 0x80000000)
    floats = (0, 0x80000000, bits(0.05), bits(-7.25), 0x7F800000, 0xFF800000, 0x7FC12345)

    def info(entity):
        return [entity, rng.choice(edges), rng.choice(edges), *[rng.choice(floats) for _ in range(3)],
                rng.randrange(2), rng.choice(floats), rng.choice(edges)]

    cases = []
    for op in range(8):
        for chain in range(2):
            for invalid in range(2):
                for first in range(3):
                    for second in range(3):
                        for allowed in range(2):
                            cases.append([op, chain, allowed, invalid, rng.choice(edges), rng.randrange(3),
                                          rng.choice((-129, -128, -1, 0, 127, 128, 255, 256, 0x123456FF)),
                                          rng.getrandbits(32), *info(first), *info(second), rng.choice(floats),
                                          rng.getrandbits(32), rng.choice(floats), rng.getrandbits(32),
                                          rng.getrandbits(32), rng.randrange(2)])
    for _ in range(2000):
        cases.append([rng.randrange(8), rng.randrange(2), rng.randrange(2), rng.randrange(2), rng.getrandbits(32),
                      rng.randrange(3), rng.getrandbits(32), rng.getrandbits(32), *info(rng.randrange(3)),
                      *info(rng.randrange(3)), rng.getrandbits(32), rng.getrandbits(32), rng.getrandbits(32),
                      rng.getrandbits(32), rng.getrandbits(32), rng.randrange(2)])
    lines = []
    for case in cases:
        if len(case) != 32:
            raise AssertionError('input field count')
        lines.append(' '.join(str(x & 0xFFFFFFFF) for x in case + oracle.case(case)))
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    args.fixture.write_text('\n'.join(lines) + '\n', encoding='ascii')
    print(f'CTaskSimpleIKLookAt: {len(cases)} cases, 8 task functions, ordered reference/IK service traces')


if __name__ == '__main__':
    main()
