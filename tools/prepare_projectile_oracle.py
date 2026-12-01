"""Run the thrown branches of CProjectileInfo::AddProjectile (0x737C80, 1.0 US) in Unicorn.

Usage: python tools/prepare_projectile_oracle.py <gta_sa.exe> <fixture> [--cases N]

Execution starts after the SEH prologue at 0x737CBA (ebp = creator, edi = type, esi = 0, the
arguments on the stack where the prologue leaves them) with the x87 precision control at 24 bits,
and stops at 0x73836A, the end of the launch switch, before the object pool. CMatrix::SetTranslate
(0x59AF40), CMatrix::RotateZ (0x59B390) and CGeneral::LimitRadianAngle (0x53CB50) run unmodified.
Nothing is substituted. The fixture lists the inputs and the launch locals (matrix, move speed,
fuse time, elasticity, the two flags); it is derived data and stays in the build directory.
"""
import argparse
import math
import random
import struct
from pathlib import Path

from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EBP, UC_X86_REG_EDI, UC_X86_REG_ESI, UC_X86_REG_ESP, UC_X86_REG_EAX

START, STOP = 0x737CBA, 0x73836A
NOW = 0xB7CB84
STACK, CREATOR, MATRIX, CODE = 0x6000000, 0x6100000, 0x6100800, 0x6200000
TYPES = [16, 17, 18, 39]


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


def load(uc, exe):
    data = Path(exe).read_bytes()
    pe = struct.unpack_from('<I', data, 0x3C)[0]
    count = struct.unpack_from('<H', data, pe + 6)[0]
    optional = struct.unpack_from('<H', data, pe + 20)[0]
    for i in range(count):
        o = pe + 24 + optional + 40 * i
        vsize, va, rsize, raw = struct.unpack_from('<IIII', data, o + 8)
        base = 0x400000 + va
        start, end = base & ~0xFFF, (base + max(vsize, rsize) + 0xFFF) & ~0xFFF
        uc.mem_map(start, end - start)
        uc.mem_write(base, data[raw:raw + min(rsize, vsize or rsize)])


def run(uc, case):
    uc.mem_write(STACK, bytes(0x10000))
    uc.mem_write(CREATOR, bytes(0x200))
    sp = STACK + 0x8000
    uc.mem_write(sp + 0xC4, struct.pack('<Ii3ff', CREATOR, case['type'], *case['origin'], case['force']))
    uc.mem_write(NOW, struct.pack('<I', case['now']))
    uc.mem_write(CREATOR + 0x10, struct.pack('<f', case['heading']))
    uc.mem_write(CREATOR + 0x14, struct.pack('<I', MATRIX if case['hasMatrix'] else 0))
    uc.mem_write(CREATOR + 0x22, struct.pack('<h', case['model']))
    uc.mem_write(CREATOR + 0x36, struct.pack('<B', case['entityType']))
    uc.mem_write(CREATOR + 0x44, struct.pack('<3f', *case['moveSpeed']))
    uc.mem_write(MATRIX + 0x10, struct.pack('<3f', *case['forward']))
    uc.reg_write(UC_X86_REG_ESP, sp)
    uc.reg_write(UC_X86_REG_EBP, CREATOR)
    uc.reg_write(UC_X86_REG_EDI, case['type'])
    uc.reg_write(UC_X86_REG_ESI, 0)
    uc.reg_write(UC_X86_REG_EAX, 0)
    uc.emu_start(CODE, STOP, count=100000)
    if uc.reg_read(UC_X86_REG_ESP) != sp:
        raise RuntimeError('stack moved')
    m = struct.unpack('<16I', uc.mem_read(sp + 0x3C, 64))
    rest = struct.unpack('<3I', uc.mem_read(sp + 0x1C, 12)) + struct.unpack('<II', uc.mem_read(sp + 0x34, 8)) + struct.unpack('<BB', uc.mem_read(sp + 0x1A, 2))
    return list(m[0:3]) + list(m[4:7]) + list(m[8:11]) + list(m[12:15]) + list(rest)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe')
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--cases', type=int, default=4000)
    args = parser.parse_args()
    uc = Uc(UC_ARCH_X86, UC_MODE_32)
    load(uc, args.exe)
    uc.mem_map(STACK, 0x10000)
    uc.mem_map(CREATOR, 0x100000)
    uc.mem_map(CODE, 0x1000)
    # fldcw [CODE+0x10]; jmp START  -- precision control 24 bits, round to nearest
    uc.mem_write(CODE, b'\xd9\x2d' + struct.pack('<I', CODE + 0x10) + b'\xe9' + struct.pack('<i', START - (CODE + 11)))
    uc.mem_write(CODE + 0x10, struct.pack('<H', 0x007F))
    rng = random.Random(1)
    lines = []
    for index in range(args.cases):
        angle = rng.uniform(-7.0, 7.0)
        case = {
            'type': TYPES[index % len(TYPES)],
            'origin': [f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-50, 500))],
            'force': f32(rng.choice([0.0, 1.0, rng.uniform(0, 1), rng.uniform(-0.5, 2.0)])),
            'now': rng.randrange(0, 1 << 32),
            'heading': f32(rng.uniform(-3.2, 3.2)),
            'hasMatrix': rng.random() < 0.8,
            'model': rng.choice([0, 0x195, 400, 405, 0x195]),
            'entityType': rng.choice([2, 3, 3, 4]),
            'moveSpeed': [f32(rng.uniform(-1, 1)) for _ in range(3)],
            'forward': [f32(-math.sin(angle) * rng.uniform(0.5, 1.0)), f32(math.cos(angle)), f32(rng.uniform(-0.3, 0.3))],
        }
        result = run(uc, case)
        inputs = [case['type'], *map(bits, case['origin']), bits(case['force']), case['now'], bits(case['heading']),
                  int(case['hasMatrix']), case['model'] & 0xFFFF, case['entityType'], *map(bits, case['moveSpeed']),
                  *map(bits, case['forward'])]
        lines.append(' '.join('%x' % v for v in inputs + result))
    lines += update_cases(args.exe, args.cases, rng)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    args.fixture.write_text('\n'.join(lines) + '\n')
    print('wrote %d cases to %s' % (len(lines), args.fixture))




# ---- CProjectileInfo::Update (0x738B20), the thrown branches -------------------------------------
# The whole function runs with slot 0 active and the other 31 inactive. Substituted and recorded:
# CPed::IsPointerValid (0x5E4220, true), CPed::IsPlayer (0x5DF8F0), CPed::GetWeaponSlot (0x5DF200,
# slot 12), CGeneral::GetRandomNumberInRange (0x407180), CWorld::SetPedsChoking (0x565800),
# CWorld::GetIsLineOfSightClear (0x56A490, the recorded collision result) and
# CProjectileInfo::RemoveProjectile (0x7388F0).
INFO, OBJECTS, REPLAY = 0xC891A8, 0xC89110, 0xA43088
OBJ, OBJ_MATRIX, PED, PED_MATRIX = 0x6100000, 0x6100400, 0x6101000, 0x6101800
STUBS = {0x5E4220: 0, 0x5DF8F0: 0, 0x5DF200: 4, 0x407180: 0, 0x565800: 0, 0x56A490: 0, 0x7388F0: 0}
UPDATE_TYPES = [16, 17, 18, 39]


class UpdateOracle:
    def __init__(self, exe):
        self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        load(self.uc, exe)
        self.uc.mem_map(STACK, 0x10000)
        self.uc.mem_map(OBJ, 0x100000)
        self.uc.mem_map(CODE, 0x1000)
        # fldcw [CODE+0x20]; call Update; (stop here)
        code = b'\xd9\x2d' + struct.pack('<I', CODE + 0x20) + b'\xe8' + struct.pack('<i', 0x738B20 - (CODE + 11))
        self.uc.mem_write(CODE, code)
        self.stop = CODE + 11
        self.uc.mem_write(CODE + 0x20, struct.pack('<H', 0x007F))
        for address in STUBS:
            self.uc.hook_add(UC_HOOK_CODE, self.stub, begin=address, end=address)

    def stub(self, uc, address, size, user):
        from unicorn.x86_const import UC_X86_REG_EIP
        sp = uc.reg_read(UC_X86_REG_ESP)
        ret = struct.unpack('<I', uc.mem_read(sp, 4))[0]
        c = self.case
        result = 0
        if address == 0x5E4220:
            result = 1
        elif address == 0x5DF8F0:
            result = c['isPlayer']
        elif address == 0x5DF200:
            result = 12
        elif address == 0x407180:
            self.out['rand'] = 1
            result = c['random']
        elif address == 0x565800:
            self.out['choke'] = 1
        elif address == 0x56A490:
            self.out['los'] = 1
            result = c['los']
        elif address == 0x7388F0:
            self.out['remove'] = 1
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + STUBS[address])
        uc.reg_write(UC_X86_REG_EIP, ret)

    def run(self, c):
        uc = self.uc
        self.case, self.out = c, {'rand': 0, 'choke': 0, 'los': 0, 'remove': 0}
        uc.mem_write(INFO, bytes(0x24 * 32))
        uc.mem_write(OBJECTS, bytes(4 * 32))
        uc.mem_write(OBJ, bytes(0x2000))
        uc.mem_write(REPLAY, b'\x00')
        uc.mem_write(NOW, struct.pack('<I', c['now']))
        creator = PED if c['hasCreator'] else 0
        uc.mem_write(INFO, struct.pack('<iIIIB', c['type'], creator, 0, c['fuse'], 1))
        uc.mem_write(INFO + 0x14, struct.pack('<3f', *c['last']))
        uc.mem_write(OBJECTS, struct.pack('<I', OBJ))
        uc.mem_write(OBJ + 0x14, struct.pack('<I', OBJ_MATRIX))
        uc.mem_write(OBJ_MATRIX + 0x30, struct.pack('<3f', *c['pos']))
        uc.mem_write(OBJ + 0x40, struct.pack('<I', 0x200 if c['collided'] else 0))
        uc.mem_write(OBJ + 0x44, struct.pack('<3f', *c['speed']))
        uc.mem_write(OBJ + 0x9C, struct.pack('<f', c['elasticity']))
        uc.mem_write(PED + 0x14, struct.pack('<I', PED_MATRIX))
        uc.mem_write(PED + 0x36, struct.pack('<B', c['creatorType']))
        uc.mem_write(PED_MATRIX + 0x30, struct.pack('<3f', *c['creatorPos']))
        uc.mem_write(PED + 12 * 0x1C + 0x5A0, struct.pack('<i', c['slotType']))
        uc.mem_write(PED + 12 * 0x1C + 0x5AC, struct.pack('<i', c['ammo']))
        uc.reg_write(UC_X86_REG_ESP, STACK + 0x8000)
        uc.emu_start(CODE, self.stop, count=2000000)
        info = struct.unpack('<iIIIB', uc.mem_read(INFO, 17))
        last = struct.unpack('<3I', uc.mem_read(INFO + 0x14, 12))
        elasticity, = struct.unpack('<I', uc.mem_read(OBJ + 0x9C, 4))
        o = self.out
        return [elasticity, info[3], *last, o['remove'], o['choke'], o['rand'], o['los']]


def update_cases(exe, count, rng):
    oracle = UpdateOracle(exe)
    lines = []
    small = lambda: f32(rng.choice([rng.uniform(-0.06, 0.06), rng.uniform(-1, 1), 0.05, -0.05, 0.0]))
    for index in range(count):
        t = UPDATE_TYPES[index % len(UPDATE_TYPES)]
        now = rng.choice([rng.randrange(0, 1 << 32), rng.randrange(0, 40000), 0xFFFFFF00 + rng.randrange(256)])
        fuse = rng.choice([0, (now + rng.randrange(-30000, 30000)) & 0xFFFFFFFF, now, (now + 17500) & 0xFFFFFFFF,
                           (now + 17501) & 0xFFFFFFFF, (now - 1) & 0xFFFFFFFF])
        pos = [f32(rng.uniform(-100, 100)) for _ in range(3)]
        last = [f32(p + rng.uniform(-2, 2)) for p in pos]
        creator_pos = [f32(l + rng.choice([rng.uniform(-1, 1), rng.uniform(-3, 3)])) for l in last]
        if rng.random() < 0.15:
            # the molotov's distance test at exactly 2.0 (1 + 1 + 0 on whole coordinates)
            last = [float(rng.randrange(-50, 50)) for _ in range(3)]
            creator_pos = [last[0] + rng.choice([1.0, -1.0]), last[1] + rng.choice([1.0, -1.0]), last[2]]
        c = {'type': t, 'now': now, 'fuse': fuse, 'elasticity': f32(rng.choice([0.5, 0.03, 0.75, 0.1, rng.uniform(0, 1)])),
             'speed': [small() for _ in range(3)], 'pos': pos, 'last': last, 'collided': int(rng.random() < 0.3),
             'hasCreator': int(t == 39 or rng.random() < 0.8), 'creatorType': rng.choice([2, 3, 3, 4]),
             'creatorPos': creator_pos, 'isPlayer': int(rng.random() < 0.5),
             'slotType': rng.choice([40, 40, 0, 39]), 'ammo': rng.choice([0, 1, 5]),
             'random': rng.randrange(0, 100), 'los': int(rng.random() < 0.5)}
        result = oracle.run(c)
        inputs = [t, now, fuse, bits(c['elasticity']), *map(bits, c['speed']), *map(bits, pos), *map(bits, last),
                  c['collided'], c['hasCreator'], c['creatorType'], *map(bits, creator_pos), c['isPlayer'],
                  c['slotType'] & 0xFFFFFFFF, c['ammo'], c['random'], c['los']]
        lines.append('u ' + ' '.join('%x' % v for v in inputs + result))
    return lines


if __name__ == '__main__':
    main()
