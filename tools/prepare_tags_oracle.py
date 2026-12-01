"""Run CTagManager of gta_sa.exe 1.0 US in Unicorn and write a fixture.

Usage: python tools/prepare_tags_oracle.py <gta_sa.exe> <fixture> [--seed N]

Each case fills ms_tagDesc (0xA9A8C0), ms_numTags (0xA9AD70) and ms_numTagged (0xA9AD74) with
synthetic entities (no matrix, no RpAtomic: the position at +4) and runs one function with the
x87 precision control at 24 bits and an empty x87 stack:
  pct      GetPercentageTaggedInArea (0x49D0B0)   -> the int it returns
  near     GetNearestTag (0x49D160, a CVector*)   -> the index of the entity it returns
  area     SetAlphaInArea (0x49CFE0)              -> every alpha, ms_numTagged
  set      SetAlpha(CEntity&, alpha) (0x49CEC0)   -> every alpha, ms_numTagged, the
           CGarages::TriggerMessage call (0x447B80, a recorded stub) or none
The rectangles come from ScriptTagRect's rule (cases 0x0702/0x0703); positions sit on a 0.5 m
grid so that many lie on the borders. The fixture is derived data for tests/tags_comparison.cpp
and stays in the build tree. Needs unicorn.
"""
import argparse
import hashlib
from pathlib import Path
import random
import struct

from exe_disasm import Image
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_FPCW

EXE_HASH = '237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059'
RETURN = 0x3000000
STACK = 0x20F0000
ENTITIES = 0x5000000
DESC, NUM_TAGS, NUM_TAGGED = 0xA9A8C0, 0xA9AD70, 0xA9AD74
WIDESCREEN = 0xB6F065
TRIGGER_MESSAGE = 0x447B80


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


class Emu:
    def __init__(self, executable):
        if hashlib.sha256(Path(executable).read_bytes()).hexdigest() != EXE_HASH:
            raise ValueError('Executable bytes differ from the reviewed 1.0 US image')
        image = Image(Path(executable))
        self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        self.uc.mem_map(0x400000, 0x1200000)
        self.uc.mem_map(0x2000000, 0x100000)
        self.uc.mem_map(RETURN, 0x100000)
        self.uc.mem_map(ENTITIES, 0x100000)
        for va, size, raw in image.sections:
            self.uc.mem_write(va, image.data[raw:raw + size])
        self.uc.mem_write(RETURN, b'\xC3' * 0x400)
        self.messages = []
        self.uc.hook_add(UC_HOOK_CODE, self.trigger, begin=TRIGGER_MESSAGE, end=TRIGGER_MESSAGE)

    def trigger(self, uc, address, size, user):
        sp = uc.reg_read(UC_X86_REG_ESP)
        ret, text, number, time, number2 = struct.unpack('<IIiIi', uc.mem_read(sp, 20))
        label = bytes(uc.mem_read(text, 8)).split(b'\0')[0].decode()
        self.messages.append(f'{label} {number} {time} {number2}')
        uc.reg_write(UC_X86_REG_EIP, ret)
        uc.reg_write(UC_X86_REG_ESP, sp + 4)  # __cdecl: the caller pops

    def setup(self, tags, wide):
        for i, (x, y, z, alpha) in enumerate(tags):
            entity = ENTITIES + i * 0x40
            self.uc.mem_write(entity, bytes(0x40))
            self.uc.mem_write(entity + 4, struct.pack('<fff', x, y, z))
            self.uc.mem_write(DESC + i * 8, struct.pack('<IB3x', entity, alpha))
        tagged = sum(1 for t in tags if t[3] > 0xE4)
        self.uc.mem_write(NUM_TAGS, struct.pack('<ii', len(tags), tagged))
        self.uc.mem_write(WIDESCREEN, bytes([wide]))
        self.messages = []

    def call(self, address, args):
        self.uc.mem_write(STACK, struct.pack('<I', RETURN) + b''.join(struct.pack('<I', a & 0xFFFFFFFF) for a in args))
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        entry, cw, target = RETURN + 0x800, RETURN + 0x7F0, RETURN + 0x7F4
        self.uc.mem_write(cw, struct.pack('<HxxI', 0x7F, address))
        self.uc.mem_write(entry, b'\xDB\xE3' + b'\xD9\x2D' + struct.pack('<I', cw) + b'\xFF\x25' + struct.pack('<I', target))
        self.uc.emu_start(entry, RETURN, count=200_000)
        if self.uc.reg_read(UC_X86_REG_EIP) != RETURN:
            raise RuntimeError(f'{address:x} did not return')
        return self.uc.reg_read(UC_X86_REG_EAX)

    def state(self, count):
        alphas = [self.uc.mem_read(DESC + i * 8 + 4, 1)[0] for i in range(count)]
        tagged = struct.unpack('<i', self.uc.mem_read(NUM_TAGGED, 4))[0]
        return ' '.join(map(str, alphas)) + f' | {tagged}'


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe')
    parser.add_argument('fixture')
    parser.add_argument('--seed', type=int, default=229)
    args = parser.parse_args()
    emu = Emu(args.exe)
    rng = random.Random(args.seed)
    rect_area = 0x2080000

    def coord():
        return rng.randint(-40, 40) * 0.5

    def alpha():
        return rng.choice([0, 0, 8, 228, 229, 247, 255, rng.randint(0, 255)])

    def rect():
        x1, y1, x2, y2 = coord(), coord(), coord(), coord()
        # ScriptTagRect: left, top (larger y), right, bottom.
        return (min(x1, x2), max(y1, y2), max(x1, x2), min(y1, y2)), (x1, y1, x2, y2)

    lines = []
    for case in range(6000):
        count = rng.choice([1, 2, 3, 5, 7, 10, 17, 30]) if case % 50 else 0
        tags = [(coord(), coord(), rng.uniform(0, 30), alpha()) for _ in range(count)]
        if count and rng.random() < 0.2:
            tags[rng.randrange(count)] = tags[0][:3] + (alpha(),)  # an equal position
        wide = 1 if rng.random() < 0.2 else 0
        head = f'{count} {wide} ' + ' '.join(f'{bits(x):x} {bits(y):x} {bits(z):x} {a}' for x, y, z, a in tags)
        kind = case % 4 if count else 0
        if kind == 0:
            r, raw = rect()
            emu.setup(tags, wide)
            emu.uc.mem_write(rect_area, struct.pack('<ffff', *r))
            result = emu.call(0x49D0B0, [rect_area])
            result = struct.unpack('<i', struct.pack('<I', result))[0]
            lines.append(f'pct {head} ; ' + ' '.join(f'{bits(v):x}' for v in raw) + f' ; {result}')
        elif kind == 1:
            x, y = coord(), coord()
            emu.setup(tags, wide)
            emu.uc.mem_write(rect_area, struct.pack('<fff', x, y, 0.0))
            entity = emu.call(0x49D160, [rect_area])
            lines.append(f'near {head} ; {bits(x):x} {bits(y):x} ; {(entity - ENTITIES) // 0x40}')
        elif kind == 2:
            r, raw = rect()
            a = alpha()
            emu.setup(tags, wide)
            emu.uc.mem_write(rect_area, struct.pack('<ffff', *r))
            emu.call(0x49CFE0, [rect_area, a])
            lines.append(f'area {head} ; ' + ' '.join(f'{bits(v):x}' for v in raw) + f' {a} ; {emu.state(count)}')
        else:
            index = rng.randrange(count)
            a = alpha()
            emu.setup(tags, wide)
            emu.call(0x49CEC0, [ENTITIES + index * 0x40, a])
            message = emu.messages[0] if emu.messages else 'none'
            lines.append(f'set {head} ; {index} {a} ; {emu.state(count)} ; {message}')
    Path(args.fixture).parent.mkdir(parents=True, exist_ok=True)
    Path(args.fixture).write_text('\n'.join(lines) + '\n')
    print(f'{len(lines)} cases')


if __name__ == '__main__':
    main()
