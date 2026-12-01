"""Run the 1.0 US explosion code in Unicorn and write a fixture for tests/explosion_behavior.cpp.

Original code: CExplosion::AddExplosion (0x736A50) and Update (0x737620), CWorld::TriggerExplosionSectorList
(0x567750) with CObject::TryToExplode, CPhysical::ApplyMoveForce / ApplyTurnForce / ApplyForce / GetSpeed,
CCollision::ProcessSphereBox, the CVector / CMatrix helpers and the CRT, and CBike::BlowUpCar (0x6BEA10). The
entities are zeroed blocks with the fields that code reads. Everything the code hands to other systems
(particles, audio, fires, damage, crimes, the camera, the pad) is a Python stub that records the call. A basic
block outside the reviewed ranges stops the run, so no other game code executes silently. Only generated data
is written; no executable bytes are stored. Needs unicorn and capstone.

Usage: python tools/prepare_explosion_oracle.py <gta_sa.exe> <fixture.txt> [--seed N] [--cases N]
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
FLOAT_THUNK, FLOAT_VALUE = RETURN + 0x2000, RETURN + 0x2100
VCALL_STATIC, VCALL_DAMAGE = RETURN + 0x100, RETURN + 0x110
STACK = 0x20F0000
HEAP = 0x5000000
PLAYER_INFO = 0xB7CD98
MODEL_INFOS = 0xA9B0C8
SLOTS = 0xC88950
TIME_STEP, TIME_MS, FRAME = 0xB7CB5C, 0xB7CB84, 0xB7CB4C
FX_NAMES = {0x872BB8: 0, 0x872BA4: 1, 0x872B90: 2, 0x872B80: 3, 0x872B70: 4, 0x872BC8: 5}
MI_FENCE, MI_FENCE2, MI_HYDRANT, MI_ATM = 1412, 1413, 1211, 2942

REAL = [
    (0x401000, 0x40B000),    # jump thunks of this image
    (0x404330, 0x404350),    # the smaller of two floats
    (0x407180, 0x4071C0),    # CGeneral::GetRandomNumberInRange(int, int)
    (0x40EE70, 0x40EE75),    # CColBox::Set: a jump to its body at 0x1567850
    (0x40FD10, 0x40FD50),    # CColSphere::Set
    (0x40FDB0, 0x40FF20),    # DotProduct, CVector operators
    (0x411990, 0x411A40),    # CVector operators
    (0x411EC0, 0x4120C0),    # the box distance helpers of ProcessSphereBox
    (0x412130, 0x412700),    # CCollision::ProcessSphereBox
    (0x41BD90, 0x41BDC0),    # CGeneral::GetRandomNumberInRange(float, float)
    (0x420800, 0x420820),    # the larger of two floats
    (0x5429F0, 0x542DD0),    # CPhysical::ApplyMoveForce, ApplyTurnForce, ApplyForce, GetSpeed
    (0x567750, 0x5684A0),    # CWorld::TriggerExplosionSectorList
    (0x59AC00, 0x59CA00),    # CMatrix, CVector
    (0x59F2D0, 0x59F300),    # CObject::TryToExplode
    (0x6BEA10, 0x6BEB20),    # CBike::BlowUpCar
    (0x736A50, 0x737B20),    # CExplosion::AddExplosion, Update
    (0x821000, 0x82C000),    # CRT
    (0x1567850, 0x1567898),  # CColBox::Set
    (RETURN, RETURN + 0x3000),
]

KINDS = ['Havoc', 'Fx', 'Audio', 'Crime', 'Interesting', 'StartFire', 'FireStat', 'Shadow', 'Trigger', 'CamShake',
         'PadShake', 'Light', 'Creeping', 'PedsOnFire', 'CarsOnFire', 'WorldOnFire', 'ObjectExplode', 'SetNotStatic',
         'Window', 'Hydrant', 'ObjectDamage', 'KnockOff', 'RealPhysics', 'Inflict', 'PlaneDamage', 'LocalDirection',
         'PedDamage', 'PedCrime', 'ClumpFlag', 'KillPeds', 'LawEnforcer', 'Explosion', 'Darkel', 'Ground', 'Water',
         'Line']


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
        self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        self.uc.mem_map(0, 0x1000)
        self.uc.mem_map(0x400000, 0x1200000)
        self.uc.mem_map(0x2000000, 0x100000)
        self.uc.mem_map(RETURN, 0x100000)
        self.uc.mem_map(HEAP, 0x100000)
        for va, size, raw in image.sections:
            self.uc.mem_write(va, image.data[raw:raw + size])
        self.uc.mem_write(RETURN, b'\xC3' * 0x200)
        self.uc.mem_write(FLOAT_THUNK, bytes([0xD9, 0x05]) + struct.pack('<I', FLOAT_VALUE) + bytes([0xC3]))
        s = self
        vec = lambda uc, first: [s.arg(uc, first + i, '<f') for i in range(3)]
        at = lambda uc, index: list(s.read(s.arg(uc, index), '<3f'))
        self.stubs = {
            0x56E210: lambda uc: s.ret(uc, s.ptr_of(s.case['playerPed']), 0),
            0x571A00: lambda uc: s.ret(uc, 0, 4),
            0x571B70: lambda uc: s.ret(uc, 0, 4),
            0x821B1E: s.rand,
            0x5696C0: s.ground,
            0x6E8580: s.water,
            0x4A9BE0: s.create_fx,
            0x4AA3D0: lambda uc: s.ret(uc, 0, 0),
            0x4DCBE0: lambda uc: s.event(uc, 'Audio', f=s.arg(uc, 2, '<f'), v=at(uc, 1), pop=0xC),
            0x532010: s.crime,
            0x602590: lambda uc: s.event(uc, 'Interesting', a=s.id_of(s.arg(uc, 1)), pop=8),
            0x539F00: lambda uc: s.event(uc, 'StartFire', v=vec(uc, 0), f=s.arg(uc, 3, '<f'),
                                         a=(s.arg(uc, 4) & 0xFF) | ((s.arg(uc, 8) & 0xFF) << 1) | ((s.arg(uc, 7) & 0xFF) << 8),
                                         b=s.arg(uc, 6), c=s.id_of(s.arg(uc, 5)), pop=0x24),
            0x55C180: lambda uc: s.event(uc, 'FireStat', a=s.arg(uc, 0), pop=0),
            0x706F60: lambda uc: s.event(uc, 'Shadow', v=at(uc, 2), pop=0),
            0x56B790: lambda uc: s.event(uc, 'Trigger', v=at(uc, 0), f=s.arg(uc, 1, '<f'), g=s.arg(uc, 2, '<f'),
                                         a=s.id_of(s.arg(uc, 3)), b=s.id_of(s.arg(uc, 4)), c=s.arg(uc, 5) & 0xFF,
                                         w=[s.arg(uc, 6, '<f'), 0.0, 0.0], pop=0),
            0x50A9F0: lambda uc: s.event(uc, 'CamShake', f=s.arg(uc, 0, '<f'), v=vec(uc, 1), pop=0x10),
            0x53FB70: lambda uc: s.ret(uc, s.pads + 0x100 * s.arg(uc, 0), 0),
            0x53F9A0: lambda uc: s.event(uc, 'PadShake', a=(uc.reg_read(UC_X86_REG_ECX) - s.pads) // 0x100,
                                         b=s.arg(uc, 0) & 0xFFFF, c=s.arg(uc, 1) & 0xFF, v=vec(uc, 2), pop=0x14),
            0x441390: lambda uc: s.ret(uc, int(s.case['coop']), 0),
            0x53A450: lambda uc: s.event(uc, 'Creeping', v=vec(uc, 0), a=s.arg(uc, 3) & 0xFF, b=s.arg(uc, 4) & 0xFF,
                                         c=s.arg(uc, 5) & 0xFF, f=s.arg(uc, 6, '<f'), pop=0),
            0x7000E0: lambda uc: s.event(uc, 'Light', a=s.arg(uc, 0), v=vec(uc, 1), f=s.arg(uc, 7, '<f'),
                                         w=[s.arg(uc, i, '<f') for i in (8, 9, 10)], b=s.arg(uc, 11) & 0xFF,
                                         c=s.arg(uc, 12) & 0xFF, pop=0),
            0x565610: lambda uc: s.event(uc, 'PedsOnFire', v=vec(uc, 0), f=s.arg(uc, 3, '<f'), a=s.id_of(s.arg(uc, 4)), pop=0),
            0x5659F0: lambda uc: s.event(uc, 'CarsOnFire', v=vec(uc, 0), f=s.arg(uc, 3, '<f'), a=s.id_of(s.arg(uc, 4)), pop=0),
            0x56B910: lambda uc: s.event(uc, 'WorldOnFire', v=vec(uc, 0), f=s.arg(uc, 3, '<f'), a=s.id_of(s.arg(uc, 4)), pop=0),
            0x5674E0: s.vertical_line,
            # The sector list.
            0x5A1340: lambda uc: s.event(uc, 'ObjectExplode', a=s.id_of(uc.reg_read(UC_X86_REG_ECX)), pop=0),
            0x46A760: lambda uc: s.ret(uc, int(s.case['glass']), 0),
            0x71C1A0: lambda uc: s.event(uc, 'Window', a=s.id_of(s.arg(uc, 0)), v=vec(uc, 1), pop=0),
            VCALL_STATIC: s.set_static,
            0x542800: lambda uc: s.ret(uc, 0, 0),
            0x4A0D70: lambda uc: s.event(uc, 'Hydrant', v=at(uc, 0), pop=4),
            0x5A0D90: lambda uc: s.event(uc, 'ObjectDamage', a=s.id_of(uc.reg_read(UC_X86_REG_ECX)),
                                         f=s.arg(uc, 0, '<f'), b=s.id_of(s.arg(uc, 3)), c=s.arg(uc, 4), pop=0x14),
            0x4AFCF0: s.knock_off,
            0x4AB420: lambda uc: s.ret(uc, 0, 8),
            0x4AFE70: lambda uc: s.ret(uc, 0, 0),
            0x5DEF60: s.local_direction,
            0x73A530: s.rider_damage,
            0x423FC0: lambda uc: s.event(uc, 'RealPhysics', a=s.id_of(s.arg(uc, 0)), pop=0),
            0x6D7C90: s.inflict,
            0x535300: lambda uc: s.ret(uc, s.col_model, 0),
            VCALL_DAMAGE: lambda uc: s.event(uc, 'PlaneDamage', a=s.id_of(s.arg(uc, 2)), f=s.arg(uc, 0, '<f'),
                                             v=at(uc, 3), w=at(uc, 4), b=s.arg(uc, 5), pop=0x18),
            0x4AD3F0: s.calculator,
            0x4AD830: s.damage_event,
            0x4B35A0: lambda uc: s.ret(uc, 1, 4),
            0x4B5AC0: s.damage_response,
            0x4AD960: lambda uc: s.ret(uc, 0, 0),
            0x4AD420: lambda uc: s.ret(uc, 0, 0),
            # CBike::BlowUpCar.
            0x7322F0: lambda uc: s.event(uc, 'ClumpFlag', a=s.arg(uc, 1), pop=0),
            0x6D1C80: lambda uc: s.event(uc, 'KillPeds', pop=0),
            0x6D2330: lambda uc: s.event(uc, 'LawEnforcer', a=s.arg(uc, 0) & 0xFF, pop=4),
            0x43DF20: lambda uc: s.event(uc, 'Darkel', pop=0),
        }
        for address in self.stubs:
            self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=address, end=address)
        self.uc.hook_add(UC_HOOK_BLOCK, self.block)
        self.real = sorted(REAL)
        self.explosion_stub = False
        self.uc.hook_add(UC_HOOK_CODE, self.maybe_explosion, begin=0x736A50, end=0x736A50)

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

    def ret_float(self, uc, value):
        self.write(FLOAT_VALUE, '<f', value)
        uc.reg_write(UC_X86_REG_EIP, FLOAT_THUNK)

    def event(self, uc, kind, a=0, b=0, c=0, f=0.0, g=0.0, v=(0.0, 0.0, 0.0), w=(0.0, 0.0, 0.0), pop=0, value=0):
        self.events.append([kind, a & 0xFFFFFFFF, b & 0xFFFFFFFF, c & 0xFFFFFFFF, f, g, list(v), list(w)])
        if uc is not None:
            self.ret(uc, value, pop)

    def rand(self, uc):
        value = self.case['rands'][self.rand_index]
        self.rand_index += 1
        self.ret(uc, value, 0)

    def ground(self, uc):
        hit, z = self.case['grounds'][self.ground_index]
        self.ground_index += 1
        flag = self.arg(uc, 3)
        self.event(None, 'Ground', v=[self.arg(uc, i, '<f') for i in range(3)])
        if flag:
            self.write(flag, '<B', int(hit))
        self.ret_float(uc, z)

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

    def create_fx(self, uc):
        name, position, matrix = self.arg(uc, 0), self.arg(uc, 1), self.arg(uc, 2)
        created = self.case['fx'][self.fx_index % len(self.case['fx'])]
        self.fx_index += 1
        victim = self.frames.get(matrix, 0)
        self.event(uc, 'Fx', a=FX_NAMES[name], b=victim, c=int(matrix != 0), v=list(self.read(position, '<3f')),
                   pop=0x10, value=self.fx if created else 0)

    def crime(self, uc):
        kind, first, second = self.arg(uc, 0), self.arg(uc, 1), self.arg(uc, 2)
        if kind == 0x11:
            self.event(uc, 'Crime', a=self.id_of(first), pop=0)
        else:
            self.event(uc, 'PedCrime', a=kind, b=self.id_of(first), c=self.id_of(second), pop=0)

    def set_static(self, uc):
        entity = uc.reg_read(UC_X86_REG_ECX)
        flags = self.read(entity + 0x1C, '<I')[0]
        self.write(entity + 0x1C, '<I', flags & ~4 if self.arg(uc, 0) & 0xFF == 0 else flags | 4)
        self.event(uc, 'SetNotStatic', a=self.id_of(entity), pop=4)

    def knock_off(self, uc):
        self.event(uc, 'KnockOff', a=self.id_of(self.arg(uc, 0)), v=list(self.read(self.arg(uc, 2), '<3f')),
                   b=self.arg(uc, 5), pop=0x2C, value=uc.reg_read(UC_X86_REG_ECX))

    def local_direction(self, uc):
        x, y = self.read(self.arg(uc, 0), '<2f')
        self.event(uc, 'LocalDirection', f=x, g=y, pop=4, value=self.case['direction'])

    def rider_damage(self, uc):
        knock = [e for e in self.events if e[0] == 'KnockOff'][-1]
        knock[3] = self.arg(uc, 3)
        self.ret(uc, 0, 0)

    def inflict(self, uc):
        vehicle = uc.reg_read(UC_X86_REG_ECX)
        if self.case['blows']:
            # What a blown-up vehicle shows afterwards: the launch and the cleared bomb.
            z = self.read(vehicle + 0x4C, '<f')[0]
            self.write(vehicle + 0x4C, '<f', f32(z + f32(0.13)))
            self.write(vehicle + 0x4DE, '<H', 0)
        self.event(uc, 'Inflict', a=self.id_of(self.arg(uc, 0)), b=self.arg(uc, 1), f=self.arg(uc, 2, '<f'),
                   v=[self.arg(uc, i, '<f') for i in (3, 4, 5)], pop=0x18)

    def calculator(self, uc):
        self.last_damage = [self.id_of(self.arg(uc, 0)), self.arg(uc, 1, '<f'), self.arg(uc, 2), self.arg(uc, 3)]
        self.ret(uc, uc.reg_read(UC_X86_REG_ECX), 0x14)

    def damage_event(self, uc):
        self.last_direction = self.arg(uc, 4) & 0xFF
        self.ret(uc, uc.reg_read(UC_X86_REG_ECX), 0x1C)

    def damage_response(self, uc):
        creator, damage, weapon, piece = self.last_damage
        self.event(uc, 'PedDamage', a=creator, f=damage, b=self.last_direction, c=weapon | (piece << 8), pop=0xC)

    def maybe_explosion(self, uc, address, size, _):
        if self.explosion_stub:
            self.event(uc, 'Explosion', a=self.id_of(self.arg(uc, 0)), b=self.id_of(self.arg(uc, 1)), c=self.arg(uc, 2),
                       v=[self.arg(uc, i, '<f') for i in (3, 4, 5)], f=self.arg(uc, 8, '<f'),
                       w=[float(self.arg(uc, 6)), float(self.arg(uc, 7) & 0xFF), float(self.arg(uc, 9) & 0xFF)], pop=0)

    def ptr_of(self, index):
        return 0 if index == 0 else self.entities[index - 1]

    def id_of(self, pointer):
        return 0 if pointer == 0 else self.entities.index(pointer) + 1

    def base(self, c):
        self.case, self.top, self.events, self.stray = c, HEAP, [], None
        self.rand_index = self.ground_index = self.fx_index = 0
        self.fx, self.pads, self.col_model = self.alloc(0x100), self.alloc(0x200), self.alloc(0x40)
        self.entities, self.frames = [], {}
        self.write(TIME_STEP, '<f', c['timeStep'])
        self.write(TIME_MS, '<I', c['timeMs'])
        self.write(FRAME, '<I', c['frame'])
        self.write(0xB7CD74, '<B', 0)
        self.write(PLAYER_INFO + 0x140, '<I', 0)
        self.write(PLAYER_INFO + 0x148, '<f', 0.0)
        self.write(0x8CD600, '<H', MI_FENCE)
        self.write(0x8CD604, '<H', MI_FENCE2)
        self.write(0x8CD594, '<H', MI_HYDRANT)
        self.write(0x8CD710, '<H', MI_ATM)
        self.vtable = self.alloc(0x200)
        self.write(self.vtable + 0x10, '<I', VCALL_STATIC)
        self.write(self.vtable + 0xE0, '<I', VCALL_DAMAGE)

    def add_entity(self, e):
        p = self.alloc(0xA20)
        self.entities.append(p)
        index = len(self.entities)
        self.write(p, '<I', self.vtable)
        m = self.alloc(0x48)
        self.write(p + 0x14, '<I', m)
        matrix = e.get('matrix') or [1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0, *e['position']]
        for i, offset in enumerate((0, 0x10, 0x20, 0x30)):
            self.write(m + offset, '<3f', *matrix[3 * i:3 * i + 3])
        if e.get('hasRw', True):
            clump, frame = self.alloc(0x40), self.alloc(0xA0)
            self.write(clump + 4, '<I', frame)
            self.write(p + 0x18, '<I', clump)
            self.frames[frame + 0x10] = index
        self.write(p + 0x36, '<B', e['type'] | (e.get('status', 0) << 3))
        self.write(p + 0x598, '<I', e.get('pedType', 0))
        model = 600 + index
        if e['type'] == 4:
            model = e.get('model', model)
        self.write(p + 0x22, '<h', model)
        info, structure, col = self.alloc(0x100), self.alloc(0x400), self.alloc(0x40)
        self.write(MODEL_INFOS + 4 * model, '<I', info)
        self.write(info + 0x5C, '<I', structure)
        self.write(info + 0x14, '<I', col)
        self.write(structure + 0x54, '<3f', *e.get('engine', [0.0, 0.0, 0.0]))
        self.write(col + 0x24, '<f', e.get('boundRadius', 0.0))
        return p

    def slots_in(self, slots):
        for i, s in enumerate(slots):
            a = SLOTS + 0x7C * i
            self.write(a, '<i3f2fII2f3Bx', s['type'], *s['position'], s['radius'], s['rate'], self.ptr_of(s['creator']),
                       self.ptr_of(s['victim']), s['expire'], s['damage'], s['active'], s['flag'], int(s['sound']))
            self.write(a + 0x2C, '<fI2fi', s['created'], s['particles'], s['visible'], s['groundZ'], s['fuelTimer'])
            self.write(a + 0x40, '<15f', *s['fuelDir'], *s['fuelOffset'], *s['fuelSpeed'])

    def slots_out(self):
        words = []
        for i in range(16):
            a = SLOTS + 0x7C * i
            kind, x, y, z, radius, rate, creator, victim, expire, damage, active, flag, sound = self.read(a, '<i3f2fII2f3Bx')
            created, particles, visible, ground, fuel = self.read(a + 0x2C, '<fI2fi')
            words += [kind & 0xFFFFFFFF, bits(x), bits(y), bits(z), bits(radius), bits(rate), self.id_of(creator),
                      self.id_of(victim), bits(expire), bits(damage), active, flag, sound, bits(created), particles,
                      bits(visible), bits(ground), fuel & 0xFFFFFFFF]
            words += [bits(v) for v in self.read(a + 0x40, '<15f')]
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

    def run_slots(self, c):
        self.base(c)
        for e in c['entities']:
            self.add_entity(e)
        self.slots_in(c['slots'])
        before = self.slots_out()
        if c['kind'] == 'add':
            p = c['params']
            result = self.call(0x736A50, self.ptr_of(p['victim']), self.ptr_of(p['creator']), p['type'],
                               *[bits(x) for x in p['position']], p['lifetime'], int(p['sound']), bits(p['shake']),
                               int(p['invisible'])) & 0xFF
        else:
            self.call(0x737620)
            result = 0
        havoc = self.read(PLAYER_INFO + 0x140, '<I')[0]
        if havoc:
            self.events.insert(0, ['Havoc', havoc, bits(self.read(PLAYER_INFO + 0x148, '<f')[0]), 0, 0.0, 0.0,
                                   [0.0] * 3, [0.0] * 3])
        return before, [result] + self.slots_out()

    def target_in(self, c):
        t = c['target']
        p = self.add_entity({'type': t['type'], 'status': t['status'], 'matrix': t['matrix'], 'pedType': t['pedType'],
                             'model': t['model'], 'boundRadius': t['boundRadius']})
        self.write(p + 0x1C, '<I', t['entityFlags'])
        self.write(p + 0x40, '<I', t['physicalFlags'])
        self.write(p + 0x44, '<12f', *t['moveSpeed'], *t['turnSpeed'], *t['frictionMove'], *t['frictionTurn'])
        self.write(p + 0x8C, '<2f', t['mass'], t['turnMass'])
        self.write(p + 0xA4, '<3f', *t['com'])
        if t['type'] == 2:
            self.write(p + 0x594, '<I', t['subType'])
            if t['hasDriver']:
                driver, intelligence = self.alloc(0x800), self.alloc(0x300)
                self.write(driver + 0x47C, '<I', intelligence)
                self.write(p + 0x460, '<I', driver)
            self.write(p + 0x4DE, '<H', t['bombTimer'])
            self.write(self.col_model, '<6f', *t['boxMin'], *t['boxMax'])
        elif t['type'] == 3:
            self.write(p + 0x46C, '<I', t['pedFlags'])
            self.write(p + 0x47C, '<I', self.alloc(0x300))
            if t['attached']:
                other = self.alloc(0x100)
                self.write(other + 0x36, '<B', 2 | (5 << 3) if t['attachedToWreck'] else 2 | (4 << 3))
                self.write(p + 0xFC, '<I', other)
        else:
            self.write(p + 0x140, '<I', t['objectFlags'])
            info = self.alloc(0x60)
            self.write(info + 0x14, '<f', t['uprootLimit'])
            self.write(info + 0x1F, '<B', int(t['causesExplosion']))
            self.write(p + 0x160, '<I', info)
            self.write(p + 0x154, '<f', 1000.0)
        return p

    def target_out(self, p, kind):
        words = [self.read(p + 0x1C, '<I')[0], self.read(p + 0x40, '<I')[0]]
        words += [bits(x) for x in self.read(p + 0x44, '<12f')]
        words.append(self.read(p + 0x4DE, '<H')[0] if kind == 2 else 0)
        words.append(self.read(p + 0x46C, '<I')[0] if kind == 3 else 0)
        words.append(self.read(p + 0x140, '<I')[0] if kind == 4 else 0)
        return words

    def run_sector(self, c):
        self.base(c)
        for e in c['entities']:
            self.add_entity(e)
        p = self.target_in(c)
        before = self.target_out(p, c['target']['type'])
        node = self.alloc(0x10)
        self.write(node, '<II', p, 0)
        head, point = self.alloc(0x10), self.alloc(0x10)
        self.write(head, '<I', node)
        q = c['params']
        self.write(point, '<3f', *q['point'])
        self.call(0x567750, head, point, bits(q['radius']), bits(q['visible']), self.ptr_of(q['victim']),
                  self.ptr_of(q['creator']), int(q['bomb']), bits(q['damage']))
        return before, self.target_out(p, c['target']['type'])

    def run_bike(self, c):
        self.base(c)
        for e in c['entities']:
            self.add_entity(e)
        b = c['bike']
        p = self.add_entity({'type': 2, 'position': b['position']})
        self.write(p + 0x44, '<3f', *b['moveSpeed'])
        self.write(p + 0x36, '<B', 2 | (b['status'] << 3))
        self.write(p + 0x40, '<I', b['physicalFlags'])
        self.write(p + 0x428, '<I', b['vehicleFlags'])
        self.write(p + 0x4A8, '<B', b['bombAndLights'])
        self.write(p + 0x4C0, '<f', b['health'])
        self.write(p + 0x4DE, '<H', b['bombTimer'])

        def state():
            return ([bits(x) for x in self.read(p + 0x44, '<3f')] +
                    [self.read(p + 0x36, '<B')[0] >> 3, self.read(p + 0x40, '<I')[0], self.read(p + 0x428, '<I')[0],
                     self.read(p + 0x4A8, '<B')[0], bits(self.read(p + 0x4C0, '<f')[0]), self.read(p + 0x4DE, '<H')[0]])
        before = state()
        self.explosion_stub = True
        try:
            self.call(0x6BEA10, self.ptr_of(c['params']['culprit']), int(c['params']['hide']), ecx=p)
        finally:
            self.explosion_stub = False
        return before, state()


def unit(rng):
    while True:
        v = [rng.gauss(0, 1) for _ in range(3)]
        n = math.sqrt(sum(x * x for x in v))
        if n > 1e-3:
            return [x / n for x in v]


def random_matrix(rng, position):
    heading = rng.uniform(-math.pi, math.pi)
    pitch, roll = rng.uniform(-0.4, 0.4), rng.uniform(-0.4, 0.4)
    mode = rng.choice(['level', 'tilt', 'tilt', 'any'])
    if mode == 'level':
        pitch = roll = 0.0
    elif mode == 'any':
        pitch, roll = rng.uniform(-math.pi, math.pi), rng.uniform(-math.pi, math.pi)
    ch, sh, cp, sp, cr, sr = math.cos(heading), math.sin(heading), math.cos(pitch), math.sin(pitch), math.cos(roll), math.sin(roll)
    right = [ch * cr + sh * sp * sr, sh * cr - ch * sp * sr, -cp * sr]
    forward = [-sh * cp, ch * cp, sp]
    up = [ch * sr - sh * sp * cr, sh * sr + ch * sp * cr, cp * cr]
    return [f32(x) for x in right + forward + up + position]


def vec(rng, scale):
    return [f32(rng.uniform(-scale, scale)) for _ in range(3)]


def world_position(rng):
    return [f32(rng.uniform(-2500, 2500)), f32(rng.uniform(-2500, 2500)), f32(rng.uniform(-5, 80))]


def random_entities(rng):
    entities = []
    for kind in (rng.choice([2, 2, 3, 4]), rng.choice([3, 3, 2]), rng.choice([2, 3, 4])):
        entities.append({'type': kind, 'position': world_position(rng), 'hasRw': rng.random() < 0.85,
                         'pedType': rng.choice([0, 0, 1, 4, 6, 7]), 'engine': vec(rng, 2.0)})
    return entities


def random_slot(rng, time_ms, active=None):
    if active is None:
        active = rng.random() < 0.45
    kind = rng.randrange(13)
    return {
        'type': kind, 'position': world_position(rng), 'radius': f32(rng.choice([1.0, 9.0, 10.0, 6.0, rng.uniform(0, 30)])),
        'rate': f32(rng.choice([0.5, 0.5, 0.0])), 'creator': rng.choice([0, 0, 1, 2, 3]), 'victim': rng.choice([0, 0, 1, 2, 3]),
        'expire': f32(time_ms + rng.choice([-400, -1, 0, 1, 30, 700, 3000, 4250])), 'damage': f32(rng.choice([1.0, 1.0, 0.2])),
        'active': (rng.choice([1, 1, 2, 9, 10, 40, 254, 255]) if active else 0), 'flag': rng.choice([0, 1]),
        'sound': rng.random() < 0.8, 'created': f32(time_ms - rng.randrange(0, 3000)),
        'particles': rng.choice([0, 0, 0, time_ms - 5, time_ms, time_ms + 300]),
        'visible': f32(rng.choice([0.0, 300.0, 150.0, 90.0, 600.0])), 'groundZ': f32(rng.choice([0.0, 12.5])),
        'fuelTimer': rng.choice([0, 0, 33, 180, 199, 200, 201, 500, -5]),
        'fuelDir': vec(rng, 1.0) + vec(rng, 1.0) + vec(rng, 1.0),
        'fuelOffset': [f32(rng.choice([0.0, 0.0, rng.uniform(0.5, 2.0), -0.3])) for _ in range(3)],
        'fuelSpeed': [f32(rng.uniform(20, 30)) for _ in range(3)],
    }


def base_case(rng, kind):
    time_ms = rng.choice([rng.randrange(1000, 5_000_000), rng.randrange(1000, 200_000), 0x7FFFFF00, 0x80000400,
                          16_777_300, 40_000_001])
    return {
        'kind': kind, 'entities': random_entities(rng),
        'timeStep': f32(rng.choice([1.0, 1.0, 1.6666666, 1.6666666, 0.5, 2.0, 3.0, 0.83, 2.5])), 'timeMs': time_ms,
        'frame': rng.randrange(0, 100000), 'playerPed': rng.choice([0, 1, 2, 2, 3]), 'coop': rng.random() < 0.1,
        'rands': [rng.randrange(0, 32768) if rng.random() < 0.7 else rng.choice([0, 1, 2, 3, 31, 32, 0x3FFE, 0x3FFF, 0x4000, 32767, 1600, 1639, 64])
                  for _ in range(80)],
        'grounds': [(rng.random() < 0.8, f32(rng.uniform(-20, 90))) for _ in range(8)],
        'water': (rng.random() < 0.4, f32(rng.uniform(-10, 60))), 'line': (rng.random() < 0.7, f32(rng.uniform(-20, 90))),
        'fx': [rng.random() < 0.85 for _ in range(4)], 'glass': rng.random() < 0.2, 'direction': rng.randrange(4),
        'blows': rng.random() < 0.3,
    }


def slots_case(rng, kind):
    c = base_case(rng, kind)
    full = kind == 'add' and rng.random() < 0.05
    c['slots'] = [random_slot(rng, c['timeMs'], True if full else None) for _ in range(16)]
    if kind == 'add':
        position = world_position(rng)
        if rng.random() < 0.5:
            # Near the grounds the stubs answer with, so the fires' height test goes both ways.
            position[2] = f32(c['grounds'][rng.randrange(8)][1] + rng.uniform(-14, 14))
        c['params'] = {'victim': rng.choice([0, 0, 1, 2, 3]), 'creator': rng.choice([0, 1, 2, 3, 3]), 'type': rng.randrange(13),
                       'position': position, 'lifetime': rng.choice([0, 0, 0, 500, 2000]), 'sound': rng.random() < 0.8,
                       'shake': f32(rng.choice([-1.0, -1.0, 0.3, 0.0, 1.5])), 'invisible': rng.random() < 0.2}
    else:
        c['params'] = {}
    return c


def sector_case(rng):
    c = base_case(rng, 'sector')
    kind = rng.choice([2, 2, 2, 3, 3, 4, 4])
    point = world_position(rng)
    radius = f32(rng.choice([9.0, 10.0, 3.0, 25.0, 6.0, rng.uniform(1, 30)]))
    reach = rng.choice([0.0, 0.004, 0.3, 0.6, 0.9, 0.99, 1.0, 1.05, rng.random(), rng.random()]) * radius
    offset = unit(rng)
    position = [f32(point[i] + offset[i] * reach) for i in range(3)]
    mass = f32({2: rng.choice([1600.0, 800.0, 3500.0, 100.0, 5500.0, 3000.0]), 3: rng.choice([70.0, 70.0, 50.0, 90.0]),
                4: rng.choice([5.0, 50.0, 200.0, 1000.0, 99999.0])}[kind])
    entity_flags = 1
    r = rng.random()
    if kind == 4:
        entity_flags = rng.choice([1, 5, 5, 5, 0x40001, 0x40005, 4, 0])
    elif r < 0.12:
        entity_flags = rng.choice([5, 4, 0x40001, 0, 0x40005])
    physical = rng.choice([2, 2, 2, 2, 6, 0x800002, 0x12, 0x22, 0x42, 0x82, 0x86])
    if kind == 3:
        physical = rng.choice([0x1A, 0x1A, 0x1A, 0x80001A, 0x0A])
    speed = rng.choice([0.0, 0.02, 0.2, 1.0])
    t = {
        'type': kind, 'status': rng.choice([0, 3, 4, 2, 5]), 'matrix': random_matrix(rng, position), 'pedType': rng.choice([0, 4, 6, 7]),
        'model': rng.choice([1300, 1300, 1300, MI_FENCE, MI_FENCE2, MI_HYDRANT, 1230]), 'boundRadius': f32(rng.uniform(0.2, 3.0)),
        'entityFlags': entity_flags, 'physicalFlags': physical,
        'moveSpeed': vec(rng, speed), 'turnSpeed': vec(rng, 0.1 * (speed > 0)),
        'frictionMove': vec(rng, 0.01) if rng.random() < 0.3 else [0.0] * 3,
        'frictionTurn': vec(rng, 0.005) if rng.random() < 0.3 else [0.0] * 3,
        'mass': mass, 'turnMass': f32(mass * rng.uniform(0.5, 3.0)), 'com': [0.0, f32(rng.uniform(-0.3, 0.3)), f32(rng.uniform(-0.3, 0.1))],
        'subType': rng.choice([0, 0, 0, 0, 9, 10, 10, 4, 3]), 'hasDriver': rng.random() < 0.6,
        'bombTimer': rng.choice([0, 0, 0, 5, 9, 10, 16, 17, 40, 2000, 65535]),
        'boxMin': [f32(-rng.uniform(0.7, 1.4)), f32(-rng.uniform(1.8, 3.2)), f32(-rng.uniform(0.4, 0.9))],
        'boxMax': [f32(rng.uniform(0.7, 1.4)), f32(rng.uniform(1.8, 3.2)), f32(rng.uniform(0.5, 1.2))],
        'pedFlags': rng.choice([1, 1, 1, 0, 0x101, 0x100, 0x80001]), 'attached': rng.random() < 0.15,
        'attachedToWreck': rng.random() < 0.5, 'objectFlags': rng.choice([0, 0, 0x40, 0x1000, 0x1040]),
        'uprootLimit': f32(rng.choice([0.0, 20.0, 149.0, 150.0, 151.0, 400.0])), 'causesExplosion': rng.random() < 0.3,
    }
    c['target'] = t
    c['params'] = {'point': point, 'radius': radius, 'visible': f32(rng.choice([300.0, 300.0, 150.0, 90.0, 600.0, 200.0, 0.0])),
                   'victim': rng.choice([0, 0, 1, 4, 4]), 'creator': rng.choice([0, 1, 2, 3, 3]), 'bomb': rng.random() < 0.5,
                   'damage': f32(rng.choice([1.0, 1.0, 0.2]))}
    return c


def bike_case(rng):
    c = base_case(rng, 'bike')
    c['bike'] = {'position': world_position(rng), 'moveSpeed': vec(rng, 0.5), 'status': rng.choice([0, 3, 4, 5]),
                 'physicalFlags': rng.choice([2, 0x20000002, 0x102]), 'vehicleFlags': rng.choice([0x2000D0, 0x2000B0, 0x0000D0, 0x200000, 0x2040FF]),
                 'bombAndLights': rng.choice([0, 0x1F, 0x08, 0xE5]), 'health': f32(rng.choice([1000.0, 240.0, 0.0])),
                 'bombTimer': rng.choice([0, 500])}
    c['params'] = {'culprit': rng.choice([0, 1, 2, 3]), 'hide': rng.random() < 0.3}
    return c


def hex_words(values):
    return [f'{x & 0xFFFFFFFF:x}' for x in values]


def entity_words(c):
    words = []
    for e in c['entities']:
        words += [e['type'], *[bits(x) for x in e['position']], int(e['hasRw']), e['pedType'], *[bits(x) for x in e['engine']]]
    return words


def world_words(c):
    words = [bits(c['timeStep']), c['timeMs'], c['frame'], c['playerPed'], int(c['coop']), int(c['water'][0]),
             bits(c['water'][1]), int(c['line'][0]), bits(c['line'][1]), int(c['glass']), c['direction'], int(c['blows'])]
    for hit, z in c['grounds']:
        words += [int(hit), bits(z)]
    words += [int(x) for x in c['fx']]
    return words


def slot_words(slots):
    words = []
    for s in slots:
        words += [s['type'], *[bits(x) for x in s['position']], bits(s['radius']), bits(s['rate']), s['creator'], s['victim'],
                  bits(s['expire']), bits(s['damage']), s['active'], s['flag'], int(s['sound']), bits(s['created']),
                  s['particles'], bits(s['visible']), bits(s['groundZ']), s['fuelTimer']]
        words += [bits(x) for x in s['fuelDir'] + s['fuelOffset'] + s['fuelSpeed']]
    return words


def target_words(t):
    return [t['type'], t['status'], *[bits(x) for x in t['matrix']], t['pedType'], t['model'], bits(t['boundRadius']),
            t['entityFlags'], t['physicalFlags'],
            *[bits(x) for x in t['moveSpeed'] + t['turnSpeed'] + t['frictionMove'] + t['frictionTurn']],
            bits(t['mass']), bits(t['turnMass']), *[bits(x) for x in t['com']], t['subType'], int(t['hasDriver']),
            t['bombTimer'], *[bits(x) for x in t['boxMin'] + t['boxMax']], t['pedFlags'], int(t['attached']),
            int(t['attachedToWreck']), t['objectFlags'], bits(t['uprootLimit']), int(t['causesExplosion'])]


def params_words(c):
    p = c['params']
    if c['kind'] == 'add':
        return [p['victim'], p['creator'], p['type'], *[bits(x) for x in p['position']], p['lifetime'], int(p['sound']),
                bits(p['shake']), int(p['invisible'])]
    if c['kind'] == 'sector':
        return [*[bits(x) for x in p['point']], bits(p['radius']), bits(p['visible']), p['victim'], p['creator'],
                int(p['bomb']), bits(p['damage'])]
    if c['kind'] == 'bike':
        b = c['bike']
        return [p['culprit'], int(p['hide']), *[bits(x) for x in b['position']]]
    return []


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--seed', type=int, default=20261115)
    parser.add_argument('--cases', type=int, default=8000)
    args = parser.parse_args()
    oracle = Oracle(args.exe)
    rng = random.Random(args.seed)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    plan = [('add', 0.33), ('update', 0.25), ('sector', 0.40), ('bike', 0.02)]
    counts = {}
    with args.fixture.open('w', newline='\n') as out:
        out.write(f'# explosion oracle: exe sha256 {EXE_HASH}, unicorn {UNICORN_VERSION}, seed {args.seed}\n')
        for kind, share in plan:
            for _ in range(max(1, int(args.cases * share))):
                try:
                    if kind in ('add', 'update'):
                        c = slots_case(rng, kind)
                        before, after = oracle.run_slots(c)
                        state = slot_words(c['slots'])
                    elif kind == 'sector':
                        c = sector_case(rng)
                        before, after = oracle.run_sector(c)
                        state = target_words(c['target'])
                    else:
                        c = bike_case(rng)
                        before, after = oracle.run_bike(c)
                        state = before
                except Stop as stop:
                    raise SystemExit(f'{kind}: {stop}')
                counts[kind] = counts.get(kind, 0) + 1
                fields = ['case', kind, 'p', *hex_words(params_words(c)), 'w', *hex_words(world_words(c)),
                          'ent', *hex_words(entity_words(c)), 'r', *[str(r) for r in c['rands']],
                          'in', *hex_words(state), 'out', *hex_words(after),
                          'used', str(oracle.rand_index), 'ev', str(len(oracle.events))]
                for name, a, b, cc, f, g, v, w in oracle.events:
                    fields += [str(KINDS.index(name)), f'{a:x}', f'{b:x}', f'{cc:x}', f'{bits(f):x}', f'{bits(g):x}',
                               *[f'{bits(x):x}' for x in v], *[f'{bits(x):x}' for x in w]]
                out.write(' '.join(fields) + '\n')
    print('explosion oracle: ' + ', '.join(f'{k} {n}' for k, n in counts.items()) + f' -> {args.fixture}')


if __name__ == '__main__':
    main()
