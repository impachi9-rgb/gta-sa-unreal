"""The police heli of gta_sa.exe 1.0 US run unmodified in Unicorn: CHeli::GenerateHeli (0x6C6520),
CCarCtrl::FlyAIHeliInCertainDirection (0x429A70), SteerAIHeliAsPoliceHeli (0x42AAD0) and
SteerAIHeliFlyingAwayFromPlayer (0x42ACB0).

Original code runs with CGeneral::GetATanOfXY, CVector::Normalise and CMatrix::SetTranslate.
Replaced by Python stubs answering from a fixed function of their arguments
(tests/police_heli_comparison.cpp computes the same): rand (the MSVC LCG),
CWorld::ProcessLineOfSight, CWorld::FindGroundZForCoord, FindPlayerCoors, FindPlayerPed,
CVehicle::operator new, the CHeli constructor (a zeroed object with a matrix), CWorld::Add and
CVehicle::SetUpDriver. Only generated data is written; no executable bytes are stored.
"""

import argparse
import math
import random
import struct
from pathlib import Path

from surfaces_handling_oracle import Oracle
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

HEAP, PED = 0x5000000, 0x5800000
FLOAT_RETURN, FLOAT_SLOT = 0x3000100, 0x3020080
MATRIX = 0xA00   # the heli's CMatrix, inside its own allocation


def f32(v):
    return struct.unpack('<f', struct.pack('<f', v))[0]


def bits(v):
    return struct.unpack('<I', struct.pack('<f', v))[0]


def los_hit(s, e):
    """The case's world (tests/police_heli_comparison.cpp: LineOfSight)."""
    return (((bits(s[0]) ^ bits(e[1]) ^ (bits(e[2]) >> 3)) >> 9) & 1) != 0


def los_point(s, e):
    return [f32(a + f32(f32(b - a) * 0.5)) for a, b in zip(s, e)]


def ground_z(x, y):
    return f32(((bits(x) ^ bits(y)) >> 12 & 0xFF) * 0.5)


class HeliOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.uc.mem_map(0, 0x1000)
        self.write(0, '<I', 0xFFFFFFFF)
        self.uc.mem_map(HEAP, 0x1000000)
        self.seed = 1
        self.player = [0.0, 0.0, 0.0]
        hooks = {
            0x821B1E: self.rand,
            0x56BA00: self.los,
            0x569660: self.ground,
            0x56E010: self.player_coors,
            0x56E210: lambda uc: self.ret(uc, PED),
            0x6E2D50: lambda uc: self.ret(uc, HEAP),
            0x6C4190: self.construct,
            0x563220: lambda uc: self.ret(uc, 0),
            0x6D1A50: lambda uc: self.ret(uc, 0, 0xC),
        }
        self.hooks = hooks
        for address in hooks:
            self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=address, end=address)

    def dispatch(self, uc, address, size, user):
        self.hooks[address](uc)

    def arg(self, uc, i):
        return self.read(uc.reg_read(UC_X86_REG_ESP) + 4 + 4 * i, '<I')[0]

    def ret(self, uc, value, pop=0):
        sp = uc.reg_read(UC_X86_REG_ESP)
        uc.reg_write(UC_X86_REG_EAX, value)
        uc.reg_write(UC_X86_REG_EIP, self.read(sp, '<I')[0])
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)

    def rand(self, uc):
        self.seed = (self.seed * 214013 + 2531011) & 0xFFFFFFFF
        self.ret(uc, (self.seed >> 16) & 0x7FFF)

    def los(self, uc):
        s = list(self.read(self.arg(uc, 0), '<3f'))
        e = list(self.read(self.arg(uc, 1), '<3f'))
        if los_hit(s, e):
            self.write(self.arg(uc, 2), '<3f', *los_point(s, e))
            self.ret(uc, 1)
        else:
            self.ret(uc, 0)

    def ground(self, uc):
        x, y = self.read(uc.reg_read(UC_X86_REG_ESP) + 4, '<2f')
        self.write(FLOAT_SLOT, '<d', ground_z(x, y))
        uc.reg_write(UC_X86_REG_EIP, FLOAT_RETURN)

    def player_coors(self, uc):
        out = self.arg(uc, 0)
        self.write(out, '<3f', *self.player)
        self.ret(uc, out)

    def construct(self, uc):
        this = uc.reg_read(UC_X86_REG_ECX)
        uc.mem_write(this, bytes(0x1000))
        self.write(this + 0x14, '<I', this + MATRIX)
        self.ret(uc, this, 8)

    def heli_state(self):
        m = self.read(HEAP + MATRIX, '<16f')
        return [m[0], m[1], m[2], m[4], m[5], m[6], m[8], m[9], m[10], m[12], m[13], m[14]]


def make_heli(rng):
    h = math.atan2(rng.uniform(-1, 1), rng.uniform(-1, 1))
    tilt = rng.uniform(-0.3, 0.3) if rng.random() < 0.5 else 0.0
    c, s = math.cos(h), math.sin(h)
    return {
        'matrix': [f32(v) for v in (s, -c, rng.uniform(-0.2, 0.2) if tilt else 0.0,
                                    c, s, tilt, 0.0, 0.0, 1.0,
                                    rng.uniform(-2900, 2900), rng.uniform(-2900, 2900), rng.uniform(-10, 250))],
        'speed': [f32(rng.uniform(-0.6, 0.6)) if rng.random() < 0.9 else 0.0 for _ in range(2)] +
                 [f32(rng.uniform(-0.1, 0.1))],
        'seed': rng.randrange(0x10000),
        'mission': rng.choice([40, 40, 41, 42, 48]),
        'cruise': rng.choice([35, 70, rng.randrange(256)]),
        'cheat': rng.choice([0, 0, 0, rng.randrange(-30, 31)]),
        'reached': rng.choice([0, 10, 25, rng.randrange(60)]),
        'target': [f32(rng.uniform(-3000, 3000)) for _ in range(3)],
        'rc': rng.random() < 0.1,
        'health': f32(rng.choice([1000.0, 250.0, rng.uniform(0, 1000)])),
        'controls': [f32(rng.uniform(-1, 1)) for _ in range(4)],
        'lowest': f32(rng.uniform(0, 40)), 'desired': f32(rng.uniform(0, 100)),
        'minabove': f32(rng.choice([12.0, 27.0, rng.uniform(0, 40)])),
        'stop': rng.random() < 0.3,
    }


def heli_values(h):
    return ([bits(v) for v in h['matrix']] + [bits(v) for v in h['speed']] +
            [h['seed'], h['mission'], h['cruise'], h['cheat'] & 0xFF, h['reached']] +
            [bits(v) for v in h['target']] + [int(h['rc'])] + [bits(h['health'])] +
            [bits(v) for v in h['controls']] + [bits(h['lowest']), bits(h['desired']), bits(h['minabove'])] +
            [int(h['stop'])])


def write_heli(o, h):
    base = HEAP
    o.uc.mem_write(base, bytes(0x1000))
    o.write(base + 0x14, '<I', base + MATRIX)
    m = h['matrix']
    o.write(base + MATRIX, '<16f', m[0], m[1], m[2], 0, m[3], m[4], m[5], 0, m[6], m[7], m[8], 0,
            m[9], m[10], m[11], 0)
    o.write(base + 0x44, '<3f', *h['speed'])
    o.write(base + 0x20, '<H', h['seed'])
    o.write(base + 0x3BA, '<B', h['mission'])
    o.write(base + 0x3D0, '<B', h['cruise'])
    o.write(base + 0x3D9, '<b', h['cheat'])
    o.write(base + 0x3DF, '<B', h['reached'])
    o.write(base + 0x3EC, '<3f', *h['target'])
    o.write(base + 0x42C, '<B', 0x80 if h['rc'] else 0)
    o.write(base + 0x4C0, '<f', h['health'])
    o.write(base + 0x98C, '<4f', *h['controls'])
    o.write(base + 0x9A8, '<3f', h['lowest'], h['desired'], h['minabove'])
    o.write(base + 0x9B8, '<B', int(h['stop']))
    o.write(base + 0x41C, '<I', PED)


def read_result(o):
    base = HEAP
    out = [bits(v) for v in o.read(base + 0x98C, '<4f')]
    out += [bits(v) for v in o.read(base + 0x9A8, '<3f')]
    out += [o.read(base + 0x9B8, '<B')[0], o.read(base + 0x3BA, '<B')[0]]
    out += [bits(v) for v in o.read(base + 0x44, '<3f')]
    out += [bits(v) for v in o.read(base + 0x3EC, '<3f')]
    return out


def main():
    p = argparse.ArgumentParser()
    p.add_argument('exe', type=Path)
    p.add_argument('fixture', type=Path)
    p.add_argument('--cases', type=int, default=3000)
    args = p.parse_args()
    o = HeliOracle(args.exe)
    rng = random.Random(0x429A70)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    with args.fixture.open('w', encoding='ascii', newline='\n') as f:
        f.write('%d\n' % args.cases)
        for _ in range(args.cases):
            kind = rng.choice(['G', 'F', 'F', 'P', 'A'])
            seed = rng.randrange(1 << 32)
            o.seed = seed
            target = [f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-20, 600))]
            if rng.random() < 0.2:   # Mount Chiliad
                target[0] = f32(-2322 + rng.uniform(-300, 300))
                target[1] = f32(-1653 + rng.uniform(-300, 300))
            if kind == 'G':
                news = rng.random() < 0.3
                o.write(PED, '<I', 0)
                o.uc.mem_write(PED, bytes(0x40))
                o.write(PED + 4, '<3f', *target)
                o.call(0x6C6520, PED, int(news))
                result = [bits(v) for v in o.heli_state()]
                result += [o.read(HEAP + 0x3BA, '<B')[0], o.read(HEAP + 0x3D0, '<B')[0]]
                result += [bits(v) for v in o.read(HEAP + 0x9A8, '<f') + o.read(HEAP + 0x9B0, '<f')
                           + o.read(HEAP + 0x84C, '<f')]
                f.write('G %x %x %x %d %x\n' % (*[bits(v) for v in target], int(news), seed))
            else:
                h = make_heli(rng)
                write_heli(o, h)
                now = rng.randrange(1 << 32)
                prev = (now - rng.randrange(0, 120)) & 0xFFFFFFFF
                step = f32(rng.uniform(0.3, 3.0))
                o.write(0xB7CB84, '<I', now)
                o.write(0xB7CB78, '<I', prev)
                o.write(0xB7CB5C, '<f', step)
                o.player = target
                orientation = f32(rng.uniform(-7, 7))
                distance = f32(rng.choice([rng.uniform(0, 70), rng.uniform(0, 1000)]))
                slow = rng.random() < 0.7
                o.uc.mem_write(PED, bytes(0x40))
                o.write(PED + 4, '<3f', *target)
                if kind == 'F':
                    o.call(0x429A70, HEAP, bits(orientation), bits(distance), int(slow))
                elif kind == 'P':
                    o.call(0x42AAD0, HEAP)
                else:
                    o.call(0x42ACB0, HEAP)
                result = read_result(o)
                values = heli_values(h) + [now, prev, bits(step)] + [bits(v) for v in target] + [
                    bits(orientation), bits(distance), int(slow), seed]
                f.write('%s %s\n' % (kind, ' '.join('%x' % v for v in values)))
            f.write('%x %s\n' % (o.seed, ' '.join('%x' % v for v in result)))


if __name__ == '__main__':
    main()
