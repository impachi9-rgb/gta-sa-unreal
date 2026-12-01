"""Run the 1.0 US bike physics in Unicorn on the player's own map and bikes.

Each scene loads the buildings of the real map around a car path node (as the automobile oracle,
prepare_vehicle_oracle.py) and rides one motorbike from content/vehicles frame by frame the way
the game steps it: CBike::ProcessControl (0x6B9250), the CWorld::Process collision passes
(CPhysical::ProcessCollision 0x54DFB0 until in a safe position, a stuck pass, two ProcessShift
0x54DB10 passes and the stuck-player damping) and the physics part of CBike::PreRender (0x6BD090):
DoBurstAndSoftGroundRatios, the wheel heights and the rotation of the wheels on the ground. The
bike is built as CBike::CBike (0x6BF430) leaves it, with the original CBike::SetupSuspensionLines
(0x6B89B0) reading frames whose matrices are the model-space frames of the glb (the loader's
concatenation, which the port receives too). The rider is the player ped with
CTempColModels::ms_colModelPed1 at the model's front seat; its animation clump answers
RpAnimBlendClumpGetAssociation with the scene's BIKE_FWD and BIKE_STILL states.

The pad getters return the scene's inputs. Other replaced services (audio, damage, particles,
alarms, bombs, sirens, pad shake, references, buoyancy outside water, tasks) are in SKIPS. Only
generated fixture data is written.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import struct

import collision_models_oracle
import prepare_ped_objects_oracle as objects_oracle
import prepare_ped_physics_oracle as base
import prepare_vehicle_oracle as car_oracle
from prepare_collision_oracle import RETURN
from prepare_ped_physics_oracle import bits, f32
from prepare_vehicle_oracle import HANDLING, FLOAT_STUB, MODEL_VTABLE, hexes
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EBP, UC_X86_REG_EBX, UC_X86_REG_ESI, UC_X86_REG_ESP
import vehicle_glb

BIKE_VTABLE = 0x871360
BIKE_SIZE = 0x814
BIKE_PROCESS_CONTROL = 0x6B9250
BMX_VTABLE = 0x871528
BMX_SIZE = 0x838
BMX_PROCESS_CONTROL = 0x6BFA30
BMX_HEIGHTS = (0x6C0847, 0x6C0962)    # CBmx::PreRender: burst ratios and wheel heights, esi = bmx, ebp = col data
BMX_ROTATION = (0x6C0B26, 0x6C0DA1)   # CBmx::PreRender: wheel rotation, esi = bmx, ebp = col data
LAUNCH_BUNNY_HOP = 0x6C0390
ANIM_BUNNY_HOP, ANIM_PEDAL, ANIM_SPRINT = 206, 207, 208
ANIM_TOTALS = {ANIM_BUNNY_HOP: 0.8, ANIM_PEDAL: 0.6, ANIM_SPRINT: 0.5}
SETUP_SUSPENSION_LINES = 0x6B89B0
HEIGHTS = (0x6BD0C7, 0x6BD1E2)       # CBike::PreRender: burst ratios and wheel heights, esi = bike, ebx = col data
ROTATION = (0x6BD66C, 0x6BD8EF)      # CBike::PreRender: wheel rotation, esi = bike, ebx = col data, ebp = 0
BIKE_HANDLING = 0xC3491C            # cHandlingDataMgr's bike records, indexed by the handling id
GET_ASSOCIATION = 0x4D68B0
ANIM_BIKE_STILL = 195
ANIM_BIKE_FWD = 199

SKIPS = car_oracle.SKIPS  # extended in place: the car oracle's hooks look it up at run time
SKIPS.update({
    0x6B8EC0: (0x18, 0),  # CBike::VehicleDamage (no damage model)
    0x6D21F0: (0, 0),     # CVehicle::ProcessCarAlarm
    0x6D2570: (0, 0),     # CVehicle::ActivateBombWhenEntered
    0x6D1340: (0, 0),     # CVehicle::ProcessDelayedExplosion
    0x53F920: (0xC, 0),   # CPad::StartShake
    0x60A8A0: (0, 0),     # CPlayerPed::ResetPlayerBreath
    0x55C780: (0, 0),     # CStats BMX statistics (cdecl)
    0x60A550: (8, 0),     # CPlayerPed::HandleSprintEnergy: the rider's energy is not modelled
})

STATE_FIELDS = ('matrix move turn fmove fturn com eflags pflags vflags ratio history wheelcounts colpoints '
                'pitch angvel heights wheelstates steer raw gas brake gear gearcount contact drive fake numcollided '
                'collided ctime damage dentity piece impact posn moving surface entityon skid lighting ride bikeflags '
                'groundnormal groundright tyre brakeson testped statics')

VEHICLES = ['pcj600', 'freeway', 'sanchez', 'faggio', 'nrg500', 'fcr900', 'wayfarer', 'copbike']
BMXS = ['bmx', 'mtbike', 'bike']


def scene_inputs(rng, mode, frames):
    """The pad program: (left/right, up/down, accelerate, brake, handbrake) and the rider's
    BIKE_FWD (blend, time) and BIKE_STILL blend."""
    program = []
    lr = ud = accelerate = brake = handbrake = 0
    for frame in range(frames):
        if mode == 'straight':
            accelerate, brake = (255, 0) if frame < 110 else (0, 255)
        elif mode == 'turns':
            accelerate = 200 if frame % 60 < 45 else 0
            if frame % 30 == 0:
                lr = rng.choice([-128, -90, -40, 40, 90, 128])
        elif mode == 'lean':
            accelerate = 255 if frame < 120 else 0
            brake = 255 if frame >= 150 else 0
            if frame % 25 == 0:
                ud = rng.choice([-128, 128, 0, -64, 64])
        elif mode == 'burnout':
            accelerate, brake = (255, 255) if frame < 60 else (255, 0)
            if frame % 20 == 0:
                lr = rng.choice([-128, 0, 128])
        else:  # random
            if frame % rng.choice([10, 20, 35]) == 0:
                lr = rng.choice([-128, -64, 0, 0, 64, 128])
                ud = rng.choice([-128, 0, 0, 128])
                accelerate = rng.choice([0, 0, 128, 255, 255])
                brake = rng.choice([0, 0, 0, 255, 180])
                handbrake = int(rng.random() < 0.15)
        fwd = (f32(rng.choice([0.0, 0.3, 0.8, 1.0])), f32(rng.uniform(0.0, 0.2))) if frame % 9 == 0 else None
        still = f32(rng.choice([0.0, 0.0, 0.5, 1.0])) if frame % 13 == 0 else None
        program.append((lr, ud, accelerate, brake, handbrake, fwd, still))
    return program


def bmx_inputs(rng, frames):
    """The BMX rider program: sprint taps, energy, the jump button and the pedal animations."""
    program = []
    ls1 = 0
    sprint = 0
    r1 = r2 = f32(0.0)
    energy = f32(10.0)
    pedal = (f32(0.0), f32(0.0))
    sprint_anim = (f32(0.0), f32(0.0))
    hop = f32(0.0)
    for frame in range(frames):
        before = ls1
        if frame % 15 == 0:
            ls1 = 255 if rng.random() < 0.35 else 0
        if frame % 10 == 0:
            r1 = f32(rng.choice([0.0, 0.5, 1.0, 1.3, 2.0]))
            r2 = f32(rng.choice([0.0, 0.0, 0.5, 1.5]))
            energy = f32(rng.choice([10.0, 10.0, -5.0]))
            sprint = int(rng.random() < 0.3)
            pedal = (f32(rng.choice([0.0, 0.5, 1.0])), f32(rng.uniform(0.0, 0.6)))
            sprint_anim = (f32(rng.choice([0.0, 0.0, 0.7])), f32(rng.uniform(0.0, 0.5)))
            hop = f32(rng.choice([0.0, 0.3, 0.8, 1.0]))
        program.append({'r1': r1, 'r2': r2, 'energy': energy, 'sprint': sprint, 'ls1': ls1, 'ls1before': before,
                        'pedal': pedal, 'sprintanim': sprint_anim, 'hop': hop})
    return program


class BikeOracle(car_oracle.VehicleOracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.associations = {}
        self.clump = 0
        self.pad_memory = 0
        self.sprint_values = 0
        self.bmx = {'sprint': 0}

    def install_hooks(self):
        super().install_hooks()
        from unicorn.x86_const import UC_X86_REG_EIP

        def get_association(uc):  # RpAnimBlendClumpGetAssociation (cdecl clump, anim id)
            sp = uc.reg_read(UC_X86_REG_ESP)
            address, clump, anim = struct.unpack('<3I', uc.mem_read(sp, 12))
            uc.reg_write(UC_X86_REG_EAX, self.associations.get(anim, 0) if clump == self.clump else 0)
            uc.reg_write(UC_X86_REG_ESP, sp + 4)
            uc.reg_write(UC_X86_REG_EIP, address)
        self.uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, _: get_association(uc), begin=GET_ASSOCIATION,
                         end=GET_ASSOCIATION)

        def ret(uc, pop, value):
            sp = uc.reg_read(UC_X86_REG_ESP)
            address, = struct.unpack('<I', uc.mem_read(sp, 4))
            uc.reg_write(UC_X86_REG_EAX, value & 0xFFFFFFFF)
            uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
            uc.reg_write(UC_X86_REG_EIP, address)

        def hook(address, function):
            self.uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, _: function(uc), begin=address, end=address)

        from unicorn.x86_const import UC_X86_REG_ECX

        def blend(uc):  # CAnimManager::BlendAnimation (cdecl clump, group, anim, delta)
            sp = uc.reg_read(UC_X86_REG_ESP)
            anim, = struct.unpack('<I', uc.mem_read(sp + 12, 4))
            ret(uc, 0, self.associations.get(anim, 0))
        hook(0x4D4610, blend)

        def set_time(uc):  # CAnimBlendAssociation::SetCurrentTime (thiscall time)
            sp = uc.reg_read(UC_X86_REG_ESP)
            uc.mem_write(uc.reg_read(UC_X86_REG_ECX) + 0x20, bytes(uc.mem_read(sp + 4, 4)))
            ret(uc, 4, 0)
        hook(0x4CEA80, set_time)
        hook(0x4CEBE0, lambda uc: ret(uc, 8, 0))   # SetFinishCallback: the scene launches the hop itself
        # CPlayerPed::ControlButtonSprint and GetButtonSprintResults (thiscall type): the scene's
        # values through "fld dword [x]; ret 4" stubs.
        self.sprint_values = self.alloc(bytes(0x60))
        for slot, address in ((0, 0x60A610), (1, 0x60A820)):
            stub = self.sprint_values + 0x10 + 0x10 * slot
            self.uc.mem_write(stub, b'\xd9\x05' + struct.pack('<I', self.sprint_values + 4 * slot) + b'\xc2\x04\x00')
            hook(address, lambda uc, stub=stub: uc.reg_write(UC_X86_REG_EIP, stub))
        hook(0x540440, lambda uc: ret(uc, 0, self.bmx['sprint']))   # CPad::GetAccelerateJustDown (legacy fixture field 'sprint')
        hook(0x609560, lambda uc: ret(uc, 0, self.pad_memory))      # CPlayerPed::GetPadFromPlayer

    def frame_matrix(self, position):
        """An RwFrame without a parent whose modelling matrix carries a model-space position."""
        frame = self.alloc(bytes(0xA0))
        self.write(frame + 0x10, '<16f', 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, *position, 1)
        return frame

    def create_bike(self, vehicle, handling_index, position, heading):
        colmodel = collision_models_oracle.build(self, vehicle['model'], [])
        frames = vehicle['frames']
        info = self.alloc(bytes(0x400))
        structure = self.alloc(bytes(0x100))
        bmx = vehicle['vehicleType'] == 'bmx'
        self.write(structure + 0x30, '<3f', *frames['pedFrontSeat'])
        self.write(info, '<I', MODEL_VTABLE)
        self.write(info + 0x14, '<I', colmodel)
        self.write(info + 0x3C, '<I', 10 if bmx else 9)                    # m_nVehicleType
        self.write(info + 0x40, '<2f', vehicle['wheelSizeFront'], vehicle['wheelSizeRear'])
        self.write(info + 0x4A, '<h', handling_index)
        self.write(info + 0x58, '<f', vehicle['bikeSteerAngle'])
        self.write(info + 0x5C, '<I', structure)
        model_id = vehicle['modelId']
        self.write(base.MODEL_INFO_PTRS + 4 * model_id, '<I', info)
        handling = HANDLING + 20 + 224 * handling_index
        bike = self.alloc(bytes(BMX_SIZE if bmx else BIKE_SIZE))
        mat = self.alloc(bytes(0x48))
        c, s = f32(math.cos(heading)), f32(math.sin(heading))
        self.uc.mem_write(mat, struct.pack('<16f', c, s, 0, 0, -s, c, 0, 0, 0, 0, 1, 0, *position, 0))
        self.write(bike, '<I', BMX_VTABLE if bmx else BIKE_VTABLE)
        self.write(bike + 0x14, '<I', mat)
        self.write(bike + 0x1C, '<I', 1)                 # bUsesCollision
        self.write(bike + 0x22, '<h', model_id)
        self.uc.mem_write(bike + 0x36, bytes([2]))        # vehicle, STATUS_PLAYER
        self.write(bike + 0x40, '<I', 0x10000002)         # bApplyGravity, bCanBeCollidedWith
        mass, = self.read(handling + 4, '<f')
        turn_mass, = self.read(handling + 0xC, '<f')
        drag, = self.read(handling + 0x10, '<f')
        com = self.read(handling + 0x14, '<3f')
        buoyancy, = self.read(handling + 0x24, '<f')
        self.write(bike + 0x8C, '<3f', mass, turn_mass, 1.0)
        self.write(bike + 0x98, '<f', f32(f32(drag / f32(1000.0)) * 0.5) if drag > f32(0.01) else drag)
        self.write(bike + 0x9C, '<f', f32(0.05))
        self.write(bike + 0xA0, '<f', buoyancy)
        self.write(bike + 0xA4, '<3f', com[0], com[1], f32(0.1))
        self.write(bike + 0x12C, '<f', 1.0)
        self.write(bike + 0x384, '<I', handling)
        self.write(bike + 0x63C, '<I', BIKE_HANDLING + 64 * handling_index)
        flags, = self.read(handling + 0xD0, '<I')
        self.write(bike + 0x38C, '<I', flags)
        self.uc.mem_write(bike + 0x424, b'\xff')             # m_autoPilot.m_vehicleRecordingId
        self.write(bike + 0x428, '<2I', 0x30 | 0x80, 0)      # bEngineOn, bIsHandbrakeOn, bFreebies
        self.write(bike + 0x458, '<f', 1.0)
        self.uc.mem_write(bike + 0x488, b'\x08')
        self.uc.mem_write(bike + 0x48B, b'\xff')
        self.uc.mem_write(bike + 0x4B4, b'\x01')             # m_nCurrentGear
        self.write(bike + 0x4C0, '<f', 1000.0)
        self.write(bike + 0x574, '<I', 0x48484848)
        self.write(bike + 0x590, '<2I', 9, 10 if bmx else 9) # m_nVehicleType BIKE, m_nVehicleSubType
        if bmx:
            # CBmx::CBmx (0x6BF820): the wheel base from the wheel frames.
            front, rear = frames['wheel_front'][1], frames['wheel_rear'][1]
            distance = f32(front - rear)
            self.write(bike + 0x82C, '<2f', distance, f32(front / distance))
        clump = self.alloc(bytes(0x40))
        self.write(bike + 0x18, '<I', clump)
        nodes = {2: 'forks_front', 3: 'forks_rear', 4: 'wheel_front', 5: 'wheel_rear'}
        for slot, name in nodes.items():
            if name in frames:
                self.write(bike + 0x5A0 + 4 * slot, '<I', self.frame_matrix(frames[name]))
        self.write(bike + 0x710, '<8f', *([1.0] * 8))        # ratios, history
        self.write(bike + 0x740, '<f', 20.0)                 # m_fBrakeCount
        self.write(bike + 0x794, '<f', 1.0)                  # m_fExtraTractionMult
        self.write(bike + 0x7AC, '<f', 1.0)                  # m_fTyreTemp
        # m_fSteerAngleTan (0x6BF59E): fptan of the steer angle in radians (x87 at 24 bits).
        radians = f32(vehicle['bikeSteerAngle'] * struct.unpack('<f', struct.pack('<I', 0x3C8EFA35))[0])
        self.write(bike + 0x7A4, '<f', f32(math.tan(radians)))
        # The colmodel's lines as CBike::CBike allocates them (0x6BF748).
        coldata, = self.read(colmodel + 0x2C, '<I')
        lines = self.alloc(bytes(0x80))
        self.uc.mem_write(coldata + 6, b'\x04')
        self.write(coldata + 0x10, '<I', lines)
        self.write(lines + 0x28, '<I', 0x47C34FFF)
        self.write(lines + 8, '<I', 0x47C34FFF)
        # The rider: the player ped in the front seat, ms_colModelPed1, an animation clump.
        self.ped_col_model()
        self.driver = self.alloc(bytes(0x7A0))
        self.write(self.driver + 0x22, '<h', base.PED_MODEL)
        self.uc.mem_write(self.driver + 0x36, b'\x03')
        self.write(self.driver + 0x530, '<i', 50)            # PEDSTATE_DRIVING
        self.write(self.driver + 0x598, '<i', 0)             # player 1
        self.write(self.driver + 0x47C, '<I', self.alloc(bytes(0x400)))
        self.clump = self.alloc(bytes(0x40))
        self.write(self.driver + 0x18, '<I', self.clump)
        self.write(bike + 0x460, '<I', self.driver)
        self.write(0xB7CD98, '<I', self.driver)              # CWorld::Players[0].m_pPed
        self.associations = {}
        for anim in (ANIM_BIKE_FWD, ANIM_BIKE_STILL, ANIM_BUNNY_HOP, ANIM_PEDAL, ANIM_SPRINT):
            association = self.alloc(bytes(0x40))
            hierarchy = self.alloc(bytes(0x20))
            self.write(hierarchy + 0x10, '<f', f32(ANIM_TOTALS.get(anim, 1.0)))
            self.write(association + 0x14, '<I', hierarchy)
            self.write(association + 0x24, '<f', 1.0)
            self.associations[anim] = association
        self.pad_memory = self.alloc(bytes(0x200))
        self.car = bike
        self.call(SETUP_SUSPENSION_LINES, ecx=bike)
        return bike

    def set_bmx(self, values):
        """The rider of a BMX frame: sprint results, energy, buttons and animation blends."""
        self.bmx = values
        self.write(self.sprint_values, '<2f', values['r1'], values['r2'])
        player, = self.read(self.driver + 0x480, '<I')
        self.write(player + 0x18, '<f', values['energy'])
        self.write(self.pad_memory + 8, '<h', values['ls1'])
        self.write(self.pad_memory + 0x38, '<h', values['ls1before'])
        self.write(self.associations[ANIM_BUNNY_HOP] + 0x18, '<f', values['hop'])
        self.write(self.associations[ANIM_PEDAL] + 0x18, '<2f', values['pedal'][0], 0)
        self.write(self.associations[ANIM_PEDAL] + 0x20, '<f', values['pedal'][1])
        self.write(self.associations[ANIM_SPRINT] + 0x18, '<f', values['sprintanim'][0])
        self.write(self.associations[ANIM_SPRINT] + 0x20, '<f', values['sprintanim'][1])

    def advance_hop(self, bike):
        """The bunny hop animation while playing: 0.05 s a frame; at its end the finish callback."""
        hop = self.associations[ANIM_BUNNY_HOP]
        flags, = self.read(hop + 0x2E, '<H')
        if not flags & 1:
            return 0
        time, = self.read(hop + 0x20, '<f')
        time = f32(time + f32(0.05))
        self.write(hop + 0x20, '<f', time)
        if time < f32(ANIM_TOTALS[ANIM_BUNNY_HOP]):
            return 0
        self.write(hop + 0x2E, '<H', flags & ~1)
        self.call_cdecl(LAUNCH_BUNNY_HOP, hop, bike)
        return 1

    def call_cdecl(self, address, *args):
        from prepare_collision_oracle import STACK
        from unicorn.x86_const import UC_X86_REG_FPCW
        self.uc.mem_write(STACK, struct.pack(f'<{1 + len(args)}I', RETURN, *args))
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        self.uc.emu_start(address, RETURN, count=50_000_000)

    def set_anims(self, fwd, still):
        if fwd is not None:
            self.write(self.associations[ANIM_BIKE_FWD] + 0x18, '<f', fwd[0])
            self.write(self.associations[ANIM_BIKE_FWD] + 0x20, '<f', fwd[1])
        if still is not None:
            self.write(self.associations[ANIM_BIKE_STILL] + 0x18, '<f', still)

    def state(self, bike):
        index = lambda p: self.buildings.index(p) if p in self.buildings else (-1 if p == 0 else -9)
        mat, = self.read(bike + 0x14, '<I')
        values = [hexes(self.read(mat, '<3f4x3f4x3f4x3f')), hexes(self.read(bike + 0x44, '<12f')),
                  hexes(self.read(bike + 0xA4, '<3f'))]
        values.append(' '.join(f'{v:08x}' for v in (self.read(bike + 0x1C, '<I')[0], self.read(bike + 0x40, '<I')[0],
                                                     *self.read(bike + 0x428, '<2I'))))
        values.append(hexes(self.read(bike + 0x710, '<12f')))
        for i in range(4):
            point = self.read(bike + 0x660 + 0x2C * i, '<3f4x3f4x6B2xf')
            values.append(hexes(point[:6]) + ' ' + ' '.join(map(str, point[6:12])) + ' ' + hexes(point[12:]))
        values.append(hexes(self.read(bike + 0x750, '<6f')))
        values.append(' '.join(map(str, self.read(bike + 0x80C, '<2I'))))
        values.append(hexes(self.read(bike + 0x494, '<4f') + self.read(bike + 0x58C, '<f')))
        gear, = self.read(bike + 0x4B4, '<B')
        values.append(f'{gear} ' + hexes(self.read(bike + 0x4B8, '<f')))
        values.append(' '.join(map(str, self.read(bike + 0x804, '<3B'))) + ' ' + str(self.read(bike + 0xB8, '<B')[0]))
        values.append(str(self.read(bike + 0xB9, '<B')[0]) + ' ' +
                      ' '.join(str(index(p)) for p in self.read(bike + 0xBC, '<6I')))
        values.append(str(self.read(bike + 0x3C, '<I')[0]) + ' ' + hexes(self.read(bike + 0xD8, '<f')) + ' ' +
                      str(index(self.read(bike + 0xDC, '<I')[0])) + ' ' + str(self.read(bike + 0xF8, '<H')[0]))
        values.append(hexes(self.read(bike + 0xE0, '<6f') + self.read(bike + 0xD4, '<f')))
        values.append(f"{self.read(bike + 0xBA, '<B')[0]} {index(self.read(bike + 0x48C, '<I')[0])}")
        values.append(' '.join(map(str, self.read(bike + 0x744, '<2I') + self.read(bike + 0x74E, '<2B') +
                                   self.read(bike + 0x574, '<4B'))))
        values.append(hexes(self.read(bike + 0x644, '<6f')) + ' ' + str(self.read(bike + 0x614, '<B')[0]))
        values.append(hexes(self.read(bike + 0x618, '<6f')))
        values.append(hexes(self.read(bike + 0x7AC, '<f')) + ' ' + str(self.read(bike + 0x7A8, '<H')[0]) + ' ' +
                      str(self.read(bike + 0x7B6, '<B')[0]))
        values.append(hexes(self.read(0xC1C27C, '<f')) + ' ' + ' '.join(map(str, self.read(0xC1C26C, '<2I'))) + ' ' +
                      str(self.read(0xC1CDAF, '<B')[0]))
        if self.read(bike + 0x594, '<I')[0] == 10:
            hop = self.associations[ANIM_BUNNY_HOP]
            player, = self.read(self.driver + 0x480, '<I')
            values.append(hexes(self.read(bike + 0x814, '<3f')) + ' ' + str(self.read(bike + 0x834, '<B')[0]) + ' ' +
                          str(self.read(hop + 0x2E, '<H')[0]) + ' ' + hexes(self.read(hop + 0x1C, '<3f')) + ' ' +
                          hexes(self.read(player + 0x1C, '<f')))
        return ' '.join(values)

    def model_line(self, bike):
        info, = self.read(base.MODEL_INFO_PTRS + 4 * self.read(bike + 0x22, '<h')[0], '<I')
        colmodel, = self.read(info + 0x14, '<I')
        coldata, = self.read(colmodel + 0x2C, '<I')
        lines, = self.read(coldata + 0x10, '<I')
        values = self.read(colmodel, '<10f')
        for i in range(4):
            values += self.read(lines + 0x20 * i, '<3f4x3f')
        values += self.read(bike + 0x760, '<4f') + self.read(bike + 0x770, '<8f') + self.read(bike + 0x790, '<f') + \
            self.read(bike + 0x798, '<4f')
        sphere_data, = self.read(coldata + 8, '<I')
        spheres = [self.read(sphere_data + 20 * i, '<4f') for i in range(self.read(coldata, '<h')[0])]
        return hexes(values) + ' ' + ' '.join(hexes(s) for s in spheres)

    def frame(self, bike, time_step, time_ms, frame_number, pad):
        self.write(base.TIME_STEP, '<f', time_step)
        self.write(base.TIME_MS, '<I', time_ms)
        self.write(base.FRAME_COUNTER, '<I', frame_number)
        self.uc.mem_write(base.SLOW_MOTION, b'\0')
        self.pad = pad
        bmx = self.read(bike + 0x594, '<I')[0] == 10
        self.call(BMX_PROCESS_CONTROL if bmx else BIKE_PROCESS_CONTROL, ecx=bike)
        self.trace(bike, 'control')
        self.collision_passes(bike)
        info, = self.read(base.MODEL_INFO_PTRS + 4 * self.read(bike + 0x22, '<h')[0], '<I')
        coldata, = self.read(self.read(info + 0x14, '<I')[0] + 0x2C, '<I')
        if bmx:
            self.run_fragment(*BMX_HEIGHTS, {UC_X86_REG_ESI: bike, UC_X86_REG_EBP: coldata})
            self.run_fragment(*BMX_ROTATION, {UC_X86_REG_ESI: bike, UC_X86_REG_EBP: coldata})
        else:
            self.run_fragment(*HEIGHTS, {UC_X86_REG_ESI: bike, UC_X86_REG_EBX: coldata})
            self.run_fragment(*ROTATION, {UC_X86_REG_ESI: bike, UC_X86_REG_EBX: coldata, UC_X86_REG_EBP: 0})
        self.trace(bike, 'prerender')


def collision_passes(self, car):
    """The CWorld::Process passes of VehicleOracle.frame after ProcessControl."""
    from unicorn.x86_const import UC_X86_REG_FPCW
    from prepare_collision_oracle import STACK
    self.uc.mem_write(base.NO_MORE_TORQUE, b'\0')
    if not self.safe(car):
        self.call(car_oracle.PROCESS_COLLISION, ecx=car)
    self.uc.mem_write(base.NO_MORE_TORQUE, b'\1')
    for _ in range(4):
        if not self.safe(car):
            self.call(car_oracle.PROCESS_COLLISION, ecx=car)
    if not self.safe(car):
        self.set_stuck(car)
        self.call(car_oracle.PROCESS_COLLISION, ecx=car)
        if not self.safe(car):
            self.set_stuck(car)
    self.uc.mem_write(base.SECOND_SHIFT, b'\0')
    if not self.safe(car):
        self.call(car_oracle.PROCESS_SHIFT, ecx=car)
        if not self.safe(car):
            self.set_stuck(car)
    self.uc.mem_write(base.SECOND_SHIFT, b'\1')
    if not self.safe(car):
        self.call(car_oracle.PROCESS_SHIFT, ecx=car)
        if not self.safe(car):
            self.set_stuck(car)
            if (self.read(car + 0x36, '<B')[0] & 0xF8) == 0:
                self.uc.mem_write(STACK, struct.pack('<I', RETURN))
                self.uc.reg_write(UC_X86_REG_ESP, STACK + 4)
                self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
                self.uc.reg_write(UC_X86_REG_ESI, car)
                self.uc.emu_start(base.WORLD_STUCK_DAMP[0], base.WORLD_STUCK_DAMP[1], count=1_000_000)


BikeOracle.collision_passes = collision_passes


def prepare(args):
    entities, inputs = objects_oracle.load_world(args.content)
    buildings = [e for e in entities if e['info'] is None]
    grid = {}
    for entity in buildings:
        grid.setdefault((int(entity['centre'][0] // 50), int(entity['centre'][1] // 50)), []).append(entity)
    points = car_oracle.vehicle_nodes(args.content, car_oracle.AREAS)
    vehicles = {name: vehicle_glb.load_vehicle(args.content / 'vehicles' / f'{name}.glb') for name in VEHICLES + BMXS}
    oracle = BikeOracle(args.exe)
    oracle.run_static_initialisers(args.exe)
    oracle.load_surfaces(args.content / 'data')
    oracle.load_handling(args.content / 'data')
    oracle.install_hooks()
    rng = random.Random(0x42494B45)
    mark = oracle.top
    frames = touching = walls = 0
    modes = {}
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        for scene in range(args.scenes + args.abandoned):
            oracle.top = mark
            oracle.clear_scene()
            x, y, z, heading = rng.choice(points)
            heading = f32(heading + (rng.uniform(-0.6, 0.6) if scene % 4 == 3 else 0.0))
            chosen = []
            cx, cy = int(x // 50), int(y // 50)
            for gx in range(cx - 4, cx + 5):
                for gy in range(cy - 4, cy + 5):
                    for e in grid.get((gx, gy), []):
                        if math.hypot(e['centre'][0] - x, e['centre'][1] - y) - e['col']['model']['sphereRadius'] \
                                < args.radius:
                            chosen.append(e)
            name = BMXS[(scene // 3) % len(BMXS)] if scene % 3 == 2 else VEHICLES[scene % len(VEHICLES)]
            vehicle = vehicles[name]
            index = oracle.handling_index(vehicle['handling'])
            mode = ['straight', 'turns', 'lean', 'burnout', 'random', 'random'][scene % 6]
            # The abandoned scenes (after the ridden ones, so those keep their random draws): the
            # rider leaves at some frame, the bike becomes STATUS_ABANDONED (or WRECKED) with no
            # driver, sometimes on its side stand, and rides on, falls over and goes to sleep.
            abandon = None
            if scene >= args.scenes:
                mode = 'abandon'
                abandon = (rng.randrange(25, 90), 5 if scene % 5 == 4 else 4, int(scene % 4 == 3))
            modes[mode] = modes.get(mode, 0) + 1
            fat = f32(rng.choice([1.0, 1.0, 0.75, 1.25]))
            oracle.write(FLOAT_STUB + 0x10, '<f', fat)
            out.write(f'scene {scene} {name} {index} {mode} {bits(fat):08x} {len(chosen)}\n')
            m = vehicle['model']
            fr = vehicle['frames']
            out.write(f"vehicle {vehicle['modelId']} {int(vehicle['vehicleType'] == 'bmx')} " +
                      hexes((vehicle['wheelSizeFront'], vehicle['wheelSizeRear'], vehicle['bikeSteerAngle'])) + ' ' +
                      ' '.join(hexes(fr[k]) for k in ('wheel_front', 'wheel_rear', 'forks_front', 'pedFrontSeat')) +
                      (' 1 ' + hexes(fr['forks_rear']) if 'forks_rear' in fr else ' 0 0 0 0') + ' ' +
                      hexes(m['boxMin'] + m['boxMax'] + m['sphereCentre'] + (m['sphereRadius'],)) +
                      f" {len(m['spheres'])} " + ' '.join(hexes(s['centre'] + (s['radius'],)) + ' ' +
                                                         ' '.join(map(str, s['surface'])) for s in m['spheres']) +
                      f" {len(m['vertices'])} " + ' '.join(' '.join(map(str, v)) for v in m['vertices']) +
                      f" {len(m['triangles'])} " + ' '.join(' '.join(map(str, f)) for f in m['triangles']) + '\n')
            out.write('handling ' + ' '.join(f'{w:08x}' for w in oracle.read(HANDLING + 20 + 224 * index, '<56I')) +
                      ' ' + ' '.join(f'{w:08x}' for w in oracle.read(BIKE_HANDLING + 64 * index, '<16I')) + '\n')
            # Statics a new VehiclePhysicsWorld starts from.
            oracle.uc.mem_write(0xC1CDAF, b'\0')
            oracle.uc.mem_write(0xC1C26C, bytes(8))
            oracle.uc.mem_write(0xC1C27C, bytes(4))
            oracle.uc.mem_write(0xC1C280, bytes(32 * 0x2C))
            oracle.uc.mem_write(base.NO_MORE_TORQUE, b'\0')
            for e in chosen:
                oracle.add_building(e)
                out.write(f"building {e['col']['file']} {e['col']['name']} {int(e['uses'])} " +
                          ' '.join(f'{bits(v):08x}' for row in e['matrix'] for v in row) + '\n')
            drop = rng.uniform(0.4, 0.9) if scene % 5 else rng.uniform(1.2, 2.5)
            position = (f32(x), f32(y), f32(z + drop))
            bike = oracle.create_bike(vehicle, index, position, heading)
            if scene % 4 == 1:
                speed = rng.uniform(0.2, 0.6)
                oracle.write(bike + 0x44, '<3f', f32(-math.sin(heading) * speed), f32(math.cos(heading) * speed), 0.0)
            out.write('bike ' + hexes(position + (heading,)) + ' ' + hexes(oracle.read(bike + 0x44, '<3f')) + '\n')
            out.write('setup ' + oracle.state(bike) + '\n')
            out.write('lines ' + oracle.model_line(bike) + '\n')
            base_step = rng.choice([1.0, 1.0, 1.0, 0.5, 1.6666666, 2.0])
            time_ms = rng.randrange(0, 1 << 30)
            program = scene_inputs(rng, 'turns' if abandon and scene % 2 else 'straight' if abandon else mode,
                                   args.frames)
            riders = bmx_inputs(rng, args.frames) if vehicle['vehicleType'] == 'bmx' else None
            fwd_state, still_state = (f32(0.0), f32(0.0)), f32(0.0)
            oracle.set_anims(fwd_state, still_state)
            for frame in range(args.frames):
                time_step = f32(base_step * (rng.uniform(0.8, 1.2) if frame % 7 == 3 else 1.0))
                time_ms = (time_ms + int(time_step * 20)) & 0xFFFFFFFF
                lr, ud, accelerate, brake, handbrake, fwd, still = program[frame]
                if fwd is not None:
                    fwd_state = fwd
                if still is not None:
                    still_state = still
                oracle.set_anims(fwd_state, still_state)
                rider_text = ''
                if riders:
                    r = riders[frame]
                    oracle.set_bmx(r)
                    launched = oracle.advance_hop(bike)
                    rider_text = ' ' + ' '.join(f'{bits(v):08x}' for v in (r['r1'], r['r2'], r['energy'], r['hop'],
                                                                         *r['pedal'], *r['sprintanim'])) + \
                        f" {r['sprint']} {r['ls1']} {r['ls1before']} {launched}"
                pad = {'lr': lr & 0xFFFF, 'ud': ud & 0xFFFF, 'accelerate': accelerate, 'brake': brake,
                       'handbrake': handbrake}
                if abandon and frame == abandon[0]:
                    status, stand = abandon[1], abandon[2]
                    oracle.uc.mem_write(bike + 0x36, bytes([2 | (status << 3)]))
                    oracle.write(bike + 0x460, '<I', 0)
                    if stand:
                        oracle.uc.mem_write(bike + 0x614, bytes([oracle.read(bike + 0x614, '<B')[0] | 0x10]))
                    out.write(f'abandon {status} {stand}\n')
                oracle.tracing = args.trace == f'{scene}:{frame}'
                oracle.frame(bike, time_step, time_ms, frame, pad)
                state = oracle.state(bike)
                frames += 1
                touching += any(v < 1.0 for v in oracle.read(bike + 0x720, '<4f'))
                walls += bool(oracle.read(bike + 0x1C, '<I')[0] & 0x1000)
                out.write(f'step {bits(time_step):08x} {time_ms} {lr} {ud} {accelerate} {brake} {handbrake} '
                          f'{bits(fwd_state[0]):08x} {bits(fwd_state[1]):08x} {bits(still_state):08x}{rider_text} '
                          f'= {state}\n')
    identity = {'executable_sha256': base.EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'scenes': args.scenes,
                'abandoned_scenes': args.abandoned,
                'frames': frames, 'frames_with_wheels_on_ground': touching, 'frames_hitting_walls': walls,
                'modes': modes, 'rand_calls': oracle.rand_calls, 'vehicles': VEHICLES,
                'inputs_sha256': {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in inputs[:4]},
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'state_fields': STATE_FIELDS,
                'method': 'Unicorn x86, x87 PC=24; original CBike::ProcessControl, ProcessCollision, ProcessShift, '
                          'SetupSuspensionLines and the physics parts of CBike::PreRender with every routine they '
                          'reach, services in SKIPS replaced'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{args.scenes} scenes, {frames} frames, {touching} with wheels on the ground, {walls} hitting walls, '
          f'rand calls {oracle.rand_calls}, modes {modes}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--scenes', type=int, default=48)
    parser.add_argument('--frames', type=int, default=200)
    parser.add_argument('--abandoned', type=int, default=16, help='scenes whose rider leaves the bike')
    parser.add_argument('--radius', type=float, default=110.0)
    parser.add_argument('--trace', default='', help='scene:frame whose stages are printed')
    prepare(parser.parse_args())
