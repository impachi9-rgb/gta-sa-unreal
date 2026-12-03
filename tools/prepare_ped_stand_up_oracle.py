"""Run all eight CTaskSimpleStandUp functions of the user's 1.0 US EXE in Unicorn.

Only CAnimManager::BlendAnimation (records the exact clump/group/id/delta and returns
a synthetic association) and CTask::operator new (returns a synthetic allocation) are
services. The constructor, base constructor/destructor, callback setter and task bodies
run unchanged. No clips, converted content or external reference checkout is required.
The generated fixture belongs in the ignored build directory, never in Git.
"""
import argparse
import hashlib
import itertools
from pathlib import Path
import random
import struct

from exe_disasm import Image
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import (
    UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_FPCW,
)

EXE_HASH = '237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059'
TASK, ANIM, PED, CLUMP, CLONE = 0x2000000, 0x2000100, 0x2000200, 0x2000300, 0x2000400
STACK, STOP = 0x3000000, 0x3100000
CONSTRUCT, TYPE, CLONE_FN, DESTROY = 0x6312E0, 0x631310, 0x636310, 0x631320
ABORT, FINISH, START, PROCESS = 0x631380, 0x631400, 0x631410, 0x637D60
BLEND, ALLOCATE, FINISH_CB, DEFAULT_CB = 0x4D4610, 0x61A5A0, 0x631400, 0x4D1390


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


class Oracle:
    def __init__(self, path):
        image = Image(path)
        self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        self.uc.mem_map(0, 0x1000)  # FS:[0], exception registration in Clone and destructor
        self.uc.mem_map(0x400000, 0x1200000)
        self.uc.mem_map(TASK, 0x1000)
        self.uc.mem_map(STACK, 0x10000)
        self.uc.mem_map(STOP, 0x1000)
        for va, size, raw in image.sections:
            self.uc.mem_write(va, image.data[raw:raw + size])
        for address in (BLEND, ALLOCATE):
            self.uc.hook_add(UC_HOOK_CODE, self.service, begin=address, end=address)
        self.request = [0, 0, 0, 0]

    def read(self, address):
        return struct.unpack('<I', self.uc.mem_read(address, 4))[0]

    def write(self, address, value):
        self.uc.mem_write(address, struct.pack('<I', value))

    def service(self, uc, address, size, user):
        sp = uc.reg_read(UC_X86_REG_ESP)
        if address == BLEND:
            clump, group, anim, delta = struct.unpack('<4I', uc.mem_read(sp + 4, 16))
            if clump != CLUMP:
                raise AssertionError('wrong clump passed to BlendAnimation')
            self.request = [self.request[0] + 1, group, anim, delta]
            result = ANIM
        else:
            if self.read(sp + 4) != 0x10:
                raise AssertionError('wrong task allocation size')
            result = CLONE
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4)  # both services are cdecl
        uc.reg_write(UC_X86_REG_EIP, self.read(sp))

    def call(self, address, args=(), this=TASK):
        sp = STACK + 0xF000
        self.uc.mem_write(sp, struct.pack('<I', STOP) + b''.join(struct.pack('<I', a & 0xFFFFFFFF) for a in args))
        self.uc.reg_write(UC_X86_REG_ESP, sp)
        self.uc.reg_write(UC_X86_REG_ECX, this)
        self.uc.reg_write(UC_X86_REG_EAX, 0)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        self.uc.emu_start(address, STOP, count=1000)
        if self.uc.reg_read(UC_X86_REG_EIP) != STOP:
            raise RuntimeError(f'{address:x} did not return')
        return self.uc.reg_read(UC_X86_REG_EAX)

    def case(self, op, sit, finished, present, flags, delta, priority):
        self.uc.mem_write(TASK, bytes(0x1000))
        self.write(PED + 0x18, CLUMP)
        self.call(CONSTRUCT, (sit,))
        self.uc.mem_write(TASK + 9, bytes([finished]))
        self.write(TASK + 0xC, ANIM if present else 0)
        self.uc.mem_write(ANIM + 0x2E, struct.pack('<H', flags))
        self.write(ANIM + 0x1C, delta)
        if present:
            self.call(0x4CEBE0, (FINISH_CB, TASK), ANIM)
        self.request = [0, 0, 0, 0]
        result, out = 0, TASK
        if op == 0:
            self.call(CONSTRUCT, (sit,))
        elif op == 1:
            result = self.call(TYPE)
        elif op == 2:
            out = self.call(CLONE_FN)
            if out != CLONE:
                raise AssertionError('Clone did not return its allocation')
        elif op == 3:
            self.call(DESTROY)
        elif op == 4:
            result = self.call(ABORT, (PED, priority, 0)) & 0xFF
        elif op == 5:
            self.call(FINISH, (ANIM, TASK), 0)
        elif op == 6:
            self.call(START, (PED,))
        elif op == 7:
            result = self.call(PROCESS, (PED,)) & 0xFF
        state = [0, 0, 0] if op == 3 else [
            self.uc.mem_read(out + 8, 1)[0], self.uc.mem_read(out + 9, 1)[0], int(self.read(out + 0xC) != 0)]
        callback = self.read(ANIM + 0x34)
        if callback not in (0, FINISH_CB, DEFAULT_CB):
            raise AssertionError(f'unexpected callback {callback:x}')
        if callback == FINISH_CB and self.read(ANIM + 0x38) != TASK:
            raise AssertionError('wrong callback task')
        if callback == DEFAULT_CB and self.read(ANIM + 0x38) != 0:
            raise AssertionError('default callback retained task data')
        association = [struct.unpack('<H', self.uc.mem_read(ANIM + 0x2E, 2))[0],
                       self.read(ANIM + 0x1C), self.read(ANIM + 0x30), int(callback == FINISH_CB)]
        return [result] + state + association + self.request


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    args = parser.parse_args()
    if hashlib.sha256(args.exe.read_bytes()).hexdigest() != EXE_HASH:
        raise ValueError('Executable differs from the reviewed 1.0 US image')
    oracle = Oracle(args.exe)
    cases = []
    # Full control-flow cross product; nonstandard priorities take the leisure branch too.
    for op, sit, finished, present, flags, delta, priority in itertools.product(
            range(8), range(2), range(2), range(2), (0, 1, 4, 0xFFFF),
            (bits(0.0), bits(-0.0), bits(3.25), bits(-17.5)), (-1, 0, 1, 2, 3)):
        if op == 0 and (finished or present):
            continue
        cases.append((op, sit, finished, present, flags, delta, priority))
    rng = random.Random(342)
    for _ in range(1000):
        cases.append((rng.randrange(1, 8), rng.randrange(2), rng.randrange(2), rng.randrange(2),
                      rng.randrange(65536), bits(rng.uniform(-2000, 2000)), rng.choice((-100, 0, 1, 2, 100))))
    lines = [' '.join(map(str, case + tuple(oracle.case(*case)))) for case in cases]
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    args.fixture.write_text('\n'.join(lines) + '\n', encoding='utf-8')
    print(f'CTaskSimpleStandUp: {len(cases)} cases, all 8 task functions; BlendAnimation and allocation are services')


if __name__ == '__main__':
    main()
