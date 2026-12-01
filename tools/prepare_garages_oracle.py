"""Run the 1.0 US garage code (CGarages, CGarage, CStoredCar) in Unicorn and write a fixture.

Usage: python tools/prepare_garages_oracle.py <gta_sa.exe> <fixture> [--seed N] [--cases N]

Runs unmodified, x87 with PC=24: CGarages::AddOne (0x4471E0) for every case's garage (into
aGarages[0], NumGarages reset), CalcDistToGarageRectangleSquared (0x447D80), both
IsPointInsideGarage (0x448740, 0x4487D0), IsEntityEntirelyInside3D (0x448BE0),
IsEntityEntirelyOutside (0x448D30), IsEntityTouching3D (0x448EE0),
EntityHasASphereWayOutsideGarage (0x449050), SlideDoorOpen / SlideDoorClosed (0x44A660,
0x44A750), ChangeGarageType (0x4476D0), ActivateGarage (0x447CD0), OpenThisGarage (0x447D50),
CloseThisGarage (0x447D70), InitDoorsAtStart (0x447600), CGarage::PlayerArrestedOrDied
(0x4486C0), FindSafeHouseIndexForGarageType (0x4489F0), IsCarSprayable (0x4479A0 with the real
CVehicle::IsLawEnforcementVehicle), CStoredCar::StoreCar (0x449760), TriggerMessage
(0x447B80) on CTimer::m_snTimeInMilliseconds, CGarages::FindGarageForObject (0x44A240) over
several garages and CObject::ProcessGarageDoorBehaviour (0x44A4D0, with
CGarage::BuildRotatedDoorMatrix 0x4479F0) of a door object whose garage index is 0 and whose
RwObject is null.

Substituted: CEntity::GetColModel (0x535300) returns the case's collision model,
FindDoorsWithGarage (0x449FF0) finds no doors, the trap-flag test of the protection stub
(PUSH SS / POP SS at 0xCB73F2) is skipped (so no door audio), CVehicle::GetRemapIndex
(0x6D0B70) returns the case's remap. The fixture is generated data for
tests/garages_comparison.cpp and stays in the build tree. Needs unicorn.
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
GARAGE = 0x96C048
NUM_GARAGES = 0x96C024
TIME_MS = 0xB7CB84
TIME_STEP = 0xB7CB5C
MODEL_INFOS = 0xA9B0C8
MESSAGE_KEY, MESSAGE_B, MESSAGE_A, MESSAGE_END, MESSAGE_START = 0x96C014, 0x96C00C, 0x96C010, 0x96C01C, 0x96C020
WORK = 0x2000000
ENTITY, MATRIX, MODELINFO, COLMODEL, COLDATA, SPHERES = (WORK + 0x0000, WORK + 0x1000, WORK + 0x2000,
                                                         WORK + 0x3000, WORK + 0x4000, WORK + 0x5000)
VEHICLE, STORED, NAME, TEXT = WORK + 0x8000, WORK + 0x9000, WORK + 0xA000, WORK + 0xA100
DUMMY = WORK + 0x6000
OBJECT_POOL_PTR = 0xB7449C           # CPools::ms_pObjectPool
POOL, POOL_FLAGS, OBJECTS = WORK + 0xC000, WORK + 0xC100, WORK + 0x20000
OBJECT_SIZE = 0x19C
RESULT = WORK + 0xB000
THUNKS = WORK + 0x10000
STACK = WORK + 0x80000
MODEL = 400


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


def from_bits(value):
    return struct.unpack('<f', struct.pack('<I', value))[0]


class Oracle:
    def __init__(self, exe):
        if hashlib.sha256(Path(exe).read_bytes()).hexdigest() != EXE_HASH:
            raise ValueError('Executable bytes differ from the reviewed 1.0 US image')
        image = Image(Path(exe))
        self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        self.uc.mem_map(0, 0x1000)
        self.uc.mem_map(0x400000, 0x1200000)
        self.uc.mem_map(WORK, 0x100000)
        for va, size, raw in image.sections:
            self.uc.mem_write(va, image.data[raw:raw + size])
        self.thunks = {}
        self.next_thunk = THUNKS
        self.remap = -1
        self.real_doors = False  # the `doors` cases run the real FindDoorsWithGarage
        self.uc.hook_add(UC_HOOK_CODE, self.col_model, begin=0x535300, end=0x535300)
        self.uc.hook_add(UC_HOOK_CODE, self.find_doors, begin=0x449FF0, end=0x449FF0)
        self.uc.hook_add(UC_HOOK_CODE, self.remap_index, begin=0x6D0B70, end=0x6D0B70)
        # The protection stub 0xCB73E0 (TriggerMessage's strcpy target) runs PUSH SS / POP SS to
        # test the trap flag; skipped as prepare_pathfind_oracle.py does (no trap: nothing added).
        self.uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, d: uc.reg_write(UC_X86_REG_EIP, a + 2),
                         begin=0xCB73F2, end=0xCB73F2)
        self.write(MODEL_INFOS + MODEL * 4, '<I', MODELINFO)
        self.write(MODELINFO + 0x14, '<I', COLMODEL)
        self.write(COLMODEL + 0x2C, '<I', COLDATA)
        self.write(COLDATA + 0x08, '<I', SPHERES)
        self.write(ENTITY + 0x14, '<I', MATRIX)
        self.write(ENTITY + 0x22, '<h', MODEL)

    def write(self, address, fmt, *values):
        self.uc.mem_write(address, struct.pack(fmt, *values))

    def read(self, address, fmt):
        return struct.unpack(fmt, self.uc.mem_read(address, struct.calcsize(fmt)))

    def ret(self, uc, value, pop):
        sp = uc.reg_read(UC_X86_REG_ESP)
        uc.reg_write(UC_X86_REG_EAX, value)
        uc.reg_write(UC_X86_REG_EIP, struct.unpack('<I', uc.mem_read(sp, 4))[0])
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)

    def col_model(self, uc, address, size, user):
        self.ret(uc, COLMODEL, 0)

    def find_doors(self, uc, address, size, user):
        if self.real_doors:
            return
        sp = uc.reg_read(UC_X86_REG_ESP)
        first, second = struct.unpack('<II', uc.mem_read(sp + 4, 8))
        uc.mem_write(first, b'\0' * 4)
        uc.mem_write(second, b'\0' * 4)
        self.ret(uc, 0, 8)

    def remap_index(self, uc, address, size, user):
        self.ret(uc, self.remap & 0xFFFFFFFF, 0)

    def thunk(self, target, floating):
        key = (target, floating)
        if key not in self.thunks:
            at = self.next_thunk
            code = b'\xE8' + struct.pack('<i', target - (at + 5))
            if floating:
                code += b'\xD9\x1D' + struct.pack('<I', RESULT)
            self.uc.mem_write(at, code + b'\xC3')
            self.thunks[key] = (at, at + len(code))
            self.next_thunk += 0x20
        return self.thunks[key]

    def call(self, target, args=(), ecx=0, floating=False):
        start, stop = self.thunk(target, floating)
        sp = STACK - 4 * len(args)
        for i, a in enumerate(args):
            self.write(sp + 4 * i, '<I', a & 0xFFFFFFFF)
        self.uc.reg_write(UC_X86_REG_ESP, sp)
        self.uc.reg_write(UC_X86_REG_ECX, ecx)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        self.uc.reg_write(UC_X86_REG_MXCSR, 0x1F80)
        self.uc.emu_start(start, stop, count=2000000)
        if self.uc.reg_read(UC_X86_REG_EIP) != stop:
            raise RuntimeError(f'{target:x} did not return')
        if floating:
            return self.read(RESULT, '<I')[0]
        return self.uc.reg_read(UC_X86_REG_EAX)

    def add_one(self, g, keep=False):
        if not keep:
            self.write(NUM_GARAGES, '<i', 0)
            self.uc.mem_write(GARAGE, b'\0' * 0xD8)
        self.uc.mem_write(NAME, g['name'].encode() + b'\0')
        args = [bits(v) for v in g['corners']] + [g['type'], 0, NAME, g['flags']]
        self.call(0x4471E0, args)

    def garage_fields(self):
        floats = self.read(GARAGE, '<15f')
        return [bits(v) for v in floats], self.read(GARAGE + 0x4C, '<4B')


def random_garage(rng):
    x1, y1, z1 = rng.uniform(-3000, 3000), rng.uniform(-3000, 3000), rng.uniform(-10, 100)
    angle = rng.uniform(-math.pi, math.pi)
    width, depth = rng.uniform(2, 30), rng.uniform(2, 40)
    skew = rng.choice([0.0, 0.0, 0.0, rng.uniform(-0.3, 0.3)])
    fx, fy = x1 + width * math.cos(angle), y1 + width * math.sin(angle)
    x2, y2 = x1 - depth * math.sin(angle + skew), y1 + depth * math.cos(angle + skew)
    z2 = z1 + rng.uniform(2, 8)
    if rng.random() < 0.05:   # an axis-aligned one, the common case in the IPL files
        fx, fy, x2, y2 = x1 + width, y1, x1, y1 + depth
    corners = [f32(v) for v in (x1, y1, z1, fx, fy, x2, y2, z2)]
    return {'corners': corners, 'type': rng.randint(0, 46), 'flags': rng.randint(0, 7), 'name': 'g' + str(rng.randint(0, 999))}


def garage_near(rng, base):
    g = random_garage(rng)
    dx, dy = rng.uniform(-20, 20), rng.uniform(-20, 20)
    c = list(g['corners'])
    shift = [base['corners'][0] + dx - c[0], base['corners'][1] + dy - c[1]]
    for i in (0, 3, 5):
        c[i] = f32(c[i] + shift[0])
    for i in (1, 4, 6):
        c[i] = f32(c[i] + shift[1])
    dz = base['corners'][2] - c[2]
    c[2], c[7] = f32(c[2] + dz), f32(c[7] + dz)
    g['corners'] = c
    return g


def point_near(rng, g, spread=1.3):
    x1, y1, z1, fx, fy, x2, y2, z2 = g['corners']
    a, b = rng.uniform(-0.3, spread), rng.uniform(-0.3, spread)
    x = x1 + (fx - x1) * a + (x2 - x1) * b
    y = y1 + (fy - y1) * a + (y2 - y1) * b
    z = rng.uniform(z1 - 2, z2 + 2)
    return f32(x), f32(y), f32(z)


def garage_text(g):
    return ' '.join(f'{bits(v):08x}' for v in g['corners']) + f' {g["type"]} {g["flags"]} {g["name"]}'


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe')
    parser.add_argument('fixture')
    parser.add_argument('--seed', type=int, default=405)
    parser.add_argument('--cases', type=int, default=3000)
    args = parser.parse_args()
    o = Oracle(args.exe)
    rng = random.Random(args.seed)
    lines = []
    for _ in range(args.cases):
        g = random_garage(rng)
        o.add_one(g)
        floats, tail = o.garage_fields()
        lines.append('add ' + garage_text(g) + ' | ' + ' '.join(f'{v:08x}' for v in floats) + ' ' +
                     ' '.join(str(v) for v in tail) + ' ' + o.uc.mem_read(GARAGE + 0x44, 8).hex())
        for _ in range(4):
            x, y, z = point_near(rng, g)
            pick = rng.random()
            if pick < 0.1:
                x = g['corners'][0]   # on the first corner's x
            elif pick < 0.25:
                # Exactly on a corner of the rectangle and between the floor and the top, where
                # the comparisons' equality decides.
                x, y = rng.choice([(g['corners'][3], g['corners'][4]), (g['corners'][5], g['corners'][6]),
                                   (g['corners'][0], g['corners'][1])])
                z = rng.choice([g['corners'][2], g['corners'][7], z])
            dist = o.call(0x447D80, [bits(x), bits(y)], ecx=GARAGE, floating=True)
            r = f32(rng.choice([0.0, 0.25, 0.5, 1.0, rng.uniform(-1, 3)]))
            inside = o.call(0x448740, [bits(x), bits(y), bits(z)], ecx=GARAGE) & 0xFF
            inside_r = o.call(0x4487D0, [bits(x), bits(y), bits(z), bits(r)], ecx=GARAGE) & 0xFF
            lines.append(f'pt {bits(x):08x} {bits(y):08x} {bits(z):08x} {bits(r):08x} | {dist:08x} {inside} {inside_r}')
        # An entity with a rotated matrix and 1..6 spheres.
        for _ in range(3):
            heading = rng.uniform(-math.pi, math.pi)
            tilt = rng.choice([0.0, rng.uniform(-0.4, 0.4)])
            ch, sh, ct, st = math.cos(heading), math.sin(heading), math.cos(tilt), math.sin(tilt)
            right = [f32(ch), f32(sh), 0.0]
            forward = [f32(-sh * ct), f32(ch * ct), f32(st)]
            up = [f32(sh * st), f32(-ch * st), f32(ct)]
            pos = list(point_near(rng, g, 1.1))
            spheres = []
            for _ in range(rng.randint(1, 6)):
                spheres.append([f32(rng.uniform(-1.2, 1.2)), f32(rng.uniform(-3, 3)), f32(rng.uniform(-0.6, 0.8)),
                                f32(rng.uniform(0.2, 1.6))])
            bound = f32(rng.uniform(1, 5))
            r = f32(rng.choice([0.0, 0.25, 1.0, 2.0, rng.uniform(-0.5, 2.5)]))
            o.write(MATRIX, '<3fI3fI3fI3fI', *right, 0, *forward, 0, *up, 0, *pos, 0)
            o.write(COLMODEL + 0x24, '<f', bound)
            o.write(COLDATA, '<h', len(spheres))
            for i, s in enumerate(spheres):
                o.write(SPHERES + 0x14 * i, '<4fI', *s, 0)
            inside = o.call(0x448BE0, [ENTITY, bits(r)], ecx=GARAGE) & 0xFF
            outside = o.call(0x448D30, [ENTITY, bits(r)], ecx=GARAGE) & 0xFF
            touching = o.call(0x448EE0, [ENTITY], ecx=GARAGE) & 0xFF
            way = o.call(0x449050, [ENTITY, bits(r)], ecx=GARAGE) & 0xFF
            values = right + forward + up + pos + [bound, r]
            lines.append('ent ' + ' '.join(f'{bits(v):08x}' for v in values) + f' {len(spheres)} ' +
                         ' '.join(f'{bits(v):08x}' for s in spheres for v in s) + f' | {inside} {outside} {touching} {way}')
        # The door slides.
        for _ in range(2):
            t = rng.choice([type_ for type_ in range(46)])
            pos = f32(rng.choice([0.0, 1.0, rng.uniform(-0.1, 1.1)]))
            step = f32(rng.choice([1.0, 0.5, 2.0, rng.uniform(0.01, 4.0)]))
            opening = rng.random() < 0.5
            o.write(GARAGE + 0x4C, '<B', t)
            o.write(GARAGE + 0x38, '<f', pos)
            o.write(TIME_STEP, '<f', step)
            done = o.call(0x44A660 if opening else 0x44A750, [], ecx=GARAGE) & 0xFF
            after = o.read(GARAGE + 0x38, '<I')[0]
            lines.append(f'slide {t} {bits(pos):08x} {bits(step):08x} {int(opening)} | {done} {after:08x}')
        # The type and door changes.
        for _ in range(3):
            t, state, flags = rng.randint(0, 46), rng.randint(0, 6), rng.randint(0, 255)
            pos = f32(rng.uniform(0, 1))
            op = rng.randint(0, 5)
            new_type = rng.randint(0, 46)
            o.write(GARAGE + 0x4C, '<BBB', t, state, flags)
            o.write(GARAGE + 0x38, '<f', pos)
            o.write(GARAGE + 0x3C, '<I', 12345)
            if op == 0:
                o.call(0x4476D0, [0, new_type, 0])
            elif op == 1:
                o.call(0x447CD0, [0])
            elif op == 2:
                o.call(0x447D50, [], ecx=GARAGE)
            elif op == 3:
                o.call(0x447D70, [], ecx=GARAGE)
            elif op == 4:
                o.call(0x447600, [], ecx=GARAGE)
            else:
                o.call(0x4486C0, [], ecx=GARAGE)
            nt, ns, nf = o.read(GARAGE + 0x4C, '<BBB')
            npos, ntime = o.read(GARAGE + 0x38, '<II')
            lines.append(f'door {t} {state} {flags} {bits(pos):08x} {op} {new_type} | {nt} {ns} {nf} {npos:08x} {ntime}')
    for t in range(256):
        lines.append(f'safe {t} | {o.call(0x4489F0, [t])}')
    for model in range(400, 612):
        for subclass in (0, 9, 10):
            o.uc.mem_write(VEHICLE, b'\0' * 0x600)
            o.write(VEHICLE + 0x22, '<h', model)
            o.write(VEHICLE + 0x594, '<i', subclass)
            lines.append(f'spray {model} {subclass} | {o.call(0x4479A0, [VEHICLE]) & 0xFF}')
    for _ in range(1500):
        o.uc.mem_write(VEHICLE, bytes(rng.getrandbits(8) for _ in range(0x600)))
        o.write(VEHICLE + 0x14, '<I', MATRIX)
        forward = [f32(rng.uniform(-1, 1)) for _ in range(3)]
        pos = [f32(rng.uniform(-3000, 3000)) for _ in range(3)]
        o.write(MATRIX + 0x10, '<3f', *forward)
        o.write(MATRIX + 0x30, '<3f', *pos)
        o.write(VEHICLE + 0x590, '<i', rng.choice([0, 0, 9, 3, 5, 10]))
        o.remap = rng.choice([-1, -1, 0, 1, 2, 3])
        before = bytes(rng.getrandbits(8) for _ in range(0x40))
        o.uc.mem_write(STORED, before)
        o.call(0x449760, [VEHICLE], ecx=STORED)
        fields = o.uc.mem_read(VEHICLE, 0x600)
        picked = {'model': struct.unpack_from('<H', fields, 0x22)[0],
                  'radio': fields[0x1D2], 'handling': struct.unpack_from('<I', fields, 0x38C)[0],
                  'physical': struct.unpack_from('<I', fields, 0x40)[0], 'flags42e': fields[0x42E],
                  'colours': fields[0x434:0x438].hex(), 'extras': fields[0x438:0x43A].hex(),
                  'type': struct.unpack_from('<i', fields, 0x590)[0], 'bomb': fields[0x4A8],
                  'upgrades': fields[0x43A:0x458].hex(), 'nitro': fields[0x48A]}
        lines.append('store ' + ' '.join(f'{bits(v):08x}' for v in forward + pos) +
                     f' {picked["model"]} {picked["radio"]} {picked["handling"]} {picked["physical"]} {picked["flags42e"]}'
                     f' {picked["colours"]} {picked["extras"]} {picked["type"]} {picked["bomb"]} {picked["upgrades"]}'
                     f' {picked["nitro"]} {o.remap} {before.hex()} | {o.uc.mem_read(STORED, 0x40).hex()}')
    # TriggerMessage sequences on the timer.
    for _ in range(300):
        o.uc.mem_write(MESSAGE_KEY, b'\0' * 8)
        o.write(MESSAGE_END, '<II', 0, 0)
        now = rng.randint(0, 100000)
        steps = []
        for _ in range(rng.randint(1, 6)):
            now += rng.choice([0, 100, 400, 500, 501, 900, 4000, 5000, rng.randint(0, 9000)])
            key = rng.choice(['GA_1', 'GA_2', 'GA_XX', 'GA_15'])
            a, time, b = rng.choice([-1, 0, 5]), rng.choice([4000, 5000, 500]), rng.choice([-1, 2])
            o.write(TIME_MS, '<I', now)
            o.uc.mem_write(TEXT, key.encode() + b'\0')
            o.call(0x447B80, [TEXT, a & 0xFFFF, time, b & 0xFFFF])
            k = bytes(o.uc.mem_read(MESSAGE_KEY, 8)).split(b'\0')[0].decode()
            mb, ma = o.read(MESSAGE_B, '<ii')
            end, start = o.read(MESSAGE_END, '<II')
            steps.append(f'{now} {key} {a} {time} {b} {k or "-"} {ma} {mb} {start} {end}')
        lines.append('msg ' + ' ; '.join(steps))
    # FindGarageForObject over two to five garages close to each other.
    for _ in range(600):
        base = random_garage(rng)
        group = [base] + [garage_near(rng, base) for _ in range(rng.randint(1, 4))]
        o.write(NUM_GARAGES, '<i', 0)
        o.uc.mem_write(GARAGE, b'\0' * 0xD8 * 5)
        for g in group:
            o.add_one(g, keep=True)
        points = []
        for _ in range(6):
            x, y, z = point_near(rng, rng.choice(group), 1.6)
            o.write(MATRIX + 0x30, '<3f', x, y, z)
            found = o.call(0x44A240, [ENTITY]) & 0xFF
            points.append(f'{bits(x):08x} {bits(y):08x} {bits(z):08x} {found - 256 if found > 127 else found}')
        lines.append(f'find {len(group)} ' + ' '.join(garage_text(g) for g in group) + ' | ' + ' ; '.join(points))
    # The door object's pose: garage 0's door position, flags and type; the object's matrix; the
    # dummy's placement (no matrix) and the model's collision box.
    for _ in range(3000):
        g = random_garage(rng)
        o.add_one(g)
        t = rng.choice([1, 5, 44, 45, rng.randint(0, 46)])
        flags = rng.randint(0, 255)
        pos = f32(rng.choice([0.0, 1.0, rng.uniform(0, 1), rng.uniform(-0.1, 1.1)]))
        o.write(GARAGE + 0x4C, '<B', t)
        o.write(GARAGE + 0x4E, '<B', flags)
        o.write(GARAGE + 0x38, '<f', pos)
        heading = rng.uniform(-math.pi, math.pi)
        ch, sh = math.cos(heading), math.sin(heading)
        matrix = [f32(ch), f32(sh), 0.0, f32(-sh), f32(ch), 0.0, 0.0, 0.0, 1.0] + list(point_near(rng, g))
        dummy = [f32(matrix[9] + rng.uniform(-0.5, 0.5)), f32(matrix[10] + rng.uniform(-0.5, 0.5)),
                 f32(matrix[11] + rng.uniform(-1, 1))]
        minz, maxz = f32(rng.uniform(-3, 0.5)), f32(rng.uniform(0.5, 6))
        o.write(MATRIX, '<3fI3fI3fI3fI', *matrix[0:3], 0, *matrix[3:6], 0, *matrix[6:9], 0, *matrix[9:12], 0)
        o.write(ENTITY + 0x18, '<I', 0)
        o.write(ENTITY + 0x1C, '<I', rng.getrandbits(32))
        o.write(ENTITY + 0x147, '<b', 0)
        o.write(ENTITY + 0x170, '<I', DUMMY)
        o.write(DUMMY + 0x14, '<I', 0)
        o.write(DUMMY + 0x04, '<3f', *dummy)
        o.write(COLMODEL + 0x08, '<f', minz)
        o.write(COLMODEL + 0x14, '<f', maxz)
        o.call(0x44A4D0, [], ecx=ENTITY)
        after = o.read(MATRIX, '<3I4x3I4x3I4x3I')
        collision = o.read(ENTITY + 0x1C, '<I')[0] & 1
        lines.append('dpose ' + garage_text(g) + f' {t} {flags} {bits(pos):08x} ' +
                     ' '.join(f'{bits(v):08x}' for v in matrix + dummy + [minz, maxz]) + ' | ' +
                     ' '.join(f'{v:08x}' for v in after) + f' {collision}')
    # CGarage::FindDoorsWithGarage (0x449FF0) over an object pool of up to 12 slots: some free,
    # some of another garage, door objects near the garage (some with a matrix, some without).
    o.real_doors = True
    for _ in range(2000):
        g = random_garage(rng)
        o.add_one(g)
        n = rng.randint(0, 12)
        o.write(OBJECT_POOL_PTR, '<I', POOL)
        o.write(POOL, '<IIi', OBJECTS, POOL_FLAGS, n)
        objects = []
        for i in range(n):
            base = OBJECTS + i * OBJECT_SIZE
            free = rng.random() < 0.15
            index = rng.choice([0, 0, 0, 1, -1])
            x, y, z = point_near(rng, g, rng.choice([1.3, 3.0]))
            if rng.random() < 0.1 and objects:
                x, y = objects[-1][2], objects[-1][3]  # an equal distance
            matrix = rng.random() < 0.5
            o.uc.mem_write(base, b'\0' * OBJECT_SIZE)
            o.write(POOL_FLAGS + i, '<B', 0x80 if free else rng.randint(0, 0x7F))
            o.write(base + 0x147, '<b', index)
            if matrix:
                m = MATRIX + 0x100 + i * 0x48
                o.write(base + 0x14, '<I', m)
                o.write(m + 0x30, '<3f', x, y, z)
            else:
                o.write(base + 0x04, '<3f', x, y, z)
            objects.append((free, index, x, y, z))
        out = WORK + 0xB100
        o.write(out, '<II', 0xDEAD, 0xBEEF)
        o.call(0x449FF0, [out, out + 4], ecx=GARAGE)
        first, second = o.read(out, '<II')
        def slot(ptr):
            return -1 if ptr == 0 else (ptr - OBJECTS) // OBJECT_SIZE
        lines.append('doors ' + garage_text(g) + f' {n} ' +
                     ' '.join(f'{int(f)} {k} {bits(x):08x} {bits(y):08x} {bits(z):08x}' for f, k, x, y, z in objects) +
                     f' | {slot(first)} {slot(second)}')
    o.real_doors = False
    Path(args.fixture).parent.mkdir(parents=True, exist_ok=True)
    Path(args.fixture).write_text('\n'.join(lines) + '\n')
    print(f'{len(lines)} lines')


if __name__ == '__main__':
    main()
