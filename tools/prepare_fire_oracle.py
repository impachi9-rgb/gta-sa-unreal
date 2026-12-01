"""Run the 1.0 US fire code in Unicorn and write a fixture for tests/fire_behavior.cpp.

Original code: CFire::CreateFxSysForStrength (0x539360), Extinguish (0x5393F0) and ProcessFire (0x53A570);
CFireManager::StartFire for a point (0x539F00) and an entity (0x53A050), GetNumFiresInRange (0x5397F0);
CCreepingFire::Update (0x539CE0) and TryToStartFireAtCoors (0x53A450); CWorld::SetPedsOnFire (0x565610),
SetCarsOnFire (0x5659F0) and SetWorldOnFire (0x56B910); CTaskComplexOnFire::ComputeFireDamage (0x6333D0) and
CTaskSimplePlayerOnFire::ProcessPed (0x6335C0); the CVector / CMatrix helpers and the CRT. The entities are
blocks of the three pools with the fields that code reads. Everything the code hands to other systems
(particles, damage, crimes, lights, speech, events, the world's line and sphere tests) is a Python stub that
records the call. A basic block outside the reviewed ranges stops the run. Only generated data is written;
no executable bytes are stored. Needs unicorn and capstone.

Usage: python tools/prepare_fire_oracle.py <gta_sa.exe> <fixture.txt> [--seed N] [--cases N]
"""
import argparse
import hashlib
import math
from pathlib import Path
import random
import struct

from exe_disasm import Image
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE, UC_HOOK_BLOCK, __version__ as UNICORN_VERSION
from unicorn.x86_const import (UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_FPCW,
                               UC_X86_REG_MXCSR)

EXE_HASH = '237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059'
RETURN = 0x3000000
VCALL_TYRE = RETURN + 0x100
STACK = 0x20F0000
HEAP = 0x5000000
MODEL_INFOS = 0xA9B0C8
FIRES, MAX_GENERATIONS, CREEPING = 0xB71F80, 0xB728E0, 0xB71B68
TIME_STEP, TIME_MS, FRAME = 0xB7CB5C, 0xB7CB84, 0xB7CB4C
PLAYER_INFO = 0xB7CD98
FX_NAMES = {0x85AA8C: (0, b'fire'), 0x85AA80: (1, b'fire_med'), 0x85AA74: (2, b'fire_large')}
PEDS, VEHICLES, OBJECTS = range(1, 4), range(4, 8), range(8, 11)
SIZES = {3: 0x7C4, 2: 0xA18, 4: 0x19C}
FIRE_FIELD = {3: 0x730, 2: 0x490, 4: 0x164}

REAL = [
    (0x401000, 0x40B000),    # jump thunks of this image
    (0x407180, 0x4071C0),    # CGeneral::GetRandomNumberInRange(int, int)
    (0x4082C0, 0x408300),    # CVector::Magnitude
    (0x40FDB0, 0x40FF20),    # CVector operators
    (0x411990, 0x411A40),    # CVector operators
    (0x539360, 0x539450),    # CFire::CreateFxSysForStrength, Extinguish
    (0x5397F0, 0x539860),    # CFireManager::GetNumFiresInRange
    (0x539CE0, 0x539D10),    # CCreepingFire::Update
    (0x539F00, 0x53A270),    # CFireManager::StartFire (both)
    (0x53A450, 0x53AF00),    # CCreepingFire::TryToStartFireAtCoors, CFire::ProcessFire
    (0x565610, 0x5657F8),    # CWorld::SetPedsOnFire
    (0x5659F0, 0x565B70),    # CWorld::SetCarsOnFire
    (0x56B910, 0x56B9B8),    # CWorld::SetWorldOnFire
    (0x59AC00, 0x59CA00),    # CMatrix, CVector
    (0x5DF8F0, 0x5DF910),    # CPed::IsPlayer
    (0x5E0170, 0x5E0190),    # CPed::IsAlive
    (0x6333D0, 0x633470),    # CTaskComplexOnFire::ComputeFireDamage
    (0x6335C0, 0x6337A0),    # CTaskSimplePlayerOnFire::ProcessPed
    (0x6C22C0, 0x6C22D0),    # CDamageManager::GetEngineStatus
    (0x821000, 0x82C000),    # CRT
    (RETURN, RETURN + 0x3000),
]

KINDS = ['FxCreate', 'FxKill', 'FxOffset', 'FxConstTime', 'Crime', 'VehicleDamage', 'PlayerOnFire', 'BurstTyre',
         'ObjectFireDamage', 'Light', 'Water', 'Line', 'Sphere', 'FireDamage', 'Say', 'DamageEvent']


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


class Stop(Exception):
    pass


class Oracle:
    def __init__(self, executable):
        if hashlib.sha256(executable.read_bytes()).hexdigest() != EXE_HASH:
            raise ValueError('Executable bytes differ from the reviewed 1.0 US image')
        image = Image(executable)
        for address, (_, name) in FX_NAMES.items():
            if image.read(address, len(name) + 1) != name + b'\0':
                raise ValueError('fire particle names moved')
        self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        self.uc.mem_map(0, 0x1000)
        self.uc.mem_map(0x400000, 0x1200000)
        self.uc.mem_map(0x2000000, 0x100000)
        self.uc.mem_map(RETURN, 0x100000)
        self.uc.mem_map(HEAP, 0x100000)
        for va, size, raw in image.sections:
            self.uc.mem_write(va, image.data[raw:raw + size])
        self.uc.mem_write(RETURN, b'\xC3' * 0x200)
        s = self
        ecx = lambda uc: uc.reg_read(UC_X86_REG_ECX)
        vec = lambda uc, first: [s.arg(uc, first + i, '<f') for i in range(3)]
        at = lambda uc, index: list(s.read(s.arg(uc, index), '<3f'))
        self.stubs = {
            0x821B1E: s.rand,
            0x571A00: lambda uc: s.ret(uc, 0, 4),
            0x571B70: lambda uc: s.ret(uc, 0, 4),
            0x6E8580: s.water,
            0x4A9BE0: s.create_fx,
            0x4AA2F0: lambda uc: s.ret(uc, 0, 0),
            0x4AA3F0: lambda uc: s.event(uc, 'FxKill', pop=0),
            0x4AA660: lambda uc: s.event(uc, 'FxOffset', v=at(uc, 0), pop=4),
            0x4AA6C0: lambda uc: s.event(uc, 'FxConstTime', a=s.arg(uc, 0) & 0xFF, f=s.arg(uc, 1, '<f'), pop=8),
            0x56E210: lambda uc: s.ret(uc, s.ptr_of(s.case['playerPed']), 0),
            0x56E0D0: lambda uc: s.ret(uc, s.ptr_of(s.case['playerVehicle']), 0),
            0x532010: lambda uc: s.event(uc, 'Crime', a=s.arg(uc, 0), b=s.id_of(s.arg(uc, 1)), c=s.id_of(s.arg(uc, 2)), pop=0),
            0x5E3960: lambda uc: s.ret(uc, int(s.case['entities'][s.id_of(ecx(uc)) - 1]['inControl']), 0),
            0x6D7C90: lambda uc: s.event(uc, 'VehicleDamage', a=s.id_of(ecx(uc)), b=s.id_of(s.arg(uc, 0)), c=s.arg(uc, 1),
                                         f=s.arg(uc, 2, '<f'), v=vec(uc, 3), pop=0x18),
            0x60A020: lambda uc: s.event(uc, 'PlayerOnFire', a=s.id_of(ecx(uc)), pop=0),
            0x6D7BC0: s.find_tyre,
            VCALL_TYRE: s.burst_tyre,
            0x5A1580: lambda uc: s.event(uc, 'ObjectFireDamage', a=s.id_of(ecx(uc)), f=s.arg(uc, 0, '<f'),
                                         b=s.id_of(s.arg(uc, 1)), pop=8),
            0x7000E0: lambda uc: s.event(uc, 'Light', a=s.arg(uc, 0), v=vec(uc, 1), f=s.arg(uc, 7, '<f'),
                                         w=[s.arg(uc, i, '<f') for i in (8, 9, 10)], b=s.arg(uc, 11) & 0xFF,
                                         c=s.arg(uc, 12) & 0xFF, pop=0),
            0x5674E0: s.vertical_line,
            0x569E20: s.sphere,
            0x601070: lambda uc: s.ret(uc, int(s.case['swimming']), 0),
            0x4AD3F0: lambda uc: s.event(uc, 'FireDamage', a=s.id_of(s.arg(uc, 0)), f=s.arg(uc, 1, '<f'),
                                         b=s.arg(uc, 2) | (s.arg(uc, 3) << 8), c=s.arg(uc, 4) & 0xFF, pop=0x14,
                                         value=ecx(uc)),
            0x4B5AC0: s.damage_response,
            0x4AD420: lambda uc: s.ret(uc, 0, 0),
            0x56D2D0: lambda uc: s.ret(uc, 1, 0),
            0x5EFFE0: lambda uc: s.event(uc, 'Say', a=s.arg(uc, 0), pop=0x18),
            0x4AD830: lambda uc: s.ret(uc, ecx(uc), 0x1C),
            0x4AB420: lambda uc: s.event(uc, 'DamageEvent', pop=8),
            0x4AD960: lambda uc: s.ret(uc, 0, 0),
        }
        for address in self.stubs:
            self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=address, end=address)
        self.uc.hook_add(UC_HOOK_BLOCK, self.block)
        self.real = sorted(REAL)

    def read(self, address, f):
        return struct.unpack(f, self.uc.mem_read(address, struct.calcsize(f)))

    def write(self, address, f, *values):
        self.uc.mem_write(address, struct.pack(f, *values))

    def alloc(self, size):
        address = self.top
        self.uc.mem_write(address, bytes(size))
        self.top += (size + 15) & ~15
        return address

    def block(self, uc, address, size, _):
        if address in self.stubs:
            return
        for low, high in self.real:
            if low <= address < high:
                return
        self.stray = address
        uc.emu_stop()

    def dispatch(self, uc, address, size, _):
        self.stubs[address](uc)

    def arg(self, uc, index, f='<I'):
        sp = uc.reg_read(UC_X86_REG_ESP)
        return struct.unpack(f, uc.mem_read(sp + 4 + 4 * index, 4))[0]

    def ret(self, uc, value, pop):
        sp = uc.reg_read(UC_X86_REG_ESP)
        uc.reg_write(UC_X86_REG_EAX, value & 0xFFFFFFFF)
        uc.reg_write(UC_X86_REG_EIP, struct.unpack('<I', uc.mem_read(sp, 4))[0])
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)

    def event(self, uc, kind, a=0, b=0, c=0, f=0.0, g=0.0, v=(0.0, 0.0, 0.0), w=(0.0, 0.0, 0.0), pop=0, value=0):
        self.events.append([kind, a & 0xFFFFFFFF, b & 0xFFFFFFFF, c & 0xFFFFFFFF, f, g, list(v), list(w)])
        if uc is not None:
            self.ret(uc, value, pop)

    def rand(self, uc):
        value = self.case['rands'][self.rand_index]
        self.rand_index += 1
        self.ret(uc, value, 0)

    def water(self, uc):
        present, level = self.case['water']
        self.event(None, 'Water', v=[self.arg(uc, i, '<f') for i in range(3)])
        self.write(self.arg(uc, 3), '<f', level)
        self.ret(uc, int(present), 0)

    def vertical_line(self, uc):
        hit, z = self.case['line']
        self.event(None, 'Line', v=list(self.read(self.arg(uc, 0), '<3f')), f=self.arg(uc, 1, '<f'))
        self.write(self.arg(uc, 2) + 8, '<f', z)
        self.ret(uc, int(hit), 0)

    def sphere(self, uc):
        self.event(uc, 'Sphere', v=[self.arg(uc, i, '<f') for i in range(3)], f=self.arg(uc, 3, '<f'), pop=0,
                   value=self.fx_pool if self.case['sphere'] else 0)

    def create_fx(self, uc):
        name, position = self.arg(uc, 0), self.arg(uc, 1)
        created = self.case['fx'][self.fx_index % len(self.case['fx'])]
        self.fx_index += 1
        self.event(uc, 'FxCreate', a=FX_NAMES[name][0], b=self.arg(uc, 3) & 0xFF, c=int(self.arg(uc, 2) != 0),
                   v=list(self.read(position, '<3f')), pop=0x10, value=self.alloc(0x40) if created else 0)

    def find_tyre(self, uc):
        self.tyre_point = [self.arg(uc, 0, '<f'), self.arg(uc, 1, '<f'), 0.0]
        self.ret(uc, self.case['tyre'], 8)

    def burst_tyre(self, uc):
        self.event(uc, 'BurstTyre', a=self.id_of(uc.reg_read(UC_X86_REG_ECX)), b=self.arg(uc, 0) & 0xFF,
                   c=self.arg(uc, 1) & 0xFF, v=self.tyre_point, pop=8)

    def damage_response(self, uc):
        self.write(self.arg(uc, 1) + 8, '<B', int(self.case['healthZero']))
        self.ret(uc, 0, 0xC)

    def ptr_of(self, index):
        return 0 if index == 0 else self.entities[index - 1]

    def id_of(self, pointer):
        return 0 if pointer == 0 else self.entities.index(pointer) + 1

    def fire_ptr(self, slot):
        return 0 if slot == 0 else FIRES + 0x28 * (slot - 1)

    def fire_slot(self, pointer):
        return 0 if pointer == 0 else (pointer - FIRES) // 0x28 + 1

    def setup(self, c):
        self.case, self.top, self.events, self.stray = c, HEAP, [], None
        self.rand_index = self.fx_index = 0
        self.fx_pool = self.alloc(0x40)
        self.write(TIME_STEP, '<f', c['timeStep'])
        self.write(TIME_MS, '<I', c['timeMs'])
        self.write(FRAME, '<I', c['frame'])
        self.write(MAX_GENERATIONS, '<i', c['maxGenerations'])
        self.write(0xB6F03C, '<I', 0)
        self.write(0xB6F02C, '<3f', *c['camera'])
        self.write(0xB7CD74, '<B', 0)
        self.uc.mem_write(CREEPING, bytes(1024))
        for index, value in c['creeping']:
            self.write(CREEPING + index, '<B', value)
        vtable = self.alloc(0x200)
        self.write(vtable + 0xB0, '<I', VCALL_TYRE)
        self.entities = [0] * 10
        pools = {}
        for kind, ids, pool_address in ((3, PEDS, 0xB74490), (2, VEHICLES, 0xB74494), (4, OBJECTS, 0xB7449C)):
            base, flags, pool = self.alloc(SIZES[kind] * len(ids)), self.alloc(16), self.alloc(0x20)
            self.write(pool, '<III', base, flags, len(ids))
            self.write(pool_address, '<I', pool)
            for n, index in enumerate(ids):
                self.entities[index - 1] = base + SIZES[kind] * n
                self.write(flags + n, '<B', 0 if c['entities'][index - 1]['exists'] else 0x80)
            pools[kind] = base
        for index, e in enumerate(c['entities'], start=1):
            p = self.entities[index - 1]
            kind = 3 if index in PEDS else 2 if index in VEHICLES else 4
            self.write(p, '<I', vtable)
            m = self.alloc(0x48)
            self.write(p + 0x14, '<I', m)
            for i, offset in enumerate((0, 0x10, 0x20, 0x30)):
                self.write(m + offset, '<3f', *e['matrix'][3 * i:3 * i + 3])
            self.write(p + 0x36, '<B', kind | (e['status'] << 3))
            self.write(p + 0x40, '<I', e['physicalFlags'])
            self.write(p + 0x44, '<3f', *e['moveSpeed'])
            self.write(p + FIRE_FIELD[kind], '<I', self.fire_ptr(e['fire']))
            if kind == 3:
                self.write(p + 0x530, '<I', e['pedState'])
                self.write(p + 0x598, '<I', e['pedType'])
                self.write(p + 0x46C, '<I', 0x100 if e['inVehicle'] else 0)
                self.write(p + 0x58C, '<I', self.ptr_of(e['vehicle']))
                self.write(p + 0xFC, '<I', self.fx_pool if e['attached'] else 0)
                self.write(p + 0x734, '<f', e['fireMult'])
                self.write(p + 0x47C, '<I', self.alloc(0x300))
            elif kind == 2:
                self.write(p + 0x22, '<h', e['model'])
                self.write(p + 0x590, '<II', e['vehicleType'], e['subType'])
                self.write(p + 0x5A4, '<B', e['engineStatus'])
                self.write(p + 0x4C0, '<f', e['health'])
                info, structure = self.alloc(0x100), self.alloc(0x400)
                self.write(MODEL_INFOS + 4 * e['model'], '<I', info)
                self.write(info + 0x5C, '<I', structure)
                self.write(structure, '<3f', *e['dummy'])
        for i, f in enumerate(c['fires']):
            a = FIRES + 0x28 * i
            self.write(a, '<Bxh3fIIIfbBxxI', f['flags'], f['scriptRef'], *f['position'], self.ptr_of(f['onFire']),
                       self.ptr_of(f['started']), f['timeToBurn'], f['strength'], f['generations'], f['removal'],
                       self.alloc(0x40) if f['fx'] else 0)
        self.write(PLAYER_INFO, '<I', self.ptr_of(c['focusPed']))
        self.write(0xB7CEE6, '<B', int(c['playerFireProof']))

    def state(self, c):
        words = []
        for i in range(60):
            flags, script, x, y, z, on, started, burn, strength, generations, removal, fx = self.read(FIRES + 0x28 * i, '<Bxh3fIIIfbBxxI')
            words += [flags, script & 0xFFFFFFFF, bits(x), bits(y), bits(z), self.id_of(on), self.id_of(started), burn,
                      bits(strength), generations & 0xFFFFFFFF, removal, int(fx != 0)]
        for index in range(1, 11):
            kind = 3 if index in PEDS else 2 if index in VEHICLES else 4
            words.append(self.fire_slot(self.read(self.entities[index - 1] + FIRE_FIELD[kind], '<I')[0]))
        for index in VEHICLES:
            words.append(bits(self.read(self.entities[index - 1] + 0x4C0, '<f')[0]))
        for index in PEDS:
            words.append(self.read(self.entities[index - 1] + 0x40, '<I')[0])
        cells = self.uc.mem_read(CREEPING, 1024)
        nonzero = [(i, cells[i]) for i in range(1024) if cells[i]]
        words.append(len(nonzero))
        for index, value in nonzero:
            words += [index, value]
        return words

    def call(self, address, *args, ecx=0):
        sp = STACK
        self.write(sp, f'<{1 + len(args)}I', RETURN, *[a & 0xFFFFFFFF for a in args])
        self.uc.reg_write(UC_X86_REG_ESP, sp)
        self.uc.reg_write(UC_X86_REG_ECX, ecx)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        self.uc.reg_write(UC_X86_REG_MXCSR, 0x1F80)
        self.uc.emu_start(address, RETURN, count=5_000_000)
        if self.stray is not None:
            raise Stop(f'code outside the reviewed ranges at {self.stray:#x}')
        if self.uc.reg_read(UC_X86_REG_EIP) != RETURN:
            raise Stop(f'did not return: eip {self.uc.reg_read(UC_X86_REG_EIP):#x}')
        return self.uc.reg_read(UC_X86_REG_EAX)

    def run(self, c):
        self.setup(c)
        kind, p = c['kind'], c['params']
        fb = bits
        if kind == 'startpos':
            result = self.fire_slot(self.call(0x539F00, *[fb(x) for x in p['position']], fb(0.8), int(p['unused']),
                                              self.ptr_of(p['creator']), p['time'], p['generations'] & 0xFF,
                                              int(p['noise']), ecx=FIRES))
        elif kind == 'startent':
            result = self.fire_slot(self.call(0x53A050, self.ptr_of(p['target']), self.ptr_of(p['creator']), fb(0.8),
                                              int(p['unused']), p['time'], p['generations'] & 0xFF, ecx=FIRES))
        elif kind == 'extinguish':
            self.call(0x5393F0, ecx=self.fire_ptr(p['fire']))
            result = 0
        elif kind == 'process':
            self.call(0x53A570, ecx=self.fire_ptr(p['fire']))
            result = 0
        elif kind == 'range':
            point = self.alloc(0x10)
            self.write(point, '<3f', *p['position'])
            result = self.call(0x5397F0, point, fb(p['range']), ecx=FIRES)
        elif kind == 'creepupdate':
            self.call(0x539CE0)
            result = 0
        elif kind == 'creeptry':
            result = self.call(0x53A450, *[fb(x) for x in p['position']], p['generations'] & 0xFF, int(p['unused']),
                               int(p['script']), fb(p['zDistance'])) & 0xFF
        elif kind == 'peds':
            self.call(0x565610, *[fb(x) for x in p['position']], fb(p['radius']), self.ptr_of(p['creator']))
            result = 0
        elif kind == 'cars':
            self.call(0x5659F0, *[fb(x) for x in p['position']], fb(p['radius']), self.ptr_of(p['creator']))
            result = 0
        elif kind == 'world':
            self.call(0x56B910, *[fb(x) for x in p['position']], fb(p['radius']), self.ptr_of(p['creator']))
            result = 0
        elif kind == 'damage':
            response = self.alloc(0x10)
            self.call(0x6333D0, self.ptr_of(p['ped']), response)
            result = 0
        elif kind == 'task':
            task = self.alloc(0x20)
            self.write(task + 8, '<IIBB', p['timerStart'], p['timerInterval'], int(p['timerStarted']), int(p['timerStopped']))
            self.write(task + 0x14, '<B', int(p['added']))
            done = self.call(0x6335C0, self.ptr_of(p['ped']), ecx=task) & 0xFF
            start, interval, started, stopped = self.read(task + 8, '<IIBB')
            result = [done, start, interval, started, stopped, self.read(task + 0x14, '<B')[0]]
        else:
            raise ValueError(kind)
        results = result if isinstance(result, list) else [result]
        return results + self.state(c)


def unit(rng):
    while True:
        v = [rng.gauss(0, 1) for _ in range(3)]
        n = math.sqrt(sum(x * x for x in v))
        if n > 1e-3:
            return [x / n for x in v]


def random_matrix(rng, position):
    heading = rng.uniform(-math.pi, math.pi)
    pitch, roll = rng.choice([0.0, rng.uniform(-0.3, 0.3)]), rng.choice([0.0, rng.uniform(-0.3, 0.3)])
    ch, sh, cp, sp, cr, sr = math.cos(heading), math.sin(heading), math.cos(pitch), math.sin(pitch), math.cos(roll), math.sin(roll)
    right = [ch * cr + sh * sp * sr, sh * cr - ch * sp * sr, -cp * sr]
    forward = [-sh * cp, ch * cp, sp]
    up = [ch * sr - sh * sp * cr, sh * sr + ch * sp * cr, cp * cr]
    return [f32(x) for x in right + forward + up + position]


def vec(rng, scale):
    return [f32(rng.uniform(-scale, scale)) for _ in range(3)]


def near(rng, centre, reach):
    d = unit(rng)
    r = rng.choice([0.0, 0.5, 1.0, 1.09, 1.1, 1.9, 2.0, 2.1, 2.9, 3.0, 3.1, 3.4, 3.6, 5.9, 6.1, rng.uniform(0, reach)])
    return [f32(centre[i] + d[i] * r) for i in range(3)]


def random_case(rng, kind):
    time_ms = rng.choice([rng.randrange(1000, 5_000_000), rng.randrange(8000, 200_000), 0x7FFFFF00, 0x80000400, 40_000_001])
    centre = [f32(rng.uniform(-2500, 2500)), f32(rng.uniform(-2500, 2500)), f32(rng.uniform(0, 60))]
    entities = []
    for index in range(1, 11):
        kind_of = 3 if index in PEDS else 2 if index in VEHICLES else 4
        physical = rng.choice([2, 2, 2, 2, 0x80002, 0x400002, 0x480002])
        entities.append({
            'exists': index == 1 or rng.random() < 0.85, 'matrix': random_matrix(rng, near(rng, centre, 9.0)),
            'status': rng.choice([0, 3, 4, 4, 5]) if kind_of == 2 else 0, 'physicalFlags': physical,
            'moveSpeed': vec(rng, rng.choice([0.0, 0.1, 0.5])), 'fire': 0,
            'pedState': rng.choice([1, 1, 1, 0x36, 0x37, 0x3F]), 'pedType': 0 if index == 1 else rng.choice([4, 4, 6, 7, 1]),
            'inVehicle': rng.random() < 0.2, 'vehicle': rng.choice([0, 4, 5, 6, 7]), 'inControl': rng.random() < 0.85,
            'attached': rng.random() < 0.1, 'fireMult': f32(rng.choice([1.0, 1.0, 0.5, 2.0])),
            'model': rng.choice([400, 400, 407, 481, 510, 522]), 'vehicleType': rng.choice([0, 0, 0, 9, 5]),
            'subType': rng.choice([0, 0, 0, 9, 10, 10]), 'engineStatus': rng.choice([0, 0, 100, 224, 225, 250]),
            'health': f32(rng.choice([1000.0, 300.0])), 'dummy': vec(rng, 2.0),
        })
    for e in entities:
        if e['vehicle'] and not entities[e['vehicle'] - 1]['exists']:
            e['vehicle'] = 0
    # The dummy belongs to the model: vehicles of one model share it.
    dummies = {}
    for e in entities:
        e['dummy'] = dummies.setdefault(e['model'], e['dummy'])
    existing = [i for i in range(1, 11) if entities[i - 1]['exists']]
    fires = []
    active = rng.choice([0, 1, 2, 3, 8, 24, 25, 26, 55, 58, 60])
    order = list(range(60))
    rng.shuffle(order)
    burning = set(order[:active])
    for i in range(60):
        on = rng.choice([0, 0, 0] + existing) if i in burning else 0
        flags = 0x14
        if i in burning:
            flags = 1 | rng.choice([0, 0, 0, 2]) | rng.choice([0, 4]) | rng.choice([0, 0, 8]) | rng.choice([0, 0x10])
        elif rng.random() < 0.05:
            flags = 0x16
        fires.append({
            'flags': flags, 'scriptRef': 1, 'position': near(rng, centre, 9.0) if i in burning else [0.0] * 3, 'onFire': on,
            'started': rng.choice([0, 0] + existing),
            'timeToBurn': (time_ms + rng.choice([-500, -1, 0, 1, 300, 2333, 3400, 3600, 7000, 20000])) & 0xFFFFFFFF if i in burning else 0,
            'strength': f32(rng.choice([1.0, 1.0, 1.5, 1.998, 1.9995, 2.0, 2.4, 2.9999, 3.0, 0.9, 1.0000001])),
            'generations': rng.choice([100, 100, 3, 2, 1, 0, 0, -1, -128, 127]), 'removal': rng.choice([60, 60, 60, 5, 0, 255]),
            'fx': i in burning and rng.random() < 0.8,
        })
    # Most burning entities point back at their fire; some point elsewhere.
    for i, f in enumerate(fires):
        if f['onFire'] and rng.random() < 0.85:
            entities[f['onFire'] - 1]['fire'] = i + 1
    for e in entities:
        if e['fire'] == 0 and rng.random() < 0.05:
            e['fire'] = rng.randrange(1, 61)
    creeping = [(rng.randrange(1024), rng.choice([1, 3, 4, 5, 6, 7, 200])) for _ in range(rng.choice([0, 0, 3, 40]))]
    camera = near(rng, centre, 9.0)
    if rng.random() < 0.7:
        camera = [f32(centre[0] + rng.choice([4.0, 30.0, 59.0, 61.0, 250.0])), centre[1], f32(centre[2] + 2.0)]
    c = {
        'kind': kind, 'entities': entities, 'fires': fires, 'creeping': creeping, 'camera': camera,
        'timeStep': f32(rng.choice([1.0, 1.0, 1.6666666, 1.6666666, 0.5, 2.0, 3.0, 0.83, 50.0])), 'timeMs': time_ms,
        'frame': rng.randrange(0, 1 << 20), 'maxGenerations': rng.choice([999999, 999999, 999999, 1, 0, 50]),
        'playerPed': 1, 'playerVehicle': rng.choice([0, 0, 0] + [i for i in VEHICLES if entities[i - 1]['exists']]),
        'focusPed': rng.choice([1, 1, 2]), 'playerFireProof': rng.random() < 0.2,
        'rands': [rng.randrange(0, 32768) if rng.random() < 0.45 else rng.choice([0, 32, 64, 128, 256, 4, 16, 3, 1, 127, 32767, 16384, 0x7F80, 0x60])
                  for _ in range(60)],
        'water': (rng.random() < 0.3, f32(centre[2] + rng.uniform(-10, 10))), 'line': (rng.random() < 0.8, f32(centre[2] + rng.uniform(-9, 3))),
        'sphere': rng.random() < 0.7, 'fx': [rng.random() < 0.9 for _ in range(4)], 'tyre': rng.randrange(4),
        'swimming': rng.random() < 0.15, 'healthZero': rng.random() < 0.3, 'params': {},
    }
    position = near(rng, centre, 9.0)
    creator = rng.choice([0, 0] + existing)
    if kind == 'startpos':
        c['params'] = {'position': position, 'unused': rng.random() < 0.5, 'creator': creator,
                       'time': rng.choice([7000, 20000, 5600, 8399, 30000, 0]), 'generations': rng.choice([3, 100, 0, -1, 2, 127]),
                       'noise': rng.random() < 0.5}
    elif kind == 'startent':
        c['params'] = {'target': rng.choice(existing), 'creator': creator, 'unused': True,
                       'time': rng.choice([7000, 7000, 0, 20000]), 'generations': rng.choice([100, 2, 0, -1])}
    elif kind in ('extinguish', 'process'):
        pool = sorted(burning) if kind == 'process' and burning else list(range(60))
        if kind == 'process' and not burning:
            fires[0]['flags'] |= 1
            fires[0]['position'] = near(rng, centre, 9.0)
            fires[0]['timeToBurn'] = time_ms + 3000
        c['params'] = {'fire': rng.choice(pool) + 1}
    elif kind == 'range':
        c['params'] = {'position': position, 'range': f32(rng.choice([2.0, 2.0, 0.0, 6.0, 20.0]))}
        if burning and rng.random() < 0.5:
            f = fires[sorted(burning)[0]]
            c['params']['position'] = [f32(f['position'][0] + 2.0), f['position'][1], f32(f['position'][2] + 30.0)]
    elif kind == 'creeptry':
        c['params'] = {'position': position, 'generations': rng.choice([0, 3, 99, -1]), 'unused': rng.random() < 0.5,
                       'script': rng.random() < 0.3, 'zDistance': f32(10.0)}
    elif kind in ('peds', 'cars', 'world'):
        c['params'] = {'position': position, 'radius': f32(rng.choice([6.0, 6.0, 0.1, 2.0, 12.0])), 'creator': creator}
    elif kind == 'damage':
        c['params'] = {'ped': rng.choice([i for i in PEDS if entities[i - 1]['exists']])}
    elif kind == 'task':
        started = rng.random() < 0.8
        c['params'] = {'ped': rng.choice([1, 1] + [i for i in PEDS if entities[i - 1]['exists']]),
                       'timerStart': (time_ms - rng.choice([0, 100, 4999, 5000, 5001, 9000])) & 0xFFFFFFFF if started else 0,
                       'timerInterval': 5000 if started else 0, 'timerStarted': started, 'timerStopped': rng.random() < 0.1,
                       'added': rng.random() < 0.3}
    return c


def hex_words(values):
    return [f'{x & 0xFFFFFFFF:x}' for x in values]


def input_words(c):
    words = [bits(c['timeStep']), c['timeMs'], c['frame'], c['maxGenerations'], c['playerPed'], c['playerVehicle'],
             c['focusPed'], int(c['playerFireProof']), *[bits(x) for x in c['camera']], int(c['water'][0]),
             bits(c['water'][1]), int(c['line'][0]), bits(c['line'][1]), int(c['sphere']), *[int(x) for x in c['fx']],
             c['tyre'], int(c['swimming']), int(c['healthZero'])]
    for e in c['entities']:
        words += [int(e['exists']), *[bits(x) for x in e['matrix']], e['status'], e['physicalFlags'],
                  *[bits(x) for x in e['moveSpeed']], e['fire'], e['pedState'], e['pedType'], int(e['inVehicle']),
                  e['vehicle'], int(e['inControl']), int(e['attached']), bits(e['fireMult']), e['model'],
                  e['vehicleType'], e['subType'], e['engineStatus'], bits(e['health']), *[bits(x) for x in e['dummy']]]
    for f in c['fires']:
        words += [f['flags'], f['scriptRef'], *[bits(x) for x in f['position']], f['onFire'], f['started'],
                  f['timeToBurn'], bits(f['strength']), f['generations'], f['removal'], int(f['fx'])]
    words.append(len(c['creeping']))
    for index, value in c['creeping']:
        words += [index, value]
    return words


def params_words(c):
    p, kind = c['params'], c['kind']
    if kind == 'startpos':
        return [*[bits(x) for x in p['position']], int(p['unused']), p['creator'], p['time'], p['generations'], int(p['noise'])]
    if kind == 'startent':
        return [p['target'], p['creator'], int(p['unused']), p['time'], p['generations']]
    if kind in ('extinguish', 'process'):
        return [p['fire']]
    if kind == 'range':
        return [*[bits(x) for x in p['position']], bits(p['range'])]
    if kind == 'creeptry':
        return [*[bits(x) for x in p['position']], p['generations'], int(p['unused']), int(p['script']), bits(p['zDistance'])]
    if kind in ('peds', 'cars', 'world'):
        return [*[bits(x) for x in p['position']], bits(p['radius']), p['creator']]
    if kind == 'damage':
        return [p['ped']]
    if kind == 'task':
        return [p['ped'], p['timerStart'], p['timerInterval'], int(p['timerStarted']), int(p['timerStopped']), int(p['added'])]
    return []


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--seed', type=int, default=20261115)
    parser.add_argument('--cases', type=int, default=6000)
    args = parser.parse_args()
    oracle = Oracle(args.exe)
    rng = random.Random(args.seed)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    plan = [('process', 0.50), ('startpos', 0.08), ('startent', 0.10), ('extinguish', 0.04), ('range', 0.03),
            ('creepupdate', 0.03), ('creeptry', 0.06), ('peds', 0.04), ('cars', 0.03), ('world', 0.03),
            ('damage', 0.02), ('task', 0.04)]
    counts = {}
    with args.fixture.open('w', newline='\n') as out:
        out.write(f'# fire oracle: exe sha256 {EXE_HASH}, unicorn {UNICORN_VERSION}, seed {args.seed}\n')
        for kind, share in plan:
            for _ in range(max(1, int(args.cases * share))):
                c = random_case(rng, kind)
                try:
                    after = oracle.run(c)
                except Stop as stop:
                    raise SystemExit(f'{kind}: {stop}')
                counts[kind] = counts.get(kind, 0) + 1
                fields = ['case', kind, 'p', *hex_words(params_words(c)), 'r', *[str(r) for r in c['rands']],
                          'in', *hex_words(input_words(c)), 'out', *hex_words(after),
                          'used', str(oracle.rand_index), 'ev', str(len(oracle.events))]
                for name, a, b, cc, f, g, v, w in oracle.events:
                    fields += [str(KINDS.index(name)), f'{a:x}', f'{b:x}', f'{cc:x}', f'{bits(f):x}', f'{bits(g):x}',
                               *[f'{bits(x):x}' for x in v], *[f'{bits(x):x}' for x in w]]
                out.write(' '.join(fields) + '\n')
    print('fire oracle: ' + ', '.join(f'{k} {n}' for k, n in counts.items()) + f' -> {args.fixture}')


if __name__ == '__main__':
    main()
