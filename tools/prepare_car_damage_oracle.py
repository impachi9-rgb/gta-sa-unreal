"""Run the 1.0 US car damage code in Unicorn and write a fixture for tests/car_damage_behavior.cpp.

Original code: CDamageManager (0x6C2040..0x6C2710), CDoor (0x6F4040..0x6F4830), CBouncingPanel::SetPanel,
CAutomobile::VehicleDamage (0x6A7650), SetBumperDamage / SetPanelDamage / SetDoorDamage (0x6B1350..),
ProcessSwingingDoor (0x6A9D70), RemoveBonnetInPedCollision (0x6AA200), ProcessCarOnFireAndExplode (0x6A7090),
CVehicle::ProcessDelayedExplosion (0x6D1340), CAutomobile::BlowUpCar (0x6B3780), CHeli::BlowUpCar (0x6C6D30),
CPlane::BlowUpCar (0x6CCCF0), CPlane::VehicleDamage (0x6CC4B0), CHeli::Fix (0x6C4530), CPlane::Fix (0x6CABB0), CAutomobile::IsInAir (0x6A6140),
CBouncingPanel::ProcessPanel (0x6F49A0), CAutomobile::SpawnFlyingComponent (0x6A8580) with CPhysical::ApplyMoveForce,
CGeneral::GetRandomNumberInRange (0x407180, 0x41BD90), CPhysical::GetSpeed, the
CMatrix / CVector helpers and the CRT (ftol, pow). The vehicle is a zeroed CAutomobile block with the fields
that code reads; frames are RwFrame blocks. Everything the code hands to other systems (particles, flying
components, audio, events, explosions, the fire, the player's statistics) is a Python stub that records the
call. A basic block outside the reviewed ranges stops the run, so no other game code executes silently.
Only generated data is written; no executable bytes are stored. Needs unicorn and capstone.

Usage: python tools/prepare_car_damage_oracle.py <gta_sa.exe> <fixture.txt> [--seed N] [--cases N]
"""
import argparse
import hashlib
import math
from pathlib import Path
import random
import struct

from exe_disasm import Image
from unicorn import (Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE, UC_HOOK_BLOCK, UC_HOOK_MEM_WRITE,
                     __version__ as UNICORN_VERSION)
from unicorn.x86_const import (UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_FPCW,
                               UC_X86_REG_MXCSR)

EXE_HASH = '237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059'
RETURN = 0x3000000
FLOAT_THUNK, FLOAT_VALUE = RETURN + 0x2000, RETURN + 0x2100
SET_IS_STATIC, SET_MODEL_NO_CREATE = RETURN + 0x2400, RETURN + 0x2410  # the flying object's vtable +0x10, +0x18
TEMP_OBJECTS = 0xBB4A70    # CObject::nNoTempObjects (u16)
CAMERA_MATRIX, CAMERA_PLACEMENT = 0xB6F03C, 0xB6F02C
STACK = 0x20F0000
HEAP = 0x5000000
PLAYER_INFO = 0xB7CD98
MODEL_INFOS = 0xA9B0C8
SSE2_AVAILABLE = 0xC9C400  # __sse2_available: CRT pow takes its SSE2 path, as in the game
TIME_STEP, TIME_MS, FRAME_COUNTER = 0xB7CB5C, 0xB7CB84, 0xB7CB4C
FX_FIRE_SYSTEM = 0xA9AE20  # g_fxMan's fire particle system: the aircraft fire adds particles to it
BLOW_UP = {3: 0x6C6D30, 4: 0x6CCCF0}  # the vtable's BlowUpCar by m_nVehicleSubType (else 0x6B3780)
NODES = [5, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24]
THIS = 9  # the vehicle's own id among the entities (1..3 are the others, 0 is null)

# Code that runs as in the game.
REAL = [
    (0x401000, 0x40A000),    # jump thunks of this image
    (0x40FDB0, 0x40FEC0),    # DotProduct, CVector operators
    (0x4082C0, 0x408300),    # CVector::Magnitude
    (0x41BD90, 0x41BDC0),    # CGeneral::GetRandomNumberInRange(float, float)
    (0x542CE0, 0x542DD0),    # CPhysical::GetSpeed
    (0x59AC00, 0x59CA00),    # CMatrix, CVector
    (0x6A6DC0, 0x6A6DC1),
    (0x407180, 0x4071B0),    # CGeneral::GetRandomNumberInRange(int, int)
    (0x6A6140, 0x6A61D3),    # CAutomobile::IsInAir
    (0x6C4530, 0x6C4547),    # CHeli::Fix
    (0x6C6D30, 0x6C7050),    # CHeli::BlowUpCar
    (0x6CABB0, 0x6CAC08),    # CPlane::Fix
    (0x6CCCF0, 0x6CD090),    # CPlane::BlowUpCar
    (0x6CC4B0, 0x6CCA50),    # CPlane::VehicleDamage
    (0x6A7090, 0x6A84F8),    # ProcessCarOnFireAndExplode, VehicleDamage
    (0x6A9D70, 0x6AA290),    # ProcessSwingingDoor, RemoveBonnetInPedCollision
    (0x6B1350, 0x6B1880),    # SetBumperDamage, SetPanelDamage, SetDoorDamage
    (0x6B3780, 0x6B3BB0),    # BlowUpCar
    (0x6C2040, 0x6C2740),    # CDamageManager
    (0x6D1340, 0x6D13A0),    # ProcessDelayedExplosion
    (0x6D1E60, 0x6D1E7A),    # CanDoorsBeDamaged
    (0x6F4040, 0x6F49A0),    # CDoor, CBouncingPanel::ResetPanel / SetPanel
    (0x6F49A0, 0x6F4EA0),    # CBouncingPanel::ProcessPanel
    (0x6A8580, 0x6A8BE4),    # CAutomobile::SpawnFlyingComponent
    (0x5429F0, 0x542A50),    # CPhysical::ApplyMoveForce
    (0x46AE00, 0x46AE21),    # CMatrix position += CVector
    (0x5A2CB0, 0x5A2CEB),    # CPhysical::SetCentreOfMass (through the thunk at 0x404CAC)
    (0x7F0000, 0x7F3000),    # RwMatrix / RwFrame updates
    (0x821000, 0x82C000),    # CRT
    (RETURN, RETURN + 0x3000),
]

KINDS = ['KnockOffRider', 'WantedLevel', 'PadShake', 'CollidingParticles', 'ComponentVisibility', 'FlyingComponent',
         'Audio', 'AudioEntity', 'FrameDontCull', 'WindscreenShatter', 'CollisionEvent', 'DriverSay', 'PassengerSay',
         'InterestingEvent', 'PlayerHavoc', 'NewsHeliOff', 'ClumpNoExtraPasses', 'WheelHidden', 'CamShake',
         'KillPedsInVehicle', 'KillPedsGettingIn', 'AmbulanceOffDuty', 'FireTruckOffDuty', 'LawEnforcerState',
         'StartFire', 'DarkelRegister', 'Explosion', 'FireFxCreate', 'FireFxVelocity', 'FireFxKill',
         'AllComponentsIntact', 'OccupantHidden', 'FireParticle', 'SmokeFxCreate', 'SmokeFxVelocity', 'SmokeFxKill']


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
        self.uc.mem_write(RETURN, b'\xC3')
        self.uc.mem_write(FLOAT_THUNK, bytes([0xD9, 0x05]) + struct.pack('<I', FLOAT_VALUE) + bytes([0xC3]))
        s = self
        self.stubs = {
            0x56E210: lambda uc: s.ret(uc, s.ptr_of(s.case['playerPed']), 0),
            0x56E0D0: lambda uc: s.ret(uc, s.ptr_of(s.case['playerVehicle']), 0),
            0x5591E0: lambda uc: s.ret_float(uc, s.case['progress']),
            0x821B1E: s.rand,
            0x6B5A10: lambda uc: s.event(uc, 'KnockOffRider', pop=0),
            0x609F30: lambda uc: s.event(uc, 'WantedLevel', a=s.arg(uc, 0), pop=4),
            0x53FB70: lambda uc: s.ret(uc, s.scratch, 0),
            0x53F920: lambda uc: s.event(uc, 'PadShake', a=s.arg(uc, 0) & 0xFFFF, b=s.arg(uc, 1) & 0xFF, pop=0xC),
            0x571B70: lambda uc: s.ret(uc, 0, 4),
            0x6A6DC0: s.particles,
            0x6D1280: lambda uc: s.ret(uc, int(s.case['canBeDamaged']), 0xC),
            0x6A0620: lambda uc: s.ret(uc, uc.reg_read(UC_X86_REG_ECX), 0xC),
            0x4AB420: s.event_add,
            0x6D5490: lambda uc: s.ret(uc, 0, 4),
            0x4B1990: lambda uc: s.ret(uc, 0, 0),
            0x4F4F00: lambda uc: s.ret(uc, s.case['audioType'], 0),
            0x5EFFE0: s.say,
            0x6D2A10: lambda uc: s.ret(uc, s.passenger if s.case['hasPassenger'] else 0, 0),
            0x602590: lambda uc: s.event(uc, 'InterestingEvent', a=s.arg(uc, 0), pop=8),
            0x4F6420: lambda uc: s.event(uc, 'Audio', a=s.arg(uc, 0), pop=8),
            0x4F7580: lambda uc: s.event(uc, 'AudioEntity', a=s.arg(uc, 0), pop=8),
            0x6D2700: lambda uc: s.event(uc, 'ComponentVisibility', a=s.node_of(s.arg(uc, 0)), b=s.arg(uc, 1), pop=8),
            0x6A8580: s.spawn,
            0x71C2B0: lambda uc: s.event(uc, 'WindscreenShatter', pop=0),
            0x7F1200: s.for_all_objects,
            0x55C180: lambda uc: s.event(uc, 'PlayerHavoc', f=s.arg(uc, 1, '<f'), pop=0),
            0x7322F0: s.clump_flag,
            0x50A9F0: lambda uc: s.event(uc, 'CamShake', f=s.arg(uc, 0, '<f'),
                                         v=[s.arg(uc, i, '<f') for i in (1, 2, 3)], pop=0x10),
            0x6D1C80: lambda uc: s.event(uc, 'KillPedsInVehicle', pop=0),
            0x6D82F0: lambda uc: s.event(uc, 'KillPedsGettingIn', pop=0),
            0x6D2330: s.law_enforcer,
            0x53A050: lambda uc: s.event(uc, 'StartFire', a=s.id_of(s.arg(uc, 1)), pop=0x18),
            0x43DF20: lambda uc: s.event(uc, 'DarkelRegister', pop=0),
            0x736A50: lambda uc: s.event(uc, 'Explosion', a=s.id_of(s.arg(uc, 1)), b=s.arg(uc, 2),
                                         f=float(s.arg(uc, 9) & 0xFF),
                                         v=[s.arg(uc, i, '<f') for i in (3, 4, 5)], pop=0),
            0x535300: lambda uc: s.ret(uc, s.col_model, 0),
            0x4A9BE0: s.create_fx,
            0x46A2D0: lambda uc: s.ret(uc, s.scratch, 0),
            0x4AA910: lambda uc: s.ret(uc, 0, 4),
            0x4AB290: s.particle_mult,
            0x4AA440: lambda uc: s.event(uc, 'FireParticle', f=s.read(s.arg(uc, 3) + 0xC, '<f')[0],
                                         v=list(s.read(s.arg(uc, 0), '<3f')), w=list(s.read(s.arg(uc, 1), '<3f')),
                                         pop=0x20),
            0x4AA2F0: lambda uc: s.ret(uc, 0, 0),
            0x4B10C0: lambda uc: s.ret(uc, uc.reg_read(UC_X86_REG_ECX), 4),
            0x4ABA50: lambda uc: s.ret(uc, s.scratch, 0),
            0x4B1170: lambda uc: s.ret(uc, 0, 0),
            0x4AA730: lambda uc: s.event(uc, 'SmokeFxVelocity' if uc.reg_read(UC_X86_REG_ECX) == s.smoke
                                         else 'FireFxVelocity', v=list(s.read(s.arg(uc, 0), '<3f')), pop=4),
            0x4AA3F0: lambda uc: s.event(uc, 'SmokeFxKill' if uc.reg_read(UC_X86_REG_ECX) == s.smoke
                                         else 'FireFxKill', pop=0),
            0x542A50: s.turn_force,
            # SpawnFlyingComponent's CObject: the pool, the constructor, the RenderWare clone and
            # CWorld::Add are stubs; its arithmetic and ApplyMoveForce run as in the game.
            0x5A1EE0: lambda uc: s.ret(uc, s.flying_object, 0),
            0x5A1D10: s.object_ctor,
            SET_IS_STATIC: s.set_is_static,
            SET_MODEL_NO_CREATE: s.set_model,
            0x7F0990: lambda uc: s.ret(uc, s.ltm, 0),
            0x59F330: lambda uc: s.ret(uc, 0, 4),
            0x7F0410: lambda uc: s.ret(uc, s.new_frame, 0),
            0x749E60: lambda uc: s.ret(uc, s.scratch + 0x200, 0),
            0x74BF20: lambda uc: s.ret(uc, 0, 0),
            0x7328A0: lambda uc: s.ret(uc, 0, 0),
            0x533ED0: s.attach_rw,
            0x59F350: lambda uc: s.ret(uc, 0, 8),
            0x536BC0: lambda uc: s.ret(uc, int(s.case.get('visible', True)), 0),
            0x4185C0: lambda uc: s.ret(uc, int(s.case.get('overlap', False)), 0),
            0x563220: lambda uc: s.ret(uc, 0, 0),
        }
        for address in self.stubs:
            self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=address, end=address)
        self.uc.hook_add(UC_HOOK_BLOCK, self.block)
        self.uc.hook_add(UC_HOOK_MEM_WRITE, self.occupant_write, begin=HEAP, end=HEAP + 0x100000)
        self.occupant_flags = {}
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

    def ret_float(self, uc, value):
        self.write(FLOAT_VALUE, '<f', value)
        uc.reg_write(UC_X86_REG_EIP, FLOAT_THUNK)

    def event(self, uc, kind, a=0, b=0, f=0.0, v=(0.0, 0.0, 0.0), w=(0.0, 0.0, 0.0), pop=0, value=0):
        self.events.append([kind, a & 0xFFFFFFFF, b & 0xFFFFFFFF, f, list(v), list(w)])
        self.ret(uc, value, pop)

    def rand(self, uc):
        value = self.case['rands'][self.rand_index]
        self.rand_index += 1
        self.ret(uc, value, 0)

    def particles(self, uc):
        coords = list(self.read(self.arg(uc, 0), '<3f'))
        self.event(uc, 'CollidingParticles', a=self.arg(uc, 2), f=self.arg(uc, 1, '<f'), v=coords, pop=0xC)

    def create_fx(self, uc):
        name = self.arg(uc, 0)
        if name == 0x85AA80:  # "fire_med": CPlane's smoke at the hit node
            self.event(uc, 'SmokeFxCreate', v=list(self.read(self.arg(uc, 1), '<3f')), pop=0x10, value=self.smoke)
        else:                 # "fire_car" or "fire_large"
            self.event(uc, 'FireFxCreate', a=1 if name == 0x85AA68 else 2, pop=0x10, value=self.fx)

    def particle_mult(self, uc):
        # FxPrtMult_c(r, g, b, a, size, angle, life): the seven floats in order.
        self.write(uc.reg_read(UC_X86_REG_ECX), '<7I', *[self.arg(uc, i) for i in range(7)])
        self.ret(uc, uc.reg_read(UC_X86_REG_ECX), 0x1C)

    def occupant_write(self, uc, access, address, size, value, _):
        # CPlane::BlowUpCar sets bDontRender (+0x474 bit 1) on the driver and passengers.
        seat = self.occupant_flags.get(address)
        if seat is not None and value & 2:
            self.events.append(['OccupantHidden', seat, 0, 0.0, [0.0] * 3, [0.0] * 3])

    def event_add(self, uc):
        group = uc.reg_read(UC_X86_REG_ECX)
        if group == self.scratch:  # the global group: the fire event
            self.ret(uc, 0, 8)
            return
        self.event(uc, 'CollisionEvent', a=int(group - 0x68 == self.driver_intelligence), pop=8)

    def say(self, uc):
        ped = uc.reg_read(UC_X86_REG_ECX)
        if ped == self.passenger:
            self.event(uc, 'PassengerSay', a=self.arg(uc, 0), b=self.arg(uc, 1), pop=0x18)
        else:
            # CPed::Say(context, offset, volume, ...): 0x6A823E pushes the volume 0.66.
            self.event(uc, 'DriverSay', a=self.arg(uc, 0), b=self.arg(uc, 1), f=self.arg(uc, 2, '<f'), pop=0x18)

    def spawn(self, uc):
        if self.case['kind'] == 'spawn':
            return  # the function under test runs
        self.event(uc, 'FlyingComponent', a=self.arg(uc, 0), b=self.arg(uc, 1), pop=8,
                   value=self.flying if self.case['spawns'] else 0)

    def turn_force(self, uc):
        # The blown bonnet's launch: its speed was written just before, the force is the first vector.
        flying = [e for e in self.events if e[0] == 'FlyingComponent'][-1]
        flying[4] = list(self.read(self.flying + 0x44, '<3f'))
        flying[5] = [self.arg(uc, i, '<f') for i in (0, 1, 2)]
        self.ret(uc, 0, 0x18)

    def object_ctor(self, uc):
        # CObject::CObject as the port assumes it (CPhysical's defaults, CObject::Init for model -1):
        # bUsesCollision | bIsStatic, bApplyGravity, bCanBeAttachedToMagnet, mass 1.
        o = uc.reg_read(UC_X86_REG_ECX)
        self.write(o, '<I', self.object_vtable)
        self.write(o + 0x14, '<I', self.object_matrix)
        self.write(o + 0x1C, '<I', 5)
        self.write(o + 0x40, '<I', 2)
        self.write(o + 0x8C, '<2f', 1.0, 1.0)
        self.write(o + 0x140, '<I', 0x40000)
        self.ret(uc, o, 0)

    def set_is_static(self, uc):
        self.is_static_arg = self.arg(uc, 0) & 0xFF
        self.ret(uc, 0, 4)

    def set_model(self, uc):
        self.write(uc.reg_read(UC_X86_REG_ECX) + 0x22, '<h', self.arg(uc, 0))
        self.ret(uc, 0, 4)

    def attach_rw(self, uc):
        # CEntity::AttachToRwObject(atomic, true): the entity's matrix from the new frame's.
        o = uc.reg_read(UC_X86_REG_ECX)
        m = self.read(o + 0x14, '<I')[0]
        for offset in (0, 0x10, 0x20, 0x30):
            self.write(m + offset, '<3f', *self.read(self.new_frame + 0x10 + offset, '<3f'))
        self.ret(uc, 0, 8)

    def flying_result(self, returned):
        o = self.flying_object
        if returned == 0:
            return [0, self.read(TEMP_OBJECTS, '<H')[0]]
        m = self.read(o + 0x14, '<I')[0]
        words = [1, self.read(o + 0x22, '<h')[0] & 0xFFFF]
        words += [bits(x) for off in (0, 0x10, 0x20, 0x30) for x in self.read(m + off, '<3f')]
        words += [bits(x) for x in self.read(o + 0xA4, '<3f')]
        words.append(self.read(o + 0x1C, '<I')[0] | 4)  # bIsStatic is SetIsStatic's (a stub here)
        words += [bits(x) for x in self.read(o + 0x8C, '<2f')]
        words += [bits(x) for x in self.read(o + 0x98, '<3f')]
        words.append(self.read(o + 0x13C, '<B')[0])
        words.append(self.read(o + 0x140, '<I')[0])
        words.append(self.read(o + 0x150, '<I')[0])
        words += [bits(x) for x in self.read(o + 0x44, '<6f')]
        words.append(int(self.read(o + 0x128, '<I')[0] == self.vehicle))
        words.append(self.read(o + 0x40, '<I')[0])
        words.append(self.read(TEMP_OBJECTS, '<H')[0])
        words.append(self.is_static_arg)
        return words

    def for_all_objects(self, uc):
        frame, callback, data = self.arg(uc, 0), self.arg(uc, 1), self.arg(uc, 2)
        if callback == 0x6A0750 and self.case['kind'] == 'spawn':  # GetCurrentAtomicObjectCB in SpawnFlyingComponent
            if frame and self.case.get('hasAtomic', True):
                self.write(data, '<I', self.scratch + 0x100)
            self.ret(uc, frame, 0)
        elif callback == 0x4C7B90:
            self.event(uc, 'FrameDontCull', a=self.node_of(frame), b=data, pop=0)
        elif frame:
            self.write(data, '<I', self.scratch)   # GetCurrentAtomicObjectCB finds an atomic
            self.event(uc, 'WheelHidden', a=self.node_of(frame), pop=0)
        else:
            self.ret(uc, 0, 0)

    def clump_flag(self, uc):
        if self.read(0xB7CB8C, '<B')[0] == 0:
            self.events.append(['NewsHeliOff', 0, 0, 0.0, [0.0] * 3, [0.0] * 3])
            self.write(0xB7CB8C, '<B', 1)
        self.event(uc, 'ClumpNoExtraPasses', a=self.arg(uc, 1), pop=0)

    def law_enforcer(self, uc):
        for address, kind in ((0x9690A8, 'AmbulanceOffDuty'), (0x9690AC, 'FireTruckOffDuty')):
            if self.read(address, '<i')[0] != 100:
                self.events.append([kind, 0, 0, 0.0, [0.0] * 3, [0.0] * 3])
                self.write(address, '<i', 100)
        self.event(uc, 'LawEnforcerState', pop=4)

    def ptr_of(self, index):
        return 0 if index == 0 else self.vehicle if index == THIS else self.entities[index - 1]

    def id_of(self, pointer):
        if pointer == 0:
            return 0
        if pointer == self.vehicle:
            return THIS
        return self.entities.index(pointer) + 1

    def node_of(self, frame):
        return self.frames.get(frame, 0xFF)

    # The state in the order tests/car_damage_behavior.cpp reads and writes it.
    def setup(self, c):
        self.write(SSE2_AVAILABLE, '<I', 1)
        self.case, self.top, self.events, self.rand_index, self.stray = c, HEAP, [], 0, None
        self.scratch = self.alloc(0x400)
        v = self.vehicle = self.alloc(0xA00)
        vtable = self.alloc(0x200)
        self.write(vtable + 0xA4, '<I', BLOW_UP.get(c['damage']['subType'], 0x6B3780))
        self.write(v, '<I', vtable)
        matrix = self.alloc(0x48)
        self.write(v + 0x14, '<I', matrix)
        clump, clump_frame = self.alloc(0x40), self.alloc(0xA0)
        self.write(clump + 4, '<I', clump_frame)
        self.write(v + 0x18, '<I', clump)
        handling = self.alloc(0x100)
        self.write(v + 0x384, '<I', handling)
        model_info, structure = self.alloc(0x100), self.alloc(0x400)
        self.write(model_info + 0x5C, '<I', structure)
        self.col_model = self.alloc(0x40)
        self.fx, self.flying, self.passenger = self.alloc(0x100), self.alloc(0x200), self.alloc(0x100)
        self.smoke = self.alloc(0x100)
        self.flying_object, self.object_vtable, self.object_matrix = self.alloc(0x200), self.alloc(0x40), self.alloc(0x48)
        self.write(self.object_vtable + 0x10, '<I', SET_IS_STATIC)
        self.write(self.object_vtable + 0x18, '<I', SET_MODEL_NO_CREATE)
        self.ltm, self.new_frame = self.alloc(0x40), self.alloc(0xA0)
        self.is_static_arg = 0xFFFFFFFF
        self.write(0xB7449C, '<I', self.scratch + 0x300)  # CPools::ms_pObjectPool, its bDealWithNoMemory
        ltm = c.get('ltm', [1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0])
        for i, offset in enumerate((0, 0x10, 0x20, 0x30)):
            self.write(self.ltm + offset, '<3f', *ltm[3 * i:3 * i + 3])
        self.write(TEMP_OBJECTS, '<H', c.get('tempObjects', 0))
        self.write(CAMERA_MATRIX, '<I', 0)
        self.write(CAMERA_PLACEMENT, '<3f', *c.get('camera', [0.0, 0.0, 0.0]))
        self.driver, self.driver_intelligence = self.alloc(0x800), self.alloc(0x300)
        self.write(self.driver + 0x47C, '<I', self.driver_intelligence)
        self.occupant_flags = {self.driver + 0x474: 0}
        for seat in range(8):
            if c['damage']['passengers'] & (1 << seat):
                ped = self.alloc(0x800)
                self.occupant_flags[ped + 0x474] = seat + 1
                self.write(v + 0x464 + 4 * seat, '<I', ped)
        self.entities, self.frames = [], {}
        for e in c['entities']:
            p = self.alloc(0x800)
            m = self.alloc(0x48)
            self.write(p + 0x14, '<I', m)
            self.write(m + 0x10, '<3f', *e['forward'])
            self.write(p + 0x22, '<h', e['model'])
            self.write(p + 0x36, '<B', e['type'] | (e['status'] << 3))
            self.write(p + 0x44, '<3f', *e['moveSpeed'])
            self.write(p + 0x8C, '<f', e['mass'])
            if e['hasDriver']:
                d, i = self.alloc(0x800), self.alloc(0x300)
                self.write(d + 0x47C, '<I', i)
                self.write(p + 0x460, '<I', d)
            self.write(p + 0x4A4, '<B', e['createdBy'])
            self.write(p + 0x46C, '<B', int(e['standing']))
            self.write(p + 0x4DC, '<f', e['animShiftY'])
            self.entities.append(p)
        car, d = c['car'], c['damage']
        self.write(matrix, '<3f', *car['matrix'][0:3])
        self.write(matrix + 0x10, '<3f', *car['matrix'][3:6])
        self.write(matrix + 0x20, '<3f', *car['matrix'][6:9])
        self.write(matrix + 0x30, '<3f', *car['matrix'][9:12])
        self.write(v + 0x44, '<12f', *car['moveSpeed'], *car['turnSpeed'], *car['frictionMove'], *car['frictionTurn'])
        self.write(v + 0x8C, '<2f', car['mass'], car['turnMass'])
        self.write(v + 0xA4, '<3f', *car['com'])
        self.write(v + 0x4C0, '<f', car['health'])
        self.write(v + 0xD8, '<fI', car['damageIntensity'], self.ptr_of(car['damageEntity']))
        self.write(v + 0xE0, '<6f', *car['impact'], *car['posn'])
        self.write(v + 0xF8, '<H', car['pieceType'])
        self.write(v + 0x36, '<B', 2 | (car['status'] << 3))
        self.write(v + 0x40, '<I', car['physicalFlags'])
        self.write(v + 0x428, '<II', car['vehicleFlags'], car['lowerFlags'])
        self.write(v + 0x868, '<B', car['autoFlags'])
        self.write(v + 0x22, '<h', car['model'])
        self.write(MODEL_INFOS + 4 * car['model'], '<I', model_info)
        self.write(v + 0x960, '<B', car['contactWheels'])
        self.write(handling + 0xC8, '<fI', car['damageMultiplier'], car['modelFlags'])
        self.write(self.col_model + 0xC, '<3f', *car['boxMax'])
        self.write(v + 0x5A0, '<fB4B6B', d['wheelEffect'], d['engine'], *d['wheels'], *d['doorStatus'])
        self.write(v + 0x5B0, '<II', d['lights'], d['panels'])
        for i, door in enumerate(d['doors']):
            self.write(v + 0x5B8 + 0x18 * i, '<ffHBBfff', *door)
        for i, panel in enumerate(d['bouncing']):
            self.write(v + 0x6AC + 0x20 * i, '<hhf6f', *panel)
        mask = 0
        for node in NODES:
            present, damageable, frame = d['nodes'][node]
            if damageable:
                mask |= 1 << node
            if present:
                rw = self.alloc(0xA0)
                self.frames[rw] = node
                self.write(v + 0x648 + 4 * node, '<I', rw)
                self.write(rw + 0x10, '<3f', *frame[0:3])
                self.write(rw + 0x20, '<3f', *frame[3:6])
                self.write(rw + 0x30, '<3f', *frame[6:9])
                self.write(rw + 0x40, '<3f', *frame[9:12])
        self.write(structure + 0x310, '<I', mask)
        self.write(v + 0x8B4, '<6f', *d['oldMove'], *d['oldTurn'])
        self.write(v + 0x8E4, '<f', d['burnTimer'])
        self.write(v + 0x57C, '<I', self.fx if d['fireParticle'] else 0)
        self.write(v + 0x4DE, '<H', d['bombTimer'])
        self.write(v + 0x4E0, '<I', self.ptr_of(d['whoDetonated']))
        self.write(v + 0x928, '<I', self.ptr_of(d['explosionVictim']))
        self.write(v + 0x50C, '<I', self.ptr_of(d['lastDamageEntity']))
        self.write(v + 0x508, '<b', d['lastWeapon'])
        self.write(v + 0x4D8, '<I', d['timeBlown'])
        self.write(v + 0x4F8, '<I', d['doorLock'])
        self.write(v + 0x4A8, '<B', d['bombAndLights'])
        self.write(v + 0x3BB, '<B', d['tempAction'])
        self.write(v + 0x3BC, '<I', d['tempActionTime'])
        self.write(v + 0x4A4, '<B', d['createdBy'])
        self.write(v + 0x460, '<I', self.driver if d['hasDriver'] else 0)
        self.write(v + 0x590, '<II', d['vehicleType'], d['subType'])
        self.write(v + 0x1C, '<I', car['entityFlags'])
        self.write(v + 0x7D4, '<4f', *car['compression'])
        self.write(v + 0x3BA, '<B', d['carMission'])
        self.write(v + 0x981, '<B', d['fireCounter'])
        self.write(v + 0xA00, '<B', int(d['smokeEjector']))
        self.write(v + 0x9F8, '<II', self.smoke if d['smoke'] else 0, d['smokeTimer'])
        self.write(FRAME_COUNTER, '<I', c['frameCounter'])
        self.write(FX_FIRE_SYSTEM, '<I', self.scratch)
        self.write(TIME_STEP, '<f', c['timeStep'])
        self.write(TIME_MS, '<I', c['timeMs'])
        self.write(0xB72914, '<I', c['currArea'])
        self.write(0x969164, '<B', int(c['smash']))
        self.write(0xB6F065, '<B', int(c['wideScreen']))
        self.write(0xB7CD74, '<B', 0)
        self.write(PLAYER_INFO + 0x140, '<I', c['havoc'])
        self.write(PLAYER_INFO + 0x148, '<f', c['chase'])
        self.write(PLAYER_INFO + 0xD0, '<I', c['timeCounter'])
        self.write(0xB7CB8C, '<B', 1)
        self.write(0x9690A8, '<ii', 100, 100)

    def state(self, c):
        v = self.vehicle
        matrix = self.read(v + 0x14, '<I')[0]
        words = []
        words += [bits(x) for o in (0, 0x10, 0x20, 0x30) for x in self.read(matrix + o, '<3f')]
        words += [bits(x) for x in self.read(v + 0x44, '<12f')]
        words += [bits(x) for x in self.read(v + 0x8C, '<2f')]
        words += [bits(x) for x in self.read(v + 0xA4, '<3f')]
        words.append(bits(self.read(v + 0x4C0, '<f')[0]))
        intensity, entity = self.read(v + 0xD8, '<fI')
        words += [bits(intensity), self.id_of(entity)]
        words += [bits(x) for x in self.read(v + 0xE0, '<6f')]
        words.append(self.read(v + 0xF8, '<H')[0])
        words.append(self.read(v + 0x36, '<B')[0] >> 3)
        words.append(self.read(v + 0x40, '<I')[0])
        words += list(self.read(v + 0x428, '<II'))
        words.append(self.read(v + 0x868, '<B')[0])
        words.append(self.read(v + 0x22, '<h')[0] & 0xFFFFFFFF)
        words.append(self.read(v + 0x960, '<B')[0])
        handling = self.read(v + 0x384, '<I')[0]
        multiplier, flags = self.read(handling + 0xC8, '<fI')
        words += [bits(multiplier), flags]
        words += [bits(x) for x in self.read(self.col_model + 0xC, '<3f')]
        effect, engine, *rest = self.read(v + 0x5A0, '<fB4B6B')
        words += [bits(effect), engine, *rest]
        words += list(self.read(v + 0x5B0, '<II'))
        for i in range(6):
            o, cl, dirn, axis, state, angle, prev, vel = self.read(v + 0x5B8 + 0x18 * i, '<ffHBBfff')
            words += [bits(o), bits(cl), dirn, axis, state, bits(angle), bits(prev), bits(vel)]
        for i in range(3):
            frame, axis, limit, *vectors = self.read(v + 0x6AC + 0x20 * i, '<hhf6f')
            words += [frame & 0xFFFFFFFF, axis & 0xFFFFFFFF, bits(limit)] + [bits(x) for x in vectors]
        mask = self.read(self.read(self.read(MODEL_INFOS + 4 * c['car']['model'], '<I')[0] + 0x5C, '<I')[0] + 0x310,
                         '<I')[0]
        for node in NODES:
            rw = self.read(v + 0x648 + 4 * node, '<I')[0]
            words += [int(rw != 0), (mask >> node) & 1]
            if rw:
                words += [bits(x) for o in (0x10, 0x20, 0x30, 0x40) for x in self.read(rw + o, '<3f')]
            else:
                words += [bits(x) for x in c['damage']['nodes'][node][2]]
        words += [bits(x) for x in self.read(v + 0x8B4, '<6f')]
        words.append(bits(self.read(v + 0x8E4, '<f')[0]))
        words.append(int(self.read(v + 0x57C, '<I')[0] != 0))
        words.append(self.read(v + 0x4DE, '<H')[0])
        words += [self.id_of(self.read(v + o, '<I')[0]) for o in (0x4E0, 0x928, 0x50C)]
        words.append(self.read(v + 0x508, '<b')[0] & 0xFFFFFFFF)
        words.append(self.read(v + 0x4D8, '<I')[0])
        words.append(self.read(v + 0x4F8, '<I')[0])
        words.append(self.read(v + 0x4A8, '<B')[0])
        words.append(self.read(v + 0x3BB, '<B')[0])
        words.append(self.read(v + 0x3BC, '<I')[0])
        words.append(self.read(v + 0x4A4, '<B')[0])
        words.append(int(self.read(v + 0x460, '<I')[0] != 0))
        words += list(self.read(v + 0x590, '<II'))
        words.append(self.read(PLAYER_INFO + 0x140, '<I')[0])
        words.append(bits(self.read(PLAYER_INFO + 0x148, '<f')[0]))
        words.append(self.read(PLAYER_INFO + 0xD0, '<I')[0])
        words.append(self.read(v + 0x1C, '<I')[0])
        words += [bits(x) for x in self.read(v + 0x7D4, '<4f')]
        words.append(self.read(v + 0x3BA, '<B')[0])
        words.append(self.read(v + 0x981, '<B')[0])
        words.append(self.read(v + 0xA00, '<B')[0])
        smoke, timer = self.read(v + 0x9F8, '<II')
        words += [int(smoke != 0), timer]
        words.append(c['damage']['passengers'])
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

    def float_result(self):
        # Pop st(0) into the scratch block.
        self.uc.mem_write(RETURN + 0x2200, bytes([0xD9, 0x1D]) + struct.pack('<I', self.scratch) + b'\xC3')
        self.write(STACK, '<I', RETURN)
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        self.uc.emu_start(RETURN + 0x2200, RETURN, count=10)
        return self.read(self.scratch, '<I')[0]

    def run(self, c):
        self.setup(c)
        before = self.state(c)
        v, kind, p = self.vehicle, c['kind'], c['params']
        manager = v + 0x5A0
        fb = lambda x: bits(x)
        if kind == 'apply':
            result = self.call(0x6C24B0, v, p[0], fb(p[1]), 0, ecx=manager) & 0xFF
        elif kind == 'vd':
            if p[0] == 0.0:
                result = self.call(0x6A7650, 0, 0, 0, 0, 0, 49, ecx=v)
            else:
                vectors = self.alloc(0x20)
                self.write(vectors, '<6f', *p[3], *p[4])
                result = self.call(0x6A7650, fb(p[0]), p[1], self.ptr_of(p[2]), vectors, vectors + 12, p[5], ecx=v)
            result = 0
        elif kind == 'door' or kind == 'impact':
            vectors = self.alloc(0x30)
            self.write(vectors, '<9f', *p[1], *p[2], *p[3])
            result = self.call(0x6F4040 if kind == 'door' else 0x6F4540, v, vectors, vectors + 12, vectors + 24,
                               ecx=v + 0x5B8 + 0x18 * p[0]) & 0xFF
        elif kind == 'open':
            door = v + 0x5B8 + 0x18 * p[0]
            self.call(0x6F4790, fb(p[1]), ecx=door)
            self.call(0x6F47E0, ecx=door)
            ratio = self.float_result()
            closed = self.call(0x6F4800, ecx=door) & 0xFF
            full = self.call(0x6F4820, ecx=door) & 0xFF
            result = [ratio, closed, full]
        elif kind == 'swing':
            result = self.call(0x6A9D70, p[0], p[1], ecx=v) * 0
        elif kind == 'fire':
            result = self.call(0x6A7090, 0, ecx=v) * 0
        elif kind == 'blow':
            result = self.call(0x6B3780, self.ptr_of(p[0]), p[1], ecx=v) * 0
        elif kind in ('hblow', 'pblow'):
            result = self.call(BLOW_UP[3 if kind == 'hblow' else 4], self.ptr_of(p[0]), p[1], ecx=v) * 0
        elif kind in ('hfix', 'pfix'):
            result = self.call(0x6C4530 if kind == 'hfix' else 0x6CABB0, ecx=v) * 0
        elif kind == 'afire':
            result = self.call(0x6A7090, 0, ecx=v) * 0
        elif kind == 'pvd':
            if p[0] == 0.0:
                self.call(0x6CC4B0, 0, 0, 0, 0, 0, 49, ecx=v)
            else:
                vectors = self.alloc(0x20)
                self.write(vectors, '<6f', *p[3], *p[4])
                self.call(0x6CC4B0, bits(p[0]), p[1], self.ptr_of(p[2]), vectors, vectors + 12, p[5], ecx=v)
            result = 0
        elif kind == 'bonnet':
            # The exe returns the flying object, null without one although the bonnet came off:
            # the result is the status change.
            self.call(0x6AA200, ecx=v)
            result = int(self.read(manager + 9, '<B')[0] == 4 and c['damage']['doorStatus'][0] != 4)
        elif kind == 'setdoor':
            result = self.call(0x6B1600, p[0], p[1], ecx=v) * 0
        elif kind == 'setpanel':
            result = self.call(0x6B1480, p[0], p[1], ecx=v) * 0
        elif kind == 'setbumper':
            result = self.call(0x6B1350, p[0], p[1], ecx=v) * 0
        elif kind == 'wreck':
            result = self.call(0x6C25D0, p[0], ecx=manager) * 0
        elif kind == 'panel':
            slot = p[0]
            node = c['damage']['bouncing'][slot][0]
            frame = self.read(v + 0x648 + 4 * node, '<I')[0]
            d = c['damage']
            self.call(0x6F49A0, v, frame, *[bits(x) for x in d['oldMove'] + d['oldTurn']], fb(p[1]), fb(p[2]),
                      ecx=v + 0x6AC + 0x20 * slot)
            result = 0
        elif kind == 'spawn':
            result = self.flying_result(self.call(0x6A8580, p[0], p[1], ecx=v))
        elif kind == 'rotate':
            m = self.alloc(0x48)
            self.call(0x59B120, fb(p[0]), fb(p[1]), fb(p[2]), ecx=m)
            result = [bits(x) for o in (0, 0x10, 0x20, 0x30) for x in self.read(m + o, '<3f')]
        else:
            raise ValueError(kind)
        return before, result, self.state(c), list(self.events), self.rand_index

    def tables(self):
        self.case = {'rands': [0] * 4}
        self.top, self.events, self.rand_index, self.stray = HEAP, [], 0, None
        scratch = self.alloc(0x40)
        lines = []
        for panel in range(-1, 9):
            lines.append(f'table panelnode {panel} {self.call(0x6C26A0, panel) & 0xFFFFFFFF}')
        for door in range(-1, 8):
            lines.append(f'table doornode {door} {self.call(0x6C26F0, door) & 0xFFFFFFFF}')
        for component in range(-1, 19):
            self.write(scratch, '<II', 0xEE, 0xEE)
            ok = self.call(0x6C2040, component, scratch, scratch + 4, ecx=0) & 0xFF
            group, index = self.read(scratch, '<I')[0], self.read(scratch + 4, '<B')[0]
            lines.append(f'table group {component} {ok} {group} {index}')
        manager = self.alloc(0x20)
        for value in (0, 1, 100, 225, 249, 250, 251, 255, 256, 1000):
            self.call(0x6C22A0, value, ecx=manager)
            lines.append(f'table engine {value} {self.read(manager + 4, "<B")[0]}')
        for door in range(-1, 8):
            self.write(manager + 9, '<6B', 0, 1, 2, 3, 4, 1)
            self.call(0x6C21C0, door, 3, ecx=manager)
            lines.append(f'table doorstatus {door} {self.call(0x6C2230, door, ecx=manager) & 0xFFFFFFFF} '
                         + ' '.join(str(x) for x in self.read(manager + 9, '<6B')))
        return lines


def unit(rng):
    while True:
        v = [rng.gauss(0, 1) for _ in range(3)]
        n = math.sqrt(sum(x * x for x in v))
        if n > 1e-3:
            return [x / n for x in v]


def random_matrix(rng, upright=None):
    # A random rotation; upright None mixes level, tilted and overturned cars.
    heading = rng.uniform(-math.pi, math.pi)
    pitch, roll = rng.uniform(-0.3, 0.3), rng.uniform(-0.3, 0.3)
    mode = upright if upright is not None else rng.choice(['level', 'tilt', 'tilt', 'over', 'any'])
    if mode == 'level':
        pitch = roll = 0.0
    elif mode == 'over':
        roll += math.pi
    elif mode == 'any':
        pitch, roll = rng.uniform(-math.pi, math.pi), rng.uniform(-math.pi, math.pi)
    ch, sh, cp, sp, cr, sr = math.cos(heading), math.sin(heading), math.cos(pitch), math.sin(pitch), math.cos(roll), math.sin(roll)
    right = [ch * cr + sh * sp * sr, sh * cr - ch * sp * sr, -cp * sr]
    forward = [-sh * cp, ch * cp, sp]
    up = [ch * sr - sh * sp * cr, sh * sr + ch * sp * cr, cp * cr]
    pos = [rng.uniform(-2000, 2000), rng.uniform(-2000, 2000), rng.uniform(0, 60)]
    return [f32(x) for x in right + forward + up + pos]


def vec(rng, scale):
    return [f32(rng.uniform(-scale, scale)) for _ in range(3)]


def random_door(rng, index, van, bus, model_flags):
    half_pi, wide, narrow = f32(math.pi / 2), f32(0.4 * math.pi), f32(0.3 * math.pi)
    if index == 0:
        opened, dirn, axis = (-narrow, 0x24, 0) if model_flags & 0x10 else (narrow, 0x21, 0)
    elif index == 1:
        if model_flags & 0x20:
            opened, dirn, axis = -wide, 0x15, 0
        elif model_flags & 0x40:
            opened, dirn, axis = half_pi, 0x12, 0
        else:
            opened, dirn, axis = -narrow, 0x14, 0
    elif index in (2, 3):
        opened, dirn, axis = (half_pi if bus else wide), 0x14, 2
        if index == 2:
            opened = -opened
    else:
        opened, dirn, axis = (half_pi, 0x10 if index == 4 else 0x13, 2) if van else (wide, 0x14, 2)
        if index == 4:
            opened = -opened
    if rng.random() < 0.08:
        dirn |= rng.choice([0x40, 0x80, 0x100, 0xC0])
    if rng.random() < 0.05:
        dirn = (dirn & ~0xF) | rng.randrange(6)
    if rng.random() < 0.03:
        axis = rng.choice([0, 1, 2])
    state = rng.choice([0, 0, 1, 2, 4])
    r = rng.random()
    if r < 0.35:
        angle = 0.0
    elif r < 0.5:
        angle = opened
    else:
        angle = opened * rng.uniform(-0.05, 1.05)
    prev = rng.choice([0.0, 0.0, angle, opened * rng.random()])
    vel = rng.choice([0.0, 0.0, rng.uniform(-0.6, 0.6), rng.uniform(-0.002, 0.002), 0.2])
    return [f32(opened), 0.0, dirn, axis, state, f32(angle), f32(prev), f32(vel)]


def random_case(rng, kind):
    model_flags = rng.choice([0, 0, 0, 1, 2, 0x10, 0x20, 0x40, 0x80, 0xA0, 0x10000000, 0x10000080, 0x21])
    van, bus = bool(model_flags & 1), bool(model_flags & 2)
    vehicle_flags = 0xB0 | (0x100 if van else 0) | (0x200 if bus else 0)
    if rng.random() < 0.93:
        vehicle_flags |= 0x200000
    if rng.random() < 0.15:
        vehicle_flags |= 1
    if rng.random() < 0.15:
        vehicle_flags |= 0x8000
    if rng.random() < 0.08:
        vehicle_flags |= rng.choice([2, 4, 0x40, 0x40000000])
    physical = rng.choice([2, 2, 2, 2, 0x102, 0x100002, 0x400002, 0x42])
    mass = f32(rng.choice([1600.0, 1400.0, 800.0, 3500.0, 100.0, rng.uniform(300, 6000)]))
    speed_scale = rng.choice([0.0, 0.005, 0.05, 0.3, 0.8])
    car = {
        'matrix': random_matrix(rng), 'moveSpeed': vec(rng, speed_scale), 'turnSpeed': vec(rng, 0.05 * (speed_scale > 0)),
        'frictionMove': vec(rng, 0.01) if rng.random() < 0.3 else [0.0] * 3,
        'frictionTurn': vec(rng, 0.005) if rng.random() < 0.3 else [0.0] * 3,
        'mass': mass, 'turnMass': f32(mass * rng.uniform(1.5, 3.0)), 'com': [0.0, f32(rng.uniform(-0.3, 0.3)), f32(rng.uniform(-0.3, 0.1))],
        'health': f32(rng.choice([1000.0, 1000.0, 700.0, 300.0, 260.0, 251.0, 250.0, 249.0, 120.0, 30.0, 4.0, 0.5, 0.0, -5.0,
                                  399.0, 599.0, 600.0, rng.uniform(0, 1100)])),
        'damageIntensity': f32(rng.choice([0.0, 0.0, 5.0, 30.0, 60.0, 101.0, 150.0, 400.0, 900.0, 2500.0,
                                          rng.uniform(0, 3000), mass * rng.uniform(0, 0.6)])),
        'damageEntity': rng.choice([0, 0, 1, 2, 3, 1, 2, 3]),
        'impact': unit(rng) if rng.random() < 0.8 else vec(rng, 1.0), 'posn': None,
        'pieceType': rng.choice(list(range(0, 21)) + [3, 3, 3, 3, 4, 4, 4, 1, 2, 5, 6, 9, 10, 19, 19]),
        'status': rng.choice([0, 0, 0, 3, 3, 4, 5, 8, 2]),
        'physicalFlags': physical, 'vehicleFlags': vehicle_flags, 'lowerFlags': rng.choice([0, 0, 0x8000, 0x20]),
        'autoFlags': rng.choice([0x30, 0x30, 0x30, 0x31, 0x38, 0x20, 0x71]),
        'model': rng.choice([492, 492, 492, 400, 428, 465, 501, 564, 441, 424, 488, 544, 432, 470]),
        'contactWheels': rng.choice([0, 2, 4, 4]),
        'damageMultiplier': f32(rng.choice([0.5, 0.6, 0.35, 0.8, 0.25, 0.09, 1.0])), 'modelFlags': model_flags,
        'boxMax': [f32(rng.uniform(0.7, 1.4)), f32(rng.uniform(1.8, 3.2)), f32(rng.uniform(0.5, 1.2))],
        'entityFlags': rng.choice([0x81, 0x181, 0x1, 0x80, 0x10181]),
        'compression': [f32(rng.choice([1.0, 1.0, 1.0, 0.6, 0.99])) for _ in range(4)],
    }
    car['impact'] = [f32(x) for x in car['impact']]
    m = car['matrix']
    local = [rng.uniform(-1.3, 1.3) * car['boxMax'][0], rng.uniform(-1.1, 1.1) * car['boxMax'][1], rng.uniform(-0.5, 0.8)]
    car['posn'] = [f32(m[9 + i] + m[i] * local[0] + m[3 + i] * local[1] + m[6 + i] * local[2]) for i in range(3)]
    nodes = {}
    for node in NODES:
        present = rng.random() < 0.93
        frame = [1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0] + [f32(rng.uniform(-1.2, 1.2)), f32(rng.uniform(-2.5, 2.5)), f32(rng.uniform(-0.4, 0.8))]
        nodes[node] = [present, rng.random() < 0.85, frame]
    def panel_state():
        return rng.choice([0, 0, 0, 1, 2, 2, 3])
    bouncing = []
    used = rng.choice([0, 0, 0, 1, 2, 3])
    for i in range(3):
        if i < used:
            bouncing.append([rng.choice([12, 13, 14, 15, 18]), rng.choice([0, 1]), f32(rng.uniform(-0.5, -0.2))] + vec(rng, 0.2) + vec(rng, 0.05))
        else:
            bouncing.append([-1, 0, 0.0] + [0.0] * 6)
    damage = {
        'wheelEffect': 0.5, 'engine': rng.choice([0, 0, 0, 100, 200, 224, 225, 226, 250]),
        'wheels': [rng.choice([0, 0, 0, 1, 2]) for _ in range(4)],
        'doorStatus': [rng.choice([0, 0, 0, 1, 2, 3, 4]) for _ in range(6)],
        'lights': sum(rng.choice([0, 0, 1]) << (2 * i) for i in range(5)),
        'panels': sum(panel_state() << (4 * i) for i in range(7)),
        'doors': [random_door(rng, i, van, bus, model_flags) for i in range(6)],
        'bouncing': bouncing, 'nodes': nodes,
        'oldMove': [f32(car['moveSpeed'][i] + rng.choice([0.0, rng.uniform(-0.05, 0.05), rng.uniform(-0.6, 0.6)])) for i in range(3)],
        'oldTurn': [f32(car['turnSpeed'][i] + rng.choice([0.0, rng.uniform(-0.02, 0.02)])) for i in range(3)],
        'burnTimer': f32(rng.choice([0.0, 0.0, 1200.0, 2600.0, 4985.0, 4999.0, 5000.0, 5020.0])),
        'fireParticle': rng.random() < 0.3, 'bombTimer': rng.choice([0, 0, 0, 5, 16, 17, 40, 2000]),
        'whoDetonated': rng.choice([0, 1, 2, THIS]), 'explosionVictim': rng.choice([0, 0, 1, 2, 3]),
        'lastDamageEntity': rng.choice([0, 0, 1]), 'lastWeapon': rng.choice([-1, -1, 31, 49]),
        'timeBlown': rng.choice([0, 0, 12345]), 'doorLock': rng.choice([1, 1, 1, 0, 7, 2, 3, 5]),
        'bombAndLights': rng.choice([0, 0, 1, 0x1F, 0x0A, 0xE5]), 'tempAction': rng.choice([0, 0, 5]),
        'tempActionTime': rng.choice([0, 777]), 'createdBy': rng.choice([1, 1, 2]), 'hasDriver': rng.random() < 0.6,
        'vehicleType': rng.choice([0, 0, 0, 0, 5, 9]), 'subType': rng.choice([0, 0, 0, 0, 0, 2, 1]),
        'passengers': rng.choice([0, 0, 1, 5, 0x81]), 'carMission': rng.choice([0, 0, 1, 57, 58]),
        'fireCounter': rng.choice([0, 0, 1, 2]), 'smokeEjector': rng.random() < 0.3,
        'smoke': rng.random() < 0.3, 'smokeTimer': rng.choice([0, 0, 2500]),
    }
    if kind in AIRCRAFT:
        heli = kind in ('hblow', 'hfix') or (kind == 'afire' and rng.random() < 0.5)
        for node in range(12, 25):
            # A plane's parts: nose and wings ahead, tail behind, spread over the plane.
            nodes[node][2][9:12] = [f32(rng.uniform(-6, 6)), f32(rng.uniform(-6, 6)), f32(rng.uniform(-1.5, 1.5))]
        car['model'] = rng.choice(HELIS if heli else PLANES)
        damage['vehicleType'], damage['subType'] = 0, 3 if heli else 4
        if rng.random() < 0.4:
            car['moveSpeed'] = [0.0, 0.0, 0.0]
    entities = []
    for kind_of in (rng.choice([1, 2, 2, 3, 4]), rng.choice([2, 2, 3, 1]), rng.choice([3, 2, 1, 4])):
        entities.append({
            'type': kind_of, 'status': rng.choice([0, 0, 3, 4, 5]), 'model': rng.choice([432, 432, 400, 596, 7, 1294]),
            'hasDriver': rng.random() < 0.6, 'createdBy': rng.choice([1, 1, 2]), 'moveSpeed': vec(rng, rng.choice([0.0, 0.05, 0.5])),
            'standing': rng.random() < 0.7, 'forward': [f32(x) for x in unit(rng)],
            'animShiftY': f32(rng.choice([0.0, 0.03, 0.1, -0.05])), 'mass': f32(rng.choice([70.0, 1600.0, 5.0])),
        })
    c = {
        'kind': kind, 'car': car, 'damage': damage, 'entities': entities,
        'timeStep': f32(rng.choice([1.0, 1.0, 1.6666666, 0.5, 2.0, 3.0, 0.83])), 'timeMs': rng.randrange(1000, 5_000_000),
        'playerPed': rng.choice([0, 3, 3, 1]), 'playerVehicle': rng.choice([0, THIS, THIS, 1, 2, 2]),
        'progress': f32(rng.choice([0.0, 40.0, 99.9, 100.0, 100.0])), 'currArea': rng.choice([0, 0, 0, 1, 5]),
        'smash': rng.random() < 0.06, 'hasPassenger': rng.random() < 0.4, 'audioType': rng.choice([0, 0, 1, 2]),
        'wideScreen': rng.random() < 0.1, 'spawns': rng.random() < 0.6, 'canBeDamaged': rng.random() < 0.85,
        'havoc': rng.choice([0, 50]), 'chase': f32(rng.choice([0.0, 12.5])), 'timeCounter': rng.choice([0, 99]),
        'rands': [rng.randrange(0, 32768) if rng.random() < 0.75 else rng.choice([0, 8, 16, 1, 7, 32767, 6000]) for _ in range(40)],
        'params': [], 'frameCounter': rng.randrange(0, 100000),
    }
    if kind == 'apply':
        component = rng.choice(list(range(0, 18)) + [5, 6, 15, 16, 17, 11, 12])
        c['params'] = [component, f32(rng.choice([10.0, 59.0, 61.0, 100.0, 125.0, 200.0, 320.0, 700.0, 2500.0, rng.uniform(0, 1500)]))]
    elif kind == 'vd':
        if rng.random() < 0.72:
            c['params'] = [0.0]
            if rng.random() < 0.85 and car['damageIntensity'] == 0.0:
                car['damageIntensity'] = f32(rng.uniform(20, 1500))
        else:
            car['pieceType'] = rng.randrange(0, 21)
            c['params'] = [f32(rng.choice([5.0, 25.0, 26.0, 46.0, 140.0, 600.0, rng.uniform(1, 900)])),
                           rng.choice(list(range(0, 21)) + [3, 4, 3, 4, 19]), rng.choice([0, 1, 2, 3, 3]), car['posn'],
                           [f32(x) for x in unit(rng)], rng.choice([0, 22, 25, 31, 46, 47, 49, 51, 54])]
    elif kind in ('door', 'impact'):
        index = rng.randrange(6)
        offset = [f32(x) for x in (rng.uniform(-1.5, 1.5), rng.uniform(-2.5, 2.5), rng.uniform(-0.5, 0.8))]
        c['params'] = [index, damage['oldMove'], damage['oldTurn'], offset]
    elif kind == 'open':
        c['params'] = [rng.randrange(6), f32(rng.choice([0.0, 0.0, 0.3, 0.99, 1.0, 1.2, -0.2, rng.random()]))]
    elif kind == 'swing':
        pair = rng.choice([(10, 2), (8, 3), (11, 4), (9, 5), (16, 0), (16, 0), (16, 0), (17, 1)])
        c['params'] = list(pair)
        if pair[1] == 0 and rng.random() < 0.6:
            # A bonnet about to reach its open end at speed.
            door = damage['doors'][0]
            door[5] = f32(door[0] * rng.uniform(0.9, 1.0))
            door[7] = f32(math.copysign(rng.uniform(0.05, 0.5), door[0]))
            damage['doorStatus'][0] = rng.choice([1, 3])
            forward = car['matrix'][3:6]
            car['moveSpeed'] = [f32(x * rng.uniform(0.3, 0.9)) for x in forward]
    elif kind == 'fire':
        if rng.random() < 0.6:
            car['health'] = f32(rng.choice([249.0, 100.0, 10.0, 0.0]))
            car['status'] = rng.choice([0, 0, 3, 4, 5])
    elif kind in ('blow', 'hblow', 'pblow'):
        c['params'] = [rng.choice([0, 1, 2, 3, 3, THIS]), rng.choice([0, 1])]
    elif kind == 'pvd':
        car['mass'] = f32(rng.choice([5000.0, 9000.0, 10000.0, 25000.0, 800.0, 950.0, 1000.0, rng.uniform(900, 40000)]))
        car['status'] = rng.choice([0, 0, 3, 4, 5, 2])
        damage['panels'] = rng.choice([0, 0, rng.getrandbits(26)])
        if rng.random() < 0.65:
            c['params'] = [0.0]
            share = car['mass'] / 10000.0
            car['damageIntensity'] = f32(rng.choice([0.0, 100.0, max(share, 1.0) * 500.0 * rng.uniform(0.8, 1.3),
                                                     share * 5000.0 * rng.uniform(0.9, 1.1), rng.uniform(1, 9000)]))
            m = car['matrix']
            local = [rng.uniform(-6, 6), rng.uniform(-6, 6), rng.uniform(-1.5, 1.5)]
            car['posn'] = [f32(m[9 + i] + m[i] * local[0] + m[3 + i] * local[1] + m[6 + i] * local[2]) for i in range(3)]
        else:
            c['params'] = [f32(rng.choice([5.0, 50.0, 400.0, rng.uniform(1, 900)])),
                           rng.choice(list(range(0, 21))), rng.choice([0, 1, 2, 3, 3]), car['posn'],
                           [f32(x) for x in unit(rng)], rng.choice([19, 20, 21, 51, 51, 22, 31, 49])]
        if rng.random() < 0.3:
            car['health'] = f32(rng.choice([1.0, 0.5, 30.0, 0.0]))
    elif kind == 'afire':
        car['health'] = f32(rng.choice([249.0, 100.0, 10.0, 0.0, 0.0, 300.0]))
        car['status'] = rng.choice([0, 0, 8, 3, 4, 5])
        damage['burnTimer'] = f32(rng.choice([0.0, 0.0, 1200.0, 2430.0, 2470.0, 2481.0, 2499.0, 2500.0, 2510.0, 4985.0,
                                               4999.0, 5000.0, rng.uniform(0, 5100)]))
        if rng.random() < 0.5:
            damage['carMission'] = 58 if damage['subType'] == 3 else 57
    elif kind == 'bonnet':
        door = damage['doors'][0]
        door[5] = f32(door[0] * rng.choice([0.0, 0.39, 0.4, 0.41, 0.8, 1.0]))
        damage['doorStatus'][0] = rng.choice([0, 1, 1, 2, 3, 3, 4])
    elif kind in ('setdoor', 'setpanel', 'setbumper'):
        c['params'] = [rng.randrange(6) if kind == 'setdoor' else rng.choice([0, 1, 4, 5, 6]), rng.choice([0, 1])]
    elif kind == 'wreck':
        c['params'] = [rng.choice([0, 0, 1])]
    elif kind == 'panel':
        slot = rng.randrange(3)
        node = rng.choice([12, 13, 14, 15, 18])
        nodes[node][0] = True
        damage['bouncing'][slot] = [node, rng.choice([0, 1, 2, 2, 0, 1]), f32(rng.uniform(-0.5, -0.2))] + \
            (vec(rng, 0.2) + vec(rng, 0.05) if rng.random() < 0.7 else [0.0] * 6)
        custom = rng.random() < 0.25
        c['params'] = [slot, f32(rng.choice([0.05, 0.3, -1.0, -0.5])) if custom else -1.0,
                       f32(rng.choice([0.9, 0.5, -1.0, -2.0])) if custom else -1.0]
    elif kind == 'spawn':
        node = rng.choice([5, 8, 9, 10, 11, 12, 13, 14, 15, 16, 16, 16, 17, 18])
        c['params'] = [node, rng.choice([0, 1, 2, 3, 4, 5, 2, 3, 3])]
        if rng.random() < 0.95:
            nodes[node][0] = True
        m = car['matrix']
        local = [rng.uniform(-1.2, 1.2), rng.uniform(-2.5, 2.5), rng.uniform(-0.4, 0.8)]
        position = [f32(m[9 + i] + m[i] * local[0] + m[3 + i] * local[1] + m[6 + i] * local[2]) for i in range(3)]
        c['ltm'] = [f32(x) for x in m[0:9]] + position
        c['tempObjects'] = rng.choice([0, 0, 3, 9, 10, 11, 15, 19, 20, 21, 60, 149, 150, 151])
        c['hasAtomic'] = rng.random() < 0.95
        c['visible'] = rng.random() < 0.7
        c['overlap'] = rng.random() < 0.5
        c['camera'] = [f32(m[9 + i] + rng.uniform(-12, 12)) for i in range(3)]
        c['timeMs'] = rng.choice([c['timeMs'], 16_777_000, 33_554_431, 0x7FFFFF00, 0x80001234, 0xFFFFF000])
        if rng.random() < 0.3:
            car['status'] = 5
        if rng.random() < 0.5:
            car['moveSpeed'][2] = f32(rng.choice([0.0, -0.0, 0.1, -0.1, rng.uniform(-0.5, 0.5)]))
        car['physicalFlags'] |= rng.choice([0, 0, 0x20000000])
    elif kind == 'rotate':
        angles = [f32(rng.uniform(-3.2, 3.2)) if rng.random() < 0.7 else 0.0 for _ in range(3)]
        c['params'] = angles
    return c


AIRCRAFT = ('hblow', 'pblow', 'hfix', 'pfix', 'afire', 'pvd')
HELIS = [487, 497, 488, 417, 425, 447, 469, 548, 563, 465, 501]
PLANES = [511, 512, 513, 519, 520, 553, 577, 592, 593, 460, 476, 464]


def fmt_params(kind, p):
    out = []
    for value in p:
        if isinstance(value, list):
            out += [f'{bits(x):x}' for x in value]
        elif isinstance(value, float):
            out.append(f'{bits(value):x}')
        else:
            out.append(f'{value & 0xFFFFFFFF:x}')
    return out


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--seed', type=int, default=20261114)
    parser.add_argument('--cases', type=int, default=9000)
    args = parser.parse_args()
    oracle = Oracle(args.exe)
    rng = random.Random(args.seed)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    plan = [('vd', 0.30), ('apply', 0.14), ('door', 0.12), ('impact', 0.05), ('open', 0.03), ('swing', 0.12),
            ('fire', 0.06), ('blow', 0.05), ('bonnet', 0.02), ('setdoor', 0.04), ('setpanel', 0.02),
            ('setbumper', 0.02), ('wreck', 0.01), ('rotate', 0.02), ('hblow', 0.03), ('pblow', 0.03),
            ('hfix', 0.01), ('pfix', 0.01), ('afire', 0.08), ('pvd', 0.12), ('panel', 0.10), ('spawn', 0.10)]
    counts = {}
    with args.fixture.open('w', newline='\n') as out:
        out.write(f'# car damage oracle: exe sha256 {EXE_HASH}, unicorn {UNICORN_VERSION}, seed {args.seed}\n')
        for line in oracle.tables():
            out.write(line + '\n')
        for kind, share in plan:
            for _ in range(max(1, int(args.cases * share))):
                c = random_case(rng, kind)
                try:
                    before, result, after, events, rands_used = oracle.run(c)
                except Stop as stop:
                    raise SystemExit(f'{kind}: {stop}')
                counts[kind] = counts.get(kind, 0) + 1
                ent = []
                for e in c['entities']:
                    ent += [e['type'], e['status'], e['model'], int(e['hasDriver']), e['createdBy'],
                            *[bits(x) for x in e['moveSpeed']], int(e['standing']), *[bits(x) for x in e['forward']],
                            bits(e['animShiftY']), bits(e['mass'])]
                world = [bits(c['timeStep']), c['timeMs'], c['playerPed'], c['playerVehicle'], bits(c['progress']),
                         c['currArea'], int(c['smash']), int(c['hasPassenger']), c['audioType'], int(c['wideScreen']),
                         int(c['spawns']), int(c['canBeDamaged']), c['frameCounter'], c.get('tempObjects', 0),
                         int(c.get('hasAtomic', True)), int(c.get('visible', True)), int(c.get('overlap', False)),
                         *[bits(x) for x in c.get('camera', [0.0] * 3)],
                         *[bits(x) for x in c.get('ltm', [1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0])]]
                results = result if isinstance(result, list) else [result]
                fields = ['case', kind, str(len(c['params'])), *fmt_params(kind, c['params']),
                          'w', *[f'{x:x}' for x in world], 'ent', *[f'{x & 0xFFFFFFFF:x}' for x in ent],
                          'r', *[str(r) for r in c['rands']],
                          'in', *[f'{x:x}' for x in before], 'out', str(len(results)), *[f'{x:x}' for x in results],
                          *[f'{x:x}' for x in after], 'used', str(rands_used), 'ev', str(len(events))]
                for kind_name, a, b, f, v, w in events:
                    fields += [str(KINDS.index(kind_name)), f'{a:x}', f'{b:x}', f'{bits(f):x}',
                               *[f'{bits(x):x}' for x in v], *[f'{bits(x):x}' for x in w]]
                out.write(' '.join(fields) + '\n')
    print('car damage oracle: ' + ', '.join(f'{k} {n}' for k, n in counts.items()) + f' -> {args.fixture}')


if __name__ == '__main__':
    main()
