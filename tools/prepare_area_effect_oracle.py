"""Run the area-effect and thrown weapon code of gta_sa.exe 1.0 US in Unicorn and write a fixture.

Usage: python tools/prepare_area_effect_oracle.py <gta_sa.exe> <fixture> [--seed N]

Four parts, each the executable's own code with the x87 precision control at 24 bits and an
empty x87 stack (fninit) at every call:
  shot     CShotInfo::Initialise (0x739B60), AddShot (0x739C30) and Update (0x739E60) in sequences
           over a synthetic creator ped and sixteen nearby peds. Substituted and recorded: rand,
           CPed::IsPointerValid, IsPedInControl, GetLocalDirection, CWeapon::GenerateDamageEvent,
           CFireManager::StartFire (entity), CWorld::SprayPaintWorld, ExtinguishPointWithWater,
           SetCarsOnFire, SetWorldOnFire, FindPlayerPed, ReportFrontendAudioEvent. The CRT pow and
           GetWeaponInfo run as they are; the weapon rows are written into the table at 0xC8AAB8.
  line     CWeapon::FireAreaEffect (0x73E800) whole: Using3rdPersonMouseCam,
           Find3rdPersonCamTargetVector, GetBonePosition, AddShot, DoWeaponEffect,
           TryToStartFireAtCoors, IncrementStat, ReportCrime and rand are recorded stubs.
  ext      CFireManager::ExtinguishPointWithWater (0x5394C0) on sixty generated fires, with
           CFire::Extinguish as it is; rand, FxSystem_c::AddParticle and CreateFxSysForStrength
           are recorded stubs.
  throw    CWeapon::FireProjectile (0x741360) for the thrown types up to the call that adds or
           explodes the projectile (0x741A5B); the line of sight, TestSphereAgainstWorld,
           AddProjectile and RemoveNotAdd are recorded stubs.
The fixture is derived data for tests/area_effect_comparison.cpp and stays in the build tree.
Needs unicorn.
"""
import argparse
import hashlib
import math
from pathlib import Path
import random
import struct

from exe_disasm import Image
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import (UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_FPCW,
                               UC_X86_REG_MXCSR)

EXE_HASH = '237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059'
RETURN = 0x3000000
STACK = 0x20F0000
HEAP = 0x5000000
HEAP_SIZE = 0x1000000
INFO_TABLE = 0xC8AAB8
SHOTS = 0xC89690
FIRES = 0xB71F80
TIME, STEP, FRAME = 0xB7CB84, 0xB7CB5C, 0xB7CB4C


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def hx(value):
    return '%x' % (value & 0xFFFFFFFF)


class Emu:
    def __init__(self, executable):
        if hashlib.sha256(Path(executable).read_bytes()).hexdigest() != EXE_HASH:
            raise ValueError('Executable bytes differ from the reviewed 1.0 US image')
        image = Image(Path(executable))
        self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        self.uc.mem_map(0, 0x1000)
        self.uc.mem_map(0x400000, 0x1200000)
        self.uc.mem_map(0x2000000, 0x100000)
        self.uc.mem_map(RETURN, 0x100000)
        self.uc.mem_map(HEAP, HEAP_SIZE)
        for va, size, raw in image.sections:
            self.uc.mem_write(va, image.data[raw:raw + size])
        self.uc.mem_write(RETURN, b'\xC3' * 0x400)
        self.write(0xC9C400, '<II', 1, 1)  # the CRT's SSE2 flags (pow's SSE2 path)
        self.stubs = {}
        self.top = HEAP

    def hook(self, address, handler):
        if address not in self.stubs:
            self.uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: self.stubs[a](uc), begin=address, end=address)
        self.stubs[address] = handler

    def read(self, address, fmt):
        return struct.unpack(fmt, self.uc.mem_read(address, struct.calcsize(fmt)))

    def write(self, address, fmt, *values):
        self.uc.mem_write(address, struct.pack(fmt, *values))

    def alloc(self, size):
        address = self.top
        self.uc.mem_write(address, bytes(size))
        self.top += (size + 15) & ~15
        return address

    def ret(self, uc, value, pop):
        sp = uc.reg_read(UC_X86_REG_ESP)
        uc.reg_write(UC_X86_REG_EAX, value & 0xFFFFFFFF)
        uc.reg_write(UC_X86_REG_EIP, struct.unpack('<I', uc.mem_read(sp, 4))[0])
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)

    def arg(self, index, fmt='<I'):
        sp = self.uc.reg_read(UC_X86_REG_ESP)
        return struct.unpack(fmt, self.uc.mem_read(sp + 4 + 4 * index, 4))[0]

    def call(self, address, args=(), ecx=None, until=None):
        sp = STACK
        self.uc.mem_write(sp, struct.pack('<I', RETURN) + b''.join(struct.pack('<I', a & 0xFFFFFFFF) for a in args))
        self.uc.reg_write(UC_X86_REG_ESP, sp)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        self.uc.reg_write(UC_X86_REG_MXCSR, 0x1F80)
        if ecx is not None:
            self.uc.reg_write(UC_X86_REG_ECX, ecx)
        stop = until if until is not None else RETURN
        # fninit; fldcw [cw]; jmp [target]: an empty x87 stack at 24-bit precision for every call.
        # The jump goes through memory: Unicorn keeps translated code, so the bytes never change.
        entry, cw, target = RETURN + 0x800, RETURN + 0x7F0, RETURN + 0x7F4
        self.uc.mem_write(cw, struct.pack('<HxxI', 0x7F, address))
        self.uc.mem_write(entry, b'\xDB\xE3' + b'\xD9\x2D' + struct.pack('<I', cw) + b'\xFF\x25' + struct.pack('<I', target))
        self.uc.emu_start(entry, stop, count=2_000_000)
        if self.uc.reg_read(UC_X86_REG_EIP) != stop:
            raise RuntimeError(f'{address:x} did not reach {stop:x}')
        return self.uc.reg_read(UC_X86_REG_EAX)


# ---- weapon rows -----------------------------------------------------------------------------
def weapon_row(rng):
    flags = 0
    for bit in (0x10000, 0x20000, 0x80000):
        if rng.random() < 0.5:
            flags |= bit
    return {
        'flags': flags,
        'damage': rng.choice([0, 1, 25, 200, 0x8001]),
        'speed': f32(rng.choice([rng.uniform(0.05, 1.5), 0.0])),
        'radius': f32(rng.choice([rng.uniform(0.1, 3.0), 0.5, 1.0, 2.0])),
        'lifespan': f32(rng.choice([rng.uniform(100, 2000), 0.0, 1.5, 0.1])),
        'spread': f32(rng.choice([0.0, rng.uniform(-0.5, 0.5), 1.0])),
        'range': f32(rng.uniform(1, 40)),
    }


def write_row(emu, type_, row):
    a = INFO_TABLE + type_ * 0x70
    emu.write(a + 8, '<f', row['range'])
    emu.write(a + 0x18, '<I', row['flags'])
    emu.write(a + 0x22, '<H', row['damage'] & 0xFFFF)
    emu.write(a + 0x5C, '<4f', row['speed'], row['radius'], row['lifespan'], row['spread'])


def row_tokens(type_, row):
    return [hx(type_), hx(row['flags']), hx(row['damage']), hx(bits(row['speed'])), hx(bits(row['radius'])),
            hx(bits(row['lifespan'])), hx(bits(row['spread'])), hx(bits(row['range']))]


# ---- part 1: CShotInfo ---------------------------------------------------------------------
SHOT_TYPES = [37, 41, 42]


class ShotOracle:
    def __init__(self, emu):
        self.emu = emu
        e = emu
        e.hook(0x5E4220, self.pointer_valid)
        e.hook(0x5E3960, self.in_control)
        e.hook(0x5DEF60, self.local_direction)
        e.hook(0x73A530, self.damage)
        e.hook(0x53A050, self.start_fire)
        e.hook(0x565B70, self.spray)
        e.hook(0x5394C0, self.extinguish)
        e.hook(0x5659F0, lambda uc: self.cdecl_record(uc, 'cars'))
        e.hook(0x56B910, lambda uc: self.cdecl_record(uc, 'world'))
        e.hook(0x506EA0, self.audio)

    # stubs
    def rand(self, uc):
        value = self.rng.randrange(0, 0x8000)
        self.rands.append(value)
        self.emu.ret(uc, value, 0)

    def pointer_valid(self, uc):
        ped = uc.reg_read(UC_X86_REG_ECX)
        self.emu.ret(uc, int(self.valid.get(ped, True)), 0)

    def in_control(self, uc):
        ped = uc.reg_read(UC_X86_REG_ECX)
        self.emu.ret(uc, int(self.control.get(ped, True)), 0)

    def local_direction(self, uc):
        ped = uc.reg_read(UC_X86_REG_ECX)
        x, y = self.emu.read(self.emu.arg(0), '<2f')
        value = self.rng.randrange(0, 4)
        self.events.append(['dir', self.ids[ped], hx(bits(x)), hx(bits(y)), hx(value)])
        self.emu.ret(uc, value, 4)

    def damage(self, uc):
        a = [self.emu.arg(i) for i in range(6)]
        self.events.append(['dmg', self.ids[a[0]], self.ids.get(a[1], 'x'), hx(a[2]), hx(a[3]), hx(a[4]), hx(a[5])])
        self.emu.ret(uc, 0, 0)

    def start_fire(self, uc):
        a = [self.emu.arg(i) for i in range(6)]
        self.events.append(['fire', self.ids[a[0]], self.ids.get(a[1], 'x'), hx(a[2]), hx(a[3]), hx(a[4]), hx(a[5])])
        self.emu.ret(uc, 0, 0x18)

    def spray(self, uc):
        pos, normal_p = self.emu.arg(0), self.emu.arg(1)
        radius, flag = self.emu.arg(2), self.emu.arg(3)
        p = self.emu.read(pos, '<3I')
        value = self.rng.choice([0, 0, 1, 2])
        normal = [f32(self.rng.uniform(-1, 1)) for _ in range(3)]
        if value:
            self.emu.write(normal_p, '<3f', *normal)
        self.events.append(['spray', *map(hx, p), hx(radius), hx(flag), hx(value), *[hx(bits(v)) for v in normal]])
        self.emu.ret(uc, value, 0)

    def extinguish(self, uc):
        a = [self.emu.arg(i) for i in range(5)]
        value = self.rng.random() < 0.5
        self.events.append(['ext', *map(hx, a), hx(int(value))])
        self.emu.ret(uc, int(value), 0x14)

    def cdecl_record(self, uc, name):
        a = [self.emu.arg(i) for i in range(5)]
        self.events.append([name, *map(hx, a[:4]), self.ids.get(a[4], 'x')])
        self.emu.ret(uc, 0, 0)

    def audio(self, uc):
        self.events.append(['audio', hx(self.emu.arg(0)), hx(self.emu.arg(1)), hx(self.emu.arg(2))])
        self.emu.ret(uc, 0, 0xC)

    def place(self, base, position, has_matrix):
        e = self.emu
        if has_matrix:
            m = e.alloc(0x48)
            e.write(m + 0x30, '<3f', *position)
            e.write(base + 0x14, '<I', m)
        else:
            e.write(base + 4, '<3f', *position)

    def sequence(self, seed, lines):
        self.rng = rng = random.Random(seed)
        e = self.emu
        e.hook(0x821B1E, self.rand)
        e.hook(0x56E210, lambda uc: e.ret(uc, self.player, 0))
        e.hook(0x739C30, lambda uc: None)  # AddShot runs as it is here (the line part stubs it)
        e.top = HEAP
        self.rands, self.events = [], []
        rows = {t: weapon_row(rng) for t in SHOT_TYPES}
        for t, row in rows.items():
            write_row(e, t, row)
        e.call(0x739B60)
        # The creator (id 1) and its sixteen nearby peds (ids 10 + slot).
        self.ids, self.valid, self.control = {0: 'n'}, {}, {}
        creator = e.alloc(0x800)
        intelligence = e.alloc(0x200)
        e.write(creator + 0x36, '<B', 3)
        e.write(creator + 0x47C, '<I', intelligence)
        centre = [f32(rng.uniform(-100, 100)) for _ in range(3)]
        self.place(creator, centre, rng.random() < 0.8)
        self.ids[creator] = '1'
        self.valid[creator] = rng.random() < 0.95
        scene = ['S', hx(seed), str(len(rows))]
        for t in SHOT_TYPES:
            scene += row_tokens(t, rows[t])
        scene += [hx(bits(v)) for v in centre] + [str(int(self.valid[creator]))]
        for slot in range(16):
            if rng.random() < 0.3:
                e.write(intelligence + 0x134 + 4 * slot, '<I', 0)
                scene += ['-']
                continue
            ped = e.alloc(0x800)
            e.write(intelligence + 0x134 + 4 * slot, '<I', ped)
            e.write(ped + 0x36, '<B', 3)
            position = [f32(c + rng.uniform(-4, 4)) for c in centre]
            self.place(ped, position, rng.random() < 0.8)
            in_vehicle = rng.random() < 0.1
            fireproof = rng.random() < 0.1
            e.write(ped + 0x46C, '<I', 0x100 if in_vehicle else 0)
            e.write(ped + 0x40, '<I', 0x80000 if fireproof else 0)
            self.ids[ped] = str(10 + slot)
            self.valid[ped] = rng.random() < 0.9
            self.control[ped] = rng.random() < 0.9
            scene += ['%d,%s,%s,%s,%d,%d,%d,%d' % (10 + slot, *[hx(bits(v)) for v in position], in_vehicle, fireproof,
                                                 self.valid[ped], self.control[ped])]
        self.player = creator if rng.random() < 0.7 else 0
        scene += [str(int(self.player != 0))]
        lines.append(' '.join(scene))
        time = rng.choice([rng.randrange(0, 1 << 20), rng.randrange(0x7FFF0000, 0x80010000), rng.randrange(0, 1 << 32)])
        frame = rng.randrange(0, 1 << 32)
        for _ in range(40):
            self.rands, self.events = [], []
            time = (time + rng.randrange(0, 200)) & 0xFFFFFFFF
            frame = (frame + 1) & 0xFFFFFFFF
            step = f32(rng.choice([1.0, rng.uniform(0.01, 3.0)]))
            e.write(TIME, '<I', time)
            e.write(FRAME, '<I', frame)
            e.write(STEP, '<f', step)
            if rng.random() < 0.45:
                type_ = rng.choice(SHOT_TYPES)
                who = rng.choice([creator, creator, creator, 0])
                start = [f32(c + rng.uniform(-1, 1)) for c in centre]
                end = [f32(s + rng.uniform(-3, 3)) for s in start]
                ok = e.call(0x739C30, [who, type_, *map(bits, start), *map(bits, end)]) & 0xFF
                head = ['A', hx(time), hx(frame), hx(bits(step)), self.ids[who], hx(type_), *[hx(bits(v)) for v in start],
                        *[hx(bits(v)) for v in end], hx(ok)]
            else:
                e.call(0x739E60)
                head = ['U', hx(time), hx(frame), hx(bits(step))]
            pool = []
            for i in range(100):
                raw = e.read(SHOTS + 0x2C * i, '<11I')
                if raw[10] & 0xFF or raw[0] != 22:
                    creator_id = self.ids.get(raw[8], '?')
                    pool.append(':'.join([str(i), *map(hx, raw[:8]), creator_id, hx(raw[9]), hx(raw[10] & 0xFFFF)]))
            lines.append(' '.join(head + ['R', str(len(self.rands)), *map(hx, self.rands), 'E', str(len(self.events))]
                                  + [','.join(ev) for ev in self.events] + ['P', str(len(pool))] + pool))


# ---- part 2: FireAreaEffect ------------------------------------------------------------------
class LineOracle:
    def __init__(self, emu):
        self.emu = emu
        e = emu
        e.hook(0x50A850, lambda uc: e.ret(uc, int(self.case['mouseCam']), 0))
        e.hook(0x514970, self.cam_target)
        e.hook(0x5E4280, self.bone)
        e.hook(0x739C30, self.add_shot)
        e.hook(0x73E690, self.effect)
        e.hook(0x53A450, self.creeping)
        e.hook(0x55C180, self.stat)
        e.hook(0x532010, lambda uc: e.ret(uc, 0, 0))

    def rand(self, uc):
        value = self.rng.randrange(0, 0x8000)
        self.rands.append(value)
        self.emu.ret(uc, value, 0)

    def cam_target(self, uc):
        e = self.emu
        e.write(e.arg(4), '<3f', *self.case['camSource'])
        e.write(e.arg(5), '<3f', *self.case['camTarget'])
        e.ret(uc, 0, 0x18)

    def bone(self, uc):
        e = self.emu
        if e.arg(1) != 3 or e.arg(2) != 0:
            raise RuntimeError('unexpected GetBonePosition')
        e.write(e.arg(0), '<3f', *self.case['bone'])
        e.ret(uc, 0, 0xC)

    def add_shot(self, uc):
        e = self.emu
        self.out['shot'] = [e.arg(i) for i in range(8)]
        e.ret(uc, 1, 0)

    def effect(self, uc):
        e = self.emu
        self.out['effect'] = [e.arg(i) for i in range(6)]
        e.ret(uc, 0, 0x18)

    def creeping(self, uc):
        e = self.emu
        self.out['creep'] = [e.arg(i) for i in range(7)]
        e.ret(uc, int(self.case['creepOk']), 0)

    def stat(self, uc):
        self.out['stat'] = [self.emu.arg(0), self.emu.arg(1)]
        self.emu.ret(uc, 0, 0)

    def run(self, index, rng, lines):
        e = self.emu
        e.hook(0x821B1E, self.rand)
        e.top = HEAP
        self.rng = rng
        self.rands, self.out = [], {}
        type_ = rng.choice([37, 37, 41, 42])
        row = weapon_row(rng)
        write_row(e, type_, row)
        firer = e.alloc(0x800)
        is_ped = rng.random() < 0.85
        e.write(firer + 0x36, '<B', 3 if is_ped else 2)
        has_matrix = rng.random() < 0.85
        heading = rng.uniform(-7, 7)
        forward = [f32(-math.sin(heading) * rng.uniform(0.8, 1.2)), f32(math.cos(heading)), f32(rng.uniform(-0.2, 0.2))]
        position = [f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-10, 200))]
        placement = f32(rng.uniform(-3.2, 3.2))
        if has_matrix:
            m = e.alloc(0x48)
            e.write(m + 0x10, '<3f', *forward)
            e.write(m + 0x30, '<3f', *position)
            e.write(firer + 0x14, '<I', m)
        else:
            e.write(firer + 4, '<3f', *position)
            e.write(firer + 0x10, '<f', placement)
        has_data = is_ped and rng.random() < 0.7
        pitch = f32(rng.choice([0.0, rng.uniform(-1.2, 1.2)]))
        if has_data:
            data = e.alloc(0x100)
            e.write(data + 0x54, '<f', pitch)
            e.write(firer + 0x480, '<I', data)
        player = rng.random() < 0.6
        target_kind = rng.choice(['none', 'none', 'none', 'pos', 'ped', 'obj'])
        target_ent, target_pos = 0, 0
        tpos = [f32(p + rng.uniform(-20, 20)) for p in position]
        bone = [f32(p + rng.uniform(-20, 20)) for p in position]
        if target_kind == 'pos':
            target_pos = e.alloc(0x10)
            e.write(target_pos, '<3f', *tpos)
        elif target_kind in ('ped', 'obj'):
            target_ent = e.alloc(0x200)
            e.write(target_ent + 0x36, '<B', 3 if target_kind == 'ped' else 4)
            e.write(target_ent + 4, '<3f', *tpos)
        self.case = {
            'mouseCam': rng.random() < 0.6,
            'camSource': [f32(p + rng.uniform(-3, 3)) for p in position],
            'camTarget': [f32(p + rng.uniform(-40, 40)) for p in position],
            'bone': bone, 'creepOk': rng.random() < 0.5,
        }
        muzzle = [f32(p + rng.uniform(-1, 1)) for p in position]
        posn = e.alloc(0x10)
        e.write(posn, '<3f', *muzzle)
        weapon = e.alloc(0x20)
        e.write(weapon, '<I', type_)
        e.hook(0x56E210, lambda uc: e.ret(uc, firer if player else 0, 0))
        e.call(0x73E800, [firer, posn, target_ent, target_pos], ecx=weapon)
        o = self.out
        tokens = ['L', hx(index), *row_tokens(type_, row), str(int(is_ped)), str(int(has_matrix)),
                  *[hx(bits(v)) for v in forward + position], hx(bits(placement)), str(int(has_data)), hx(bits(pitch)),
                  str(int(player)), str(int(self.case['mouseCam'])), *[hx(bits(v)) for v in self.case['camSource']],
                  *[hx(bits(v)) for v in self.case['camTarget']], target_kind, *[hx(bits(v)) for v in tpos],
                  *[hx(bits(v)) for v in bone], *[hx(bits(v)) for v in muzzle], str(int(self.case['creepOk'])),
                  'R', str(len(self.rands)), *map(hx, self.rands),
                  'O', *map(hx, o['shot'][1:]), *map(hx, o['effect'])]
        tokens += ['C', *map(hx, o['creep'])] if 'creep' in o else ['-']
        tokens += ['T', *map(hx, o['stat'])] if 'stat' in o else ['-']
        lines.append(' '.join(tokens))


# ---- part 3: ExtinguishPointWithWater -------------------------------------------------------
class ExtOracle:
    def __init__(self, emu):
        self.emu = emu
        emu.hook(0x4AA440, self.particle)
        emu.hook(0x539360, self.create_fx)

    def rand(self, uc):
        value = self.rng.randrange(0, 0x8000)
        self.rands.append(value)
        self.emu.ret(uc, value, 0)

    def particle(self, uc):
        self.events.append(['p', *map(hx, self.emu.read(self.emu.arg(0), '<3I'))])
        self.emu.ret(uc, 0, 0x20)

    def create_fx(self, uc):
        fire = uc.reg_read(UC_X86_REG_ECX)
        self.events.append(['fx', str((fire - FIRES) // 0x28)])
        self.emu.ret(uc, 0, 8)

    def run(self, index, rng, lines):
        e = self.emu
        e.hook(0x821B1E, self.rand)
        e.hook(0x5394C0, lambda uc: None)  # runs as it is here (the shot part stubs it)
        self.rng, self.rands, self.events = rng, [], []
        centre = [f32(rng.uniform(-500, 500)) for _ in range(3)]
        step = f32(rng.choice([1.0, 1.0, rng.uniform(0.01, 3.0)]))
        e.write(STEP, '<f', step)
        fires = []
        for i in range(60):
            active = rng.random() < 0.6
            flags = (1 if active else 0) | rng.choice([0, 4, 8, 0x10, 0x14])
            pos = [f32(c + rng.uniform(-5, 5)) for c in centre]
            # 0.04 with power 2 and step 1 lands exactly on zero (the strict test of the exe).
            strength = f32(rng.choice([rng.uniform(0, 3), 0.01, 1.0, 2.0, 1.02, 0.04]))
            burn = rng.randrange(0, 1 << 32)
            fires.append((flags, pos, strength, burn))
            a = FIRES + 0x28 * i
            e.write(a, '<B', flags)
            e.write(a + 4, '<3f', *pos)
            e.write(a + 0x10, '<II', 0, 0)
            e.write(a + 0x18, '<If', burn, strength)
            e.write(a + 0x24, '<I', 0)
        point = [f32(c + rng.uniform(-3, 3)) for c in centre]
        radius = f32(rng.uniform(0.1, 4))
        power = f32(rng.choice([2.0, 2.0, rng.uniform(0, 30)]))
        result = e.call(0x5394C0, [*map(bits, point), bits(radius), bits(power)], ecx=FIRES) & 0xFF
        after = []
        for i in range(60):
            a = FIRES + 0x28 * i
            flags, = e.read(a, '<B')
            burn, strength = e.read(a + 0x18, '<If')
            after.append('%s:%s:%s' % (hx(flags), hx(burn), hx(bits(strength))))
        tokens = ['X', hx(index), hx(bits(step)), *[hx(bits(v)) for v in point], hx(bits(radius)), hx(bits(power))]
        tokens += ['%s:%s:%s:%s:%s:%s' % (hx(f[0]), *[hx(bits(v)) for v in f[1]], hx(bits(f[2])), hx(f[3])) for f in fires]
        tokens += ['R', str(len(self.rands)), *map(hx, self.rands), 'E', str(len(self.events))]
        tokens += [','.join(ev) for ev in self.events] + [hx(result)] + after
        lines.append(' '.join(tokens))


# ---- part 4: the thrown FireProjectile -----------------------------------------------------
class ThrowOracle:
    STOP = 0x741A5B

    def __init__(self, emu):
        self.emu = emu
        emu.hook(0x56A490, self.line)
        emu.hook(0x569E20, self.sphere)
        emu.hook(0x737C80, self.add)
        emu.hook(0x737C00, self.remove)

    def line(self, uc):
        e = self.emu
        flags = [e.arg(i) & 0xFF for i in range(2, 9)]
        if flags != [1, 1, 0, 1, 0, 0, 0]:
            raise RuntimeError('unexpected line flags %r' % flags)
        self.out['line'] = [*e.read(e.arg(0), '<3I'), *e.read(e.arg(1), '<3I')]
        e.ret(uc, int(self.case['clear']), 0)

    def sphere(self, uc):
        e = self.emu
        flags = [e.arg(i) for i in range(4, 11)]
        if flags != [0, 0, 0, 1, 0, 0, 0]:
            raise RuntimeError('unexpected sphere arguments %r' % flags)
        self.out['sphere'] = [e.arg(0), e.arg(1), e.arg(2), e.arg(3)]
        e.ret(uc, self.case['sphere'], 0)

    def add(self, uc):
        e = self.emu
        self.out['add'] = [e.arg(i) for i in range(1, 7)]
        e.ret(uc, 1, 0)

    def remove(self, uc):
        e = self.emu
        self.out['remove'] = [e.arg(i) for i in range(1, 5)]
        e.ret(uc, 0, 0)

    def run(self, index, rng, lines):
        e = self.emu
        e.top = HEAP
        self.out = {}
        type_ = rng.choice([16, 17, 18, 39])
        ped = e.alloc(0x800)
        e.write(ped + 0x36, '<B', 3)
        m = e.alloc(0x48)
        heading = rng.uniform(-7, 7)
        forward = [f32(-math.sin(heading)), f32(math.cos(heading)), f32(rng.uniform(-0.1, 0.1))]
        position = [f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-10, 200))]
        e.write(m + 0x10, '<3f', *forward)
        e.write(m + 0x30, '<3f', *position)
        e.write(ped + 0x14, '<I', m)
        origin = [f32(p + rng.uniform(-1, 1)) for p in position]
        if rng.random() < 0.3:
            origin[2] = f32(position[2] - rng.uniform(0, 1))
        o = e.alloc(0x10)
        e.write(o, '<3f', *origin)
        force = f32(rng.uniform(0, 1.2))
        weapon = e.alloc(0x20)
        e.write(weapon, '<I', type_)
        self.case = {'clear': rng.random() < 0.6, 'sphere': rng.choice([0, 0, 0x1234])}
        e.call(0x741360, [ped, o, 0, 0, bits(force)], ecx=weapon, until=self.STOP)
        moved = e.read(o, '<3I')
        out = self.out
        tokens = ['T', hx(index), hx(type_), *[hx(bits(v)) for v in forward + position + origin], hx(bits(force)),
                  str(int(self.case['clear'])), str(int(self.case['sphere'] != 0)), *map(hx, moved),
                  *map(hx, out['line'])]
        tokens += ['S', *map(hx, out['sphere'])] if 'sphere' in out else ['-']
        if 'add' in out:
            tokens += ['A', hx(out['add'][0]), *map(hx, out['add'][1:5])]
        elif 'remove' in out:
            tokens += ['N', hx(out['remove'][0]), *map(hx, out['remove'][1:4])]
        else:
            tokens += ['-']
        lines.append(' '.join(tokens))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe')
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--seed', type=int, default=31)
    parser.add_argument('--sequences', type=int, default=150)
    parser.add_argument('--cases', type=int, default=3000)
    args = parser.parse_args()
    emu = Emu(args.exe)
    lines = []
    shots = ShotOracle(emu)
    for s in range(args.sequences):
        shots.sequence(args.seed * 100003 + s, lines)
    rng = random.Random(args.seed)
    line = LineOracle(emu)
    for i in range(args.cases):
        line.run(i, rng, lines)
    ext = ExtOracle(emu)
    for i in range(args.cases // 3):
        ext.run(i, rng, lines)
    throw = ThrowOracle(emu)
    for i in range(args.cases):
        throw.run(i, rng, lines)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    args.fixture.write_text('\n'.join(lines) + '\n', encoding='ascii')
    print('wrote %d lines to %s' % (len(lines), args.fixture))


if __name__ == '__main__':
    main()
