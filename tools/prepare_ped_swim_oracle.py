"""Run the 1.0 US swim water physics in Unicorn: CTaskSimpleSwim::ProcessSwimmingResistance and
CPlayerPed::HandlePlayerBreath.

Usage: python tools/prepare_ped_swim_oracle.py <gta_sa.exe> <fixture> [--cases N]

ProcessSwimmingResistance (0x68A1D0) runs on a synthetic CTaskSimpleSwim (m_nSwimState +0xA,
m_fRotationX +0x24, m_fStateChanger +0x34) and a synthetic CPed (matrix +0x14, clump +0x18,
physical flags +0x40, move speed +0x44, mass +0x8C, m_vecAnimMovingShiftLocal +0x4D8). Replaced
services: RpAnimBlendClumpGetAssociation (0x4D68B0) answers with the case's associations for
0x137 SWIM_BREAST, 0x138 SWIM_CRAWL, 0x139 SWIM_DIVE_UNDER, 0x13C SWIM_JUMPOUT and 0x80
CLIMB_JUMP (blend amount +0x18, delta +0x1C, current time +0x20, hierarchy +0x14 with the total
time at +0x10), and CWaterLevel::GetWaterLevel (0x6EB690) answers with the case's level (or no
water) and records the point it was asked about. The CRT pow, CPhysical::ApplyMoveForce and the
rest of the instructions run unmodified (x87 PC=24, the CRT's SSE2 path as on SSE2 machines).

HandlePlayerBreath (0x60A8D0) runs on a synthetic CPlayerPed (m_nPedFlags +0x46C, CPlayerPedData
pointer +0x480 with m_fBreath +0x44 and flags +0x34) with the real CStats::GetFatAndMuscleModifier
(STAT_LUNG_CAPACITY 0xB791A4, STAT_STAMINA 0xB793D8) and the infinite-oxygen cheat byte
(0x96916E); CWeapon::GenerateDamageEvent (0x73A530) is recorded, not run.

The fixture is derived data and stays in the build directory; tests/ped_swim_comparison.cpp reads it.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import struct

from surfaces_handling_oracle import EXE_HASH, Oracle
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_MXCSR

PROCESS_SWIMMING_RESISTANCE = 0x68A1D0
HANDLE_PLAYER_BREATH = 0x60A8D0
GET_ASSOCIATION = 0x4D68B0
GET_WATER_LEVEL = 0x6EB690
GENERATE_DAMAGE_EVENT = 0x73A530
SSE2_AVAILABLE = 0xC9C400
TIME_STEP = 0xB7CB5C
STAT_LUNG, STAT_STAMINA = 0xB791A4, 0xB793D8
CHEAT_INFINITE_OXYGEN = 0x96916E
TASK, PED, MATRIX, CLUMP, ASSOCS, PLAYER_DATA = 0x2000000, 0x2001000, 0x2002000, 0x2003000, 0x2004000, 0x2006000
# The associations in the order of the fixture: SWIM_BREAST, SWIM_CRAWL, SWIM_DIVE_UNDER, SWIM_JUMPOUT, CLIMB_JUMP.
ANIMS = (0x137, 0x138, 0x139, 0x13C, 0x80)


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


def hexes(values):
    return ' '.join(f'{bits(v):08x}' for v in values)


class SwimOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.write(SSE2_AVAILABLE, '<I', 1)
        self.present = {}
        self.water = None
        self.queries = []
        self.damage = []
        for address in (GET_ASSOCIATION, GET_WATER_LEVEL, GENERATE_DAMAGE_EVENT):
            self.uc.hook_add(UC_HOOK_CODE, self.hook, begin=address, end=address)

    def call(self, address, *args, this=0):
        # The Windows default MXCSR, which the SSE2 test in CRT pow requires.
        self.uc.reg_write(UC_X86_REG_MXCSR, 0x1F80)
        return super().call(address, *args, this=this)

    def hook(self, uc, address, size, _):
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda i: self.read(sp + 4 + 4 * i, '<I')[0]
        result = 0
        if address == GET_ASSOCIATION:
            anim = arg(1)
            if self.present.get(anim):
                result = ASSOCS + 0x100 * ANIMS.index(anim)
        elif address == GET_WATER_LEVEL:
            x, y, z = (struct.unpack('<f', struct.pack('<I', arg(i)))[0] for i in range(3))
            self.queries.append((x, y, z, arg(4) & 0xFF, arg(5)))
            if self.water is not None:
                self.write(arg(3), '<f', self.water)
                result = 1
        elif address == GENERATE_DAMAGE_EVENT:
            self.damage.append((arg(0) == PED, arg(1) == PED, arg(2), arg(3), arg(4), arg(5) & 0xFF))
        ret, = self.read(sp, '<I')
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4)
        uc.reg_write(UC_X86_REG_EIP, ret)


def axes(rng):
    heading = rng.uniform(-math.pi, math.pi)
    pitch = rng.choice([0.0, 0.0, rng.uniform(-1.4, 1.4)])
    roll = rng.choice([0.0, 0.0, rng.uniform(-0.6, 0.6)])
    ch, sh, cp, sp, cr, sr = (math.cos(heading), math.sin(heading), math.cos(pitch), math.sin(pitch),
                              math.cos(roll), math.sin(roll))
    forward = (-sh * cp, ch * cp, sp)
    right = (ch * cr + sh * sp * sr, sh * cr - ch * sp * sr, -cp * sr)
    return tuple(map(f32, right)), tuple(map(f32, forward))


def resistance_case(rng):
    state = rng.choice([0, 0, 1, 2, 3, 4, 4, 4, 4, 5, 5, rng.choice([6, -1])])
    rotation = f32(rng.choice([0.0, rng.uniform(-1.5, 1.5), rng.uniform(-1.5, 1.5), rng.uniform(0.7, 0.9),
                               rng.uniform(-0.1, 0.1), 0.7853981852531433]))
    changer = f32(rng.choice([0.0, -1.0, -2.0, rng.uniform(0.0, 0.06), rng.uniform(0.0009, 0.0011),
                              rng.uniform(0.02, 0.03), 0.025, 0.05, rng.uniform(-0.5, 0.0)]))
    level = f32(rng.choice([0.0, rng.uniform(-5.0, 40.0)]))
    water = None if rng.random() < 0.12 else level
    z = f32(rng.choice([level + rng.uniform(-3.0, 1.0), level - rng.uniform(0.0, 0.8), level - 0.65,
                        rng.uniform(-75.0, -66.0), level + rng.uniform(-0.2, 0.2)]))
    if state == 4 and rotation < 0.0 and rng.random() < 0.5:
        # Within a few ulps of the head test at a negative pitch: pz - sin(rx) + 0.65 against the level.
        z = f32(level - 0.65 + math.sin(rotation))
        z = struct.unpack('<f', struct.pack('<I', (bits(z) + rng.randrange(-3, 4)) & 0xFFFFFFFF))[0]
    position = (f32(rng.uniform(-3000.0, 3000.0)), f32(rng.uniform(-3000.0, 3000.0)), z)
    speed = tuple(f32(rng.choice([0.0, rng.uniform(-0.2, 0.2), rng.uniform(-0.02, 0.02)])) for _ in range(3))
    timestep = f32(rng.choice([1.6666666, 1.6666666, 0.8333333, 1.0, rng.uniform(0.1, 3.0), rng.uniform(1.5, 1.8)]))
    mass = f32(rng.choice([70.0, 70.0, rng.uniform(40.0, 150.0)]))
    flags = rng.choice([0, 0, 0, 0, 0x20, 0x40, 0x80, rng.getrandbits(8)])
    shift = (f32(rng.choice([0.0, rng.uniform(-0.05, 0.05)])), f32(rng.choice([0.0, rng.uniform(-0.02, 0.15)])))
    right, forward = axes(rng)
    anims = []
    for _ in ANIMS:
        present = rng.random() < 0.55
        total = f32(rng.choice([rng.uniform(0.3, 3.0), 1.0]))
        current = f32(rng.choice([0.0, total, rng.uniform(0.0, total), rng.uniform(0.0, total)]))
        blend = f32(rng.choice([1.0, 0.0, rng.uniform(0.0, 1.0), rng.uniform(0.0, 1.2)]))
        delta = f32(rng.choice([0.0, -4.0, 8.0, rng.uniform(-8.0, 8.0)]))
        anims.append((present, blend, delta, current, total))
    return dict(state=state, rotation=rotation, changer=changer, water=water, position=position, speed=speed,
                timestep=timestep, mass=mass, flags=flags, shift=shift, right=right, forward=forward, anims=anims)


def run_resistance(o, c):
    o.uc.mem_write(TASK, bytes(0x60))
    o.write(TASK + 0xA, '<h', c['state'])
    o.write(TASK + 0x24, '<f', c['rotation'])
    o.write(TASK + 0x34, '<f', c['changer'])
    o.uc.mem_write(PED, bytes(0x600))
    o.write(PED + 0x14, '<II', MATRIX, CLUMP)
    o.write(PED + 0x40, '<I', c['flags'])
    o.write(PED + 0x44, '<3f', *c['speed'])
    o.write(PED + 0x8C, '<f', c['mass'])
    o.write(PED + 0x4D8, '<2f', *c['shift'])
    o.uc.mem_write(MATRIX, bytes(0x48))
    o.write(MATRIX, '<3f', *c['right'])
    o.write(MATRIX + 0x10, '<3f', *c['forward'])
    o.write(MATRIX + 0x30, '<3f', *c['position'])
    o.present = {}
    for i, (anim, (present, blend, delta, current, total)) in enumerate(zip(ANIMS, c['anims'])):
        assoc = ASSOCS + 0x100 * i
        hierarchy = assoc + 0x80
        o.uc.mem_write(assoc, bytes(0x100))
        o.write(assoc + 0x14, '<I3f', hierarchy, blend, delta, current)
        o.write(hierarchy + 0x10, '<f', total)
        o.present[anim] = present
    o.water = c['water']
    o.queries = []
    o.write(TIME_STEP, '<f', c['timestep'])
    o.call(PROCESS_SWIMMING_RESISTANCE, PED, this=TASK)
    state, = o.read(TASK + 0xA, '<h')
    rotation, = o.read(TASK + 0x24, '<f')
    changer, = o.read(TASK + 0x34, '<f')
    position = o.read(MATRIX + 0x30, '<3f')
    speed = o.read(PED + 0x44, '<3f')
    return state, rotation, changer, position, speed


def breath_case(rng):
    return dict(decrease=rng.random() < 0.6, cheat=rng.random() < 0.15,
                breath=f32(rng.choice([0.0, 1000.0, rng.uniform(0.0, 2500.0), rng.uniform(0.0, 3.0)])),
                drowns=rng.random() < 0.8, timestep=f32(rng.choice([1.6666666, rng.uniform(0.1, 3.0)])),
                multiplier=f32(rng.choice([1.0, 1.0, rng.uniform(1.0, 3.0), rng.uniform(0.0, 50.0)])),
                lung=rng.choice([0, 0, 1000, rng.randrange(0, 1001), rng.randrange(-50, 5000)]),
                stamina=f32(rng.choice([0.0, 1000.0, rng.uniform(0.0, 1000.0)])),
                pedflags=rng.getrandbits(32), dataflags=rng.getrandbits(32))


def ped_flags(c):
    # m_nPedFlags' second dword; bit 0x100000 is bDrownsInWater.
    return (c['pedflags'] | 0x100000) if c['drowns'] else (c['pedflags'] & ~0x100000)


def run_breath(o, c):
    o.uc.mem_write(PED, bytes(0x600))
    o.uc.mem_write(PLAYER_DATA, bytes(0x100))
    o.write(PED + 0x46C, '<II', 0, ped_flags(c))
    o.write(PED + 0x480, '<I', PLAYER_DATA)
    o.write(PLAYER_DATA + 0x34, '<I', c['dataflags'])
    o.write(PLAYER_DATA + 0x44, '<f', c['breath'])
    o.write(STAT_LUNG, '<i', c['lung'])
    o.write(STAT_STAMINA, '<f', c['stamina'])
    o.write(CHEAT_INFINITE_OXYGEN, '<B', 1 if c['cheat'] else 0)
    o.write(TIME_STEP, '<f', c['timestep'])
    o.damage = []
    o.call(HANDLE_PLAYER_BREATH, 1 if c['decrease'] else 0, bits(c['multiplier']), this=PED)
    breath, = o.read(PLAYER_DATA + 0x44, '<f')
    flags, = o.read(PLAYER_DATA + 0x34, '<I')
    return breath, flags


def prepare(args):
    o = SwimOracle(args.exe)
    rng = random.Random(0x5357494D)
    queried = 0
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        for _ in range(args.cases):
            c = resistance_case(rng)
            state, rotation, changer, position, speed = run_resistance(o, c)
            anims = ' '.join(f'{int(p)} ' + hexes(v) for p, *v in c['anims'])
            water = 'none' if c['water'] is None else hexes((c['water'],))
            queries = ' '.join(hexes(q[:3]) + f' {q[3]} {q[4]}' for q in o.queries)
            queried += bool(o.queries)
            out.write(f"resist {c['state']} " + hexes((c['rotation'], c['changer'])) + ' ' + hexes(c['position']) +
                      ' ' + hexes(c['speed']) + ' ' + hexes((c['timestep'], c['mass'])) + f" {c['flags']} " +
                      hexes(c['shift'] + c['right'] + c['forward']) + f' {anims} {water} = {state} ' +
                      hexes((rotation, changer) + position + speed) + f' q{len(o.queries)} {queries}'.rstrip() + '\n')
        for _ in range(args.cases // 4):
            c = breath_case(rng)
            pedflags = ped_flags(c)
            breath, flags = run_breath(o, c)
            damage = ' '.join(f'{int(v)} {int(a)} {w} {d} {p} {r}' for v, a, w, d, p, r in o.damage)
            out.write(f"breath {int(c['decrease'])} {int(c['cheat'])} " + hexes((c['breath'], c['timestep'], c['multiplier'])) +
                      f" {c['lung']} " + hexes((c['stamina'],)) + f" {pedflags} {c['dataflags']} = " + hexes((breath,)) +
                      f' {flags} d{len(o.damage)} {damage}'.rstrip() + '\n')
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'cases': args.cases,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24, CRT pow SSE2 path; original CTaskSimpleSwim::'
                          'ProcessSwimmingResistance and CPlayerPed::HandlePlayerBreath'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{args.cases} resistance cases ({queried} asked for the water), {args.cases // 4} breath cases')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--cases', type=int, default=20000)
    args = parser.parse_args()
    args.output.parent.mkdir(parents=True, exist_ok=True)
    prepare(args)
