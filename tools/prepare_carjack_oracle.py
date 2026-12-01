"""Run the 1.0 US door choice of car entering in Unicorn and write a fixture for tests/carjack_comparison.cpp.

These run unmodified: CCarEnterExit::GetNearestCarDoor (0x6528F0), IsRoomForPedToLeaveCar
(0x6504C0), GetPositionToOpenCarDoor (0x64E740) with CVehicleAnimGroup::ComputeAnimDoorOffsets
(0x6E3D10, its offsets preset so that no anim is read), IsCarDoorInUse (0x64EC90),
IsCarSlowJackRequired (0x64EF70), ComputeSlowJackedPed (0x64F070),
ComputePassengerIndexFromCarDoor (0x64F1E0), ComputeTargetDoorToExit (0x64F110),
MakeUndraggedPassengerPedsLeaveCar (0x64F540), CVehicleAnimGroup::GetGroup (0x6E3B00) and the
two ComputeAnimID of the slow pull-out (0x648100, 0x648330), CCarEnterExit::IsPlayerToQuitCarEnter
(0x64F240) with CGeneral::GetRadianAngleBetweenPoints (0x53CBE0), and, on its own "pathblock" lines,
CCarEnterExit::IsPathToDoorBlockedByVehicleCollisionModel (0x651210, with CMatrix::Invert,
CVector::FromMultiply and CCollision::TestLineSphere as original code; CEntity::GetColModel 0x535300
returns a fake collision model whose spheres are the case's).

Substituted elsewhere, each answering from the case's script in call order and recording its arguments:
CWorld::GetIsLineOfSightClear (0x56A490), CWorld::TestSphereAgainstWorld (0x569E20),
CWorld::ProcessVerticalLine (0x5674E0), CCarEnterExit::IsPathToDoorBlockedByVehicleCollisionModel
(0x651210), CPedGroups::AreInSameGroup (0x5F7F40, the case's flag of the other ped), and in
MakeUndraggedPassengerPedsLeaveCar the event's constructor (0x4AEAC0, records the door),
CEventGroup::Add (0x4AB420) and the event's destructor (0x4AEB90). The vehicle, its model info,
handling, matrix and occupants are written as fake objects at the offsets the code reads; the
vtable entry +0xD4 (GetHeightAboveRoad) is a two-instruction stub returning the case's height.
For IsPlayerToQuitCarEnter, CPlayerPed::GetPadFromPlayer (0x609560) returns a fake pad, the pad's
GetPedWalkUpDown (0x53FD30), GetPedWalkLeftRight (0x53FC90) and MeleeAttackJustDown (0x540390)
return the case's values (MeleeAttackJustDown records that it was asked), and the subtask's
GetTaskType (vtable +0x10) is a hooked RET returning the case's type.

Only generated data is written; no executable bytes are stored. Needs unicorn.

Usage: python tools/prepare_carjack_oracle.py <gta_sa.exe> <fixture.txt> [--seed N] [--cases N]
"""
import argparse
import hashlib
import math
from pathlib import Path
import random
import struct

from exe_disasm import Image
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_FPCW

EXE_HASH = '237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059'
RETURN, STACK, SCRATCH = 0x3000000, 0x20F0000, 0x3080000

NEAREST, ROOM, POSITION = 0x6528F0, 0x6504C0, 0x64E740
IN_USE, SLOW_JACK, JACKED_PED, PASSENGER_INDEX, EXIT_DOOR, UNDRAGGED = (0x64EC90, 0x64EF70, 0x64F070, 0x64F1E0,
                                                                        0x64F110, 0x64F540)
GET_GROUP, DRAG_ANIM, DRAGGED_ANIM = 0x6E3B00, 0x648100, 0x648330
LOS, SPHERE, VERTICAL, PATH_BLOCKED, SAME_GROUP = 0x56A490, 0x569E20, 0x5674E0, 0x651210, 0x5F7F40
EVENT_CTOR, EVENT_ADD, EVENT_DTOR = 0x4AEAC0, 0x4AB420, 0x4AEB90
QUIT, PAD_FROM_PLAYER, WALK_UP_DOWN, WALK_LEFT_RIGHT, MELEE_JUST_DOWN = 0x64F240, 0x609560, 0x53FD30, 0x53FC90, 0x540390
TIME_MS, CAMERA_ORIENTATION = 0xB7CB84, 0xB6F178

MODEL_INFOS, ANIM_GROUPS = 0xA9B0C8, 0xC1CDC0
VEHICLE, VTABLE, HEIGHT_STUB, HEIGHT = SCRATCH + 0x1000, SCRATCH + 0x2000, SCRATCH + 0x2400, SCRATCH + 0x2480
MATRIX, HANDLING, MODEL_INFO, STRUCT = SCRATCH + 0x2800, SCRATCH + 0x2900, SCRATCH + 0x2A00, SCRATCH + 0x2C00
PED, PED_MATRIX, OCCUPANTS, ATTACHED, OTHER = (SCRATCH + 0x3000, SCRATCH + 0x3800, SCRATCH + 0x4000, SCRATCH + 0x8000,
                                               SCRATCH + 0x8400)
OUT, TASK, EVENT = SCRATCH + 0x9000, SCRATCH + 0x9100, SCRATCH + 0x9200
GET_COL_MODEL = 0x535300
COL_MODEL, COL_DATA, COL_SPHERES, DOOR_POINT = SCRATCH + 0xA000, SCRATCH + 0xA100, SCRATCH + 0xA200, SCRATCH + 0xA800
PAD, SUBTASK, SUBTASK_VTABLE, TYPE_STUB = SCRATCH + 0x9400, SCRATCH + 0x9600, SCRATCH + 0x9700, SCRATCH + 0x9800
VEHICLE_COL_MODEL = SCRATCH + 0xE000  # past the occupants; the model info's col model: CBike::GetCorrectedWorldDoorPosition reads its box
OCCUPANT_SIZE = 0x1000
MODEL = 400


def bits(value):
    return struct.unpack('<i', struct.pack('<f', value))[0]


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


class Oracle:
    def __init__(self, executable):
        if hashlib.sha256(executable.read_bytes()).hexdigest() != EXE_HASH:
            raise ValueError('Executable bytes differ from the reviewed 1.0 US image')
        image = Image(executable)
        self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        self.uc.mem_map(0, 0x1000)  # fs:[0], the exception list of MakeUndraggedPassengerPedsLeaveCar
        self.uc.mem_map(0x400000, 0x1200000)
        self.uc.mem_map(0x2000000, 0x100000)
        self.uc.mem_map(RETURN, 0x100000)
        for va, size, raw in image.sections:
            self.uc.mem_write(va, image.data[raw:raw + size])
        self.uc.mem_write(RETURN, b'\xC3' * 0x100)
        # FLD dword [HEIGHT]; RET: the vehicle's GetHeightAboveRoad.
        self.uc.mem_write(HEIGHT_STUB, b'\xD9\x05' + struct.pack('<I', HEIGHT) + b'\xC3')
        self.stubs = {LOS: self.los, SPHERE: self.sphere, VERTICAL: self.vertical, PATH_BLOCKED: self.path,
                      SAME_GROUP: self.same_group, EVENT_CTOR: self.event_ctor,
                      EVENT_ADD: lambda uc: self.ret(uc, 1, 8), EVENT_DTOR: lambda uc: self.ret(uc, 0),
                      PAD_FROM_PLAYER: lambda uc: self.ret(uc, PAD),
                      WALK_UP_DOWN: lambda uc: self.ret(uc, self.pad[0] & 0xFFFF),
                      WALK_LEFT_RIGHT: lambda uc: self.ret(uc, self.pad[1] & 0xFFFF),
                      MELEE_JUST_DOWN: self.melee, TYPE_STUB: lambda uc: self.ret(uc, self.subtask_type),
                      GET_COL_MODEL: self.col_model}
        self.real_path = False  # pathblock lines run IsPathToDoorBlockedByVehicleCollisionModel itself
        self.uc.mem_write(TYPE_STUB, b'\xC3')
        self.subtask_type = -1
        self.pad = (0, 0, 0)
        self.melee_asked = False
        for address in self.stubs:
            self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=address, end=address)
        self.script = None
        self.calls = []

    def read(self, address, fmt):
        return struct.unpack(fmt, self.uc.mem_read(address, struct.calcsize(fmt)))

    def write(self, address, fmt, *values):
        self.uc.mem_write(address, struct.pack(fmt, *values))

    def dispatch(self, uc, address, size, _):
        self.stubs[address](uc)

    def ret(self, uc, value, pop=0):
        sp = uc.reg_read(UC_X86_REG_ESP)
        uc.reg_write(UC_X86_REG_EAX, value & 0xFFFFFFFF)
        uc.reg_write(UC_X86_REG_EIP, struct.unpack('<I', uc.mem_read(sp, 4))[0])
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)

    def arg(self, uc, index):
        sp = uc.reg_read(UC_X86_REG_ESP)
        return struct.unpack('<I', uc.mem_read(sp + 4 + 4 * index, 4))[0]

    def vec(self, address):
        return list(self.read(address, '<3i'))

    def next(self, kind, default):
        queue = self.script[kind]
        return queue.pop(0) if queue else default

    # CWorld::GetIsLineOfSightClear(a, b, buildings, vehicles, peds, objects, dummies, seeThrough, camera)
    def los(self, uc):
        flags = [self.arg(uc, i) & 0xFF for i in range(2, 9)]
        self.calls.append(['los'] + self.vec(self.arg(uc, 0)) + self.vec(self.arg(uc, 1)) + flags)
        self.ret(uc, int(self.next('los', 1)))

    # CWorld::TestSphereAgainstWorld(CVector centre, radius, ignore, buildings, vehicles, peds, objects, dummies, camera)
    def sphere(self, uc):
        centre = [self.arg(uc, i) for i in range(3)]
        centre = [struct.unpack('<i', struct.pack('<I', v))[0] for v in centre]
        radius = struct.unpack('<i', struct.pack('<I', self.arg(uc, 3)))[0]
        ignore = self.arg(uc, 4)
        flags = [self.arg(uc, i) & 0xFF for i in range(5, 11)]
        self.calls.append(['sph'] + centre + [radius, int(ignore == VEHICLE)] + flags)
        kind, model = self.next('sph', (0, 0))
        if kind == 0:
            self.ret(uc, 0)
        elif kind == 1:
            self.write(OTHER + 0x22, '<h', model)
            self.ret(uc, OTHER)
        else:
            self.ret(uc, ATTACHED)

    # CWorld::ProcessVerticalLine(point, z, colPoint, entity, buildings, vehicles, peds, objects, dummies, seeThrough, camera)
    def vertical(self, uc):
        z = struct.unpack('<i', struct.pack('<I', self.arg(uc, 1)))[0]
        flags = [self.arg(uc, i) & 0xFF for i in range(4, 11)]
        self.calls.append(['ver'] + self.vec(self.arg(uc, 0)) + [z] + flags)
        hit, at = self.next('ver', (1, 0.0))
        if hit:
            self.write(self.arg(uc, 2) + 8, '<f', at)
        self.ret(uc, hit)

    def col_model(self, uc):
        if self.real_path:
            self.ret(uc, COL_MODEL)  # otherwise the original runs

    def path_blocked(self, matrix, model, spheres, ped, door):
        self.uc.mem_write(VEHICLE, b'\0' * 0x800)
        self.write(VEHICLE + 0x14, '<I', MATRIX)
        self.uc.mem_write(MATRIX, b'\0' * 0x48)
        self.write(MATRIX, '<3f', *matrix[0:3])
        self.write(MATRIX + 0x10, '<3f', *matrix[3:6])
        self.write(MATRIX + 0x20, '<3f', *matrix[6:9])
        self.write(MATRIX + 0x30, '<3f', *matrix[9:12])
        self.write(VEHICLE + 0x22, '<h', model)
        self.uc.mem_write(COL_MODEL, b'\0' * 0x40)
        self.write(COL_MODEL + 0x2C, '<I', COL_DATA)
        self.uc.mem_write(COL_DATA, b'\0' * 0x30)
        self.write(COL_DATA, '<h', len(spheres))
        self.write(COL_DATA + 0x8, '<I', COL_SPHERES)
        for index, sphere in enumerate(spheres):
            self.write(COL_SPHERES + index * 0x14, '<4fI', *sphere, 0xFF000000)
        self.set_ped(*ped)
        self.write(DOOR_POINT, '<3f', *door)
        self.real_path = True
        try:
            return int(self.call(PATH_BLOCKED, PED, VEHICLE, DOOR_POINT) & 0xFF != 0)
        finally:
            self.real_path = False

    def path(self, uc):
        if self.real_path:
            return  # the original runs
        self.calls.append(['path'] + self.vec(self.arg(uc, 2)))
        self.ret(uc, int(self.next('path', 0)))

    def same_group(self, uc):
        a, b = self.arg(uc, 0), self.arg(uc, 1)
        other = b if a == PED else a
        self.ret(uc, self.read(other + 0x900, '<B')[0] if other != PED else 1)

    def event_ctor(self, uc):  # thiscall (jacker, vehicle, door)
        self.calls.append(['event', self.arg(uc, 2)])
        self.ret(uc, uc.reg_read(UC_X86_REG_ECX), 12)

    def melee(self, uc):  # thiscall (checkAllButtons)
        self.melee_asked = True
        self.ret(uc, self.pad[2] & 0xFF, 4)

    def quit(self, q):
        self.uc.mem_write(VEHICLE, b'\0' * 0x800)
        self.write(VEHICLE + 0x14, '<I', MATRIX)
        m = q['matrix']
        self.write(MATRIX, '<3f', *m[0:3])
        self.write(MATRIX + 0x10, '<3f', *m[3:6])
        self.write(MATRIX + 0x20, '<3f', *m[6:9])
        self.write(MATRIX + 0x30, '<3f', *m[9:12])
        self.write(VEHICLE + 0x490, '<I', OTHER if q['fire'] else 0)
        self.uc.mem_write(PED, b'\0' * 0x910)
        self.write(PED + 0x14, '<I', PED_MATRIX)
        self.write(PED_MATRIX + 0x30, '<3f', *q['ped'])
        self.write(PED + 0x558, '<f', q['rotation'])
        self.uc.mem_write(PAD, b'\0' * 0x140)
        self.write(PAD + 0x10E, '<h', q['disable'])
        self.write(SUBTASK, '<I', SUBTASK_VTABLE)
        self.write(SUBTASK_VTABLE + 0x10, '<I', TYPE_STUB)
        self.subtask_type = q['type']  # read by GetTaskType's hook (code rewritten per case stays cached)
        self.write(TIME_MS, '<i', q['time'])
        self.write(CAMERA_ORIENTATION, '<f', q['camera'])
        self.pad = (q['upDown'], q['leftRight'], q['melee'])
        self.melee_asked = False
        result = self.call(QUIT, PED, VEHICLE, q['start'], SUBTASK if q['type'] >= 0 else 0) & 0xFF
        return int(result != 0), int(self.melee_asked)

    def call(self, address, *args, ecx=0):
        self.uc.mem_write(STACK, struct.pack('<' + 'I' * (len(args) + 1), RETURN, *(a & 0xFFFFFFFF for a in args)))
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        self.uc.reg_write(UC_X86_REG_ECX, ecx)
        self.uc.reg_write(UC_X86_REG_EAX, 0)
        self.uc.emu_start(address, RETURN, count=5_000_000)
        if self.uc.reg_read(UC_X86_REG_EIP) != RETURN:
            raise RuntimeError(f'{address:#x} did not return')
        return self.uc.reg_read(UC_X86_REG_EAX)

    # --- the fake vehicle ---------------------------------------------------------------------
    def set_vehicle(self, v):
        self.uc.mem_write(VEHICLE, b'\0' * 0x800)
        self.write(VEHICLE, '<I', VTABLE)
        self.write(VTABLE + 0xD4, '<I', HEIGHT_STUB)
        self.write(HEIGHT, '<f', v['height'])
        self.write(VEHICLE + 0x14, '<I', MATRIX)
        m = v['matrix']
        self.write(MATRIX, '<3f', *m[0:3])
        self.write(MATRIX + 0x10, '<3f', *m[3:6])
        self.write(MATRIX + 0x20, '<3f', *m[6:9])
        self.write(MATRIX + 0x30, '<3f', *m[9:12])
        self.write(VEHICLE + 0x22, '<h', v['model'])
        self.write(VEHICLE + 0xFC, '<I', ATTACHED)
        self.write(VEHICLE + 0x384, '<I', HANDLING)
        self.write(HANDLING + 0xCC, '<I', v['flags'])
        self.write(HANDLING + 0xD4, '<f', v['seatOffset'])
        self.write(HANDLING + 0xDE, '<B', v['animGroup'])
        self.write(VEHICLE + 0x429, '<B', (2 if v['bus'] else 0) | (8 if v['low'] else 0))
        self.write(VEHICLE + 0x486, '<BB', v['gettingIn'], v['gettingOut'])
        self.write(VEHICLE + 0x488, '<B', v['maxPassengers'])
        self.write(VEHICLE + 0x4A4, '<B', v['createdBy'])
        self.write(VEHICLE + 0x4C8, '<I', OTHER if v['towing'] else 0)
        self.write(VEHICLE + 0x590, '<ii', v['type'], v['subType'])
        self.write(VEHICLE + 0x668, '<I', OTHER if v['rfNode'] else 0)
        self.write(VEHICLE + 0x670, '<I', OTHER if v['lfNode'] else 0)
        self.write(MODEL_INFOS + 4 * v['model'], '<I', MODEL_INFO)
        self.write(MODEL_INFO + 0x3C, '<i', v['modelInfoType'])
        self.write(MODEL_INFO + 0x5C, '<I', STRUCT)
        self.write(MODEL_INFO + 0x14, '<I', VEHICLE_COL_MODEL)
        self.write(VEHICLE_COL_MODEL + 0xC, '<3f', *v['boxMax'])
        front = STRUCT if v['modelInfoType'] == 5 else STRUCT + 0x30
        self.write(STRUCT + 0x3C, '<3f', *v['back'])
        self.write(front, '<3f', *v['front'])
        group = ANIM_GROUPS + v['animGroup'] * 0x94
        for kind in range(3):
            self.write(group + 0x40 + kind * 0xC, '<3f', *v['offsets'][kind])
        for seat in range(9):  # the driver, then the passengers
            occupant = v['occupants'][seat]
            ped = OCCUPANTS + seat * OCCUPANT_SIZE
            self.uc.mem_write(ped, b'\0' * 0x910)
            self.write(ped + 0x46C, '<I', 0x20000000 if occupant[1] else 0)
            self.write(ped + 0x470, '<I', 0x800000 if occupant[3] else 0)
            self.write(ped + 0x47C, '<I', OUT)
            self.write(ped + 0x900, '<B', occupant[2])
            self.write(VEHICLE + 0x460 + 4 * seat, '<I', ped if occupant[0] else 0)

    def set_ped(self, x, y, z):
        self.uc.mem_write(PED, b'\0' * 0x910)
        self.write(PED + 0x14, '<I', PED_MATRIX)
        self.write(PED_MATRIX + 0x30, '<3f', x, y, z)
        self.write(PED + 0x598, '<i', 4)


def random_vehicle(rng):
    heading = rng.uniform(-3.5, 3.5)
    tilt = rng.random()
    if tilt < 0.75:
        right = [math.cos(heading), math.sin(heading), 0.0]
        forward = [-math.sin(heading), math.cos(heading), 0.0]
        up = [0.0, 0.0, 1.0]
    else:  # rolled or upside down
        roll = rng.uniform(-3.2, 3.2)
        c, s = math.cos(roll), math.sin(roll)
        forward = [-math.sin(heading), math.cos(heading), 0.0]
        side = [math.cos(heading), math.sin(heading), 0.0]
        right = [side[0] * c, side[1] * c, -s]
        up = [side[0] * s, side[1] * s, c]
    position = [rng.uniform(-3000, 3000), rng.uniform(-3000, 3000), rng.uniform(-10, 200)]
    matrix = [f32(v) for v in right + forward + up + position]
    kind = rng.random()
    vtype = 0 if kind < 0.8 else rng.choice([5, 6, 9, 0])
    sub = rng.choice([0, 0, 0, 0, 1, 2, 4, 10]) if vtype == 0 else (10 if vtype == 9 and rng.random() < 0.5 else 0)
    flags = 0
    for bit in (8, 0x200, 0x8000, 2, 1):
        if rng.random() < 0.15:
            flags |= bit
    occupants = []
    for seat in range(9):
        present = int(rng.random() < (0.7 if seat == 0 else 0.35))
        occupants.append([present, int(rng.random() < 0.12), int(rng.random() < 0.12), int(rng.random() < 0.1)])
    return {
        'matrix': matrix, 'model': rng.choice([MODEL, MODEL, 0x241, 0x1CC, 0x21B, 0x1BF, 0x1A1]),
        'type': vtype, 'subType': sub, 'modelInfoType': rng.choice([0, 0, 0, 5]),
        'front': [f32(rng.uniform(0.2, 0.7)), f32(rng.uniform(-0.6, 0.6)), f32(rng.uniform(-0.3, 0.5))],
        'back': [f32(rng.uniform(0.2, 0.7)), f32(rng.uniform(-1.6, -0.4)), f32(rng.uniform(-0.3, 0.5))],
        'flags': flags, 'animGroup': rng.choice([0, 0, 1, 13, 15, 16, 19, 24, 0x65 & 0x1F]),
        'seatOffset': f32(rng.choice([0.0, rng.uniform(0.0, 0.5)])),
        'offsets': [[f32(rng.uniform(0.5, 1.2)), f32(rng.uniform(-0.6, 0.6)), f32(rng.uniform(-0.5, 0.0))]
                    for _ in range(3)],
        'height': f32(rng.uniform(0.2, 1.5)), 'bus': int(rng.random() < 0.1), 'low': int(rng.random() < 0.1),
        'gettingIn': rng.choice([0, 0, 0, 1, 2, 4, 8, 5]), 'gettingOut': rng.choice([0, 0, 0, 1, 4, 8]),
        'createdBy': rng.choice([1, 1, 2]), 'towing': int(rng.random() < 0.1),
        'lfNode': int(rng.random() < 0.85), 'rfNode': int(rng.random() < 0.85),
        'maxPassengers': rng.choice([0, 1, 3, 3, 8]), 'occupants': occupants,
        'boxMax': [f32(rng.uniform(0.2, 1.0)), f32(rng.uniform(0.6, 1.4)), f32(rng.uniform(0.3, 1.3))],
    }


def vehicle_numbers(v):
    out = [bits(x) for x in v['matrix']]
    out += [v['model'], v['type'], v['subType'], v['modelInfoType']]
    out += [bits(x) for x in v['front'] + v['back']]
    out += [v['flags'], v['animGroup'], bits(v['seatOffset'])]
    for o in v['offsets']:
        out += [bits(x) for x in o]
    out += [bits(v['height']), v['bus'], v['low'], v['gettingIn'], v['gettingOut'], v['createdBy'], v['towing'],
            v['lfNode'], v['rfNode'], v['maxPassengers']]
    for occupant in v['occupants']:
        out += occupant
    out += [bits(x) for x in v['boxMax']]
    return out


def random_script(rng, door_z):
    script = {'los': [], 'sph': [], 'ver': [], 'path': []}
    for _ in range(12):
        script['los'].append(int(rng.random() < 0.8))
        roll = rng.random()
        script['sph'].append((0, 0) if roll < 0.7 else (1, rng.choice([0x260, 400, 401])) if roll < 0.9 else (2, 0))
        hit = int(rng.random() < 0.8)
        z = f32(rng.choice([0.0, door_z + rng.uniform(-3, 3), door_z + rng.uniform(0, 0.7), door_z - 1.0]))
        script['ver'].append((hit, z))
        script['path'].append(int(rng.random() < 0.3))
    return script


def script_numbers(script):
    out = list(script['los'])
    for kind, model in script['sph']:
        out += [kind, model]
    for hit, z in script['ver']:
        out += [hit, bits(z)]
    out += script['path']
    return out


QUIT_TYPES = [-1, 800, 200, 0x2CB, 0x32A, 0x2C0, 0xCB, 0xD0, 0x321, 0x322, 0x323, 0x324, 0x325, 0x326, 0x327,
              0x328, 0x329, 0x32C, 0x32D, 0x330, 0x331, 0x334, 0x33D, 0x33E, 0x2BC]


def random_quit(rng):
    heading = rng.uniform(-math.pi, math.pi)
    c, s = math.cos(heading), math.sin(heading)
    right, forward, up = [c, s, 0.0], [-s, c, 0.0], [0.0, 0.0, 1.0]
    if rng.random() < 0.25:  # on its roof or its side: roll about the forward axis
        roll = rng.choice([math.pi, rng.uniform(-math.pi, math.pi)])
        cr, sr = math.cos(roll), math.sin(roll)
        right, up = ([right[i] * cr + up[i] * sr for i in range(3)], [up[i] * cr - right[i] * sr for i in range(3)])
    position = [rng.uniform(-3000, 3000), rng.uniform(-3000, 3000), rng.uniform(0, 50)]
    ped = [f32(position[0] + rng.uniform(-4, 4)), f32(position[1] + rng.uniform(-4, 4)), f32(position[2] + rng.uniform(-1, 1))]
    if rng.random() < 0.05:
        ped[0], ped[1] = f32(position[0]), f32(position[1])
    start = rng.randrange(-2**31, 2**31)
    delta = rng.choice([rng.randrange(0, 2000), rng.choice([499, 500, 501, 0, -1, -500]), rng.randrange(-2**31, 2**31)])
    time = (start + delta + 2**31) % 2**32 - 2**31
    stick = lambda: rng.choice([rng.randrange(-128, 129), rng.randrange(-32768, 32768), 0, 128, -128, 96, -96, 97])
    return {'matrix': [f32(v) for v in right + forward + up + position], 'fire': rng.random() < 0.08, 'ped': ped,
            'rotation': f32(rng.choice([rng.uniform(-math.pi, math.pi), rng.uniform(-7, 7)])),
            'type': rng.choice(QUIT_TYPES), 'time': time, 'start': start,
            'camera': f32(rng.choice([rng.uniform(-math.pi, math.pi), rng.uniform(-7, 7)])),
            'disable': rng.choice([0] * 9 + [1]), 'upDown': stick(), 'leftRight': stick(),
            'melee': rng.choice([0, 0, 1, 255])}


def random_path_case(rng):
    heading = rng.uniform(-math.pi, math.pi)
    c, s = math.cos(heading), math.sin(heading)
    right, forward, up = [c, s, 0.0], [-s, c, 0.0], [0.0, 0.0, 1.0]
    if rng.random() < 0.2:  # pitched or rolled
        roll = rng.uniform(-0.6, 0.6)
        cr, sr = math.cos(roll), math.sin(roll)
        right, up = ([right[i] * cr + up[i] * sr for i in range(3)], [up[i] * cr - right[i] * sr for i in range(3)])
    position = [rng.uniform(-3000, 3000), rng.uniform(-3000, 3000), rng.uniform(0, 50)]
    matrix = [f32(v) for v in right + forward + up + position]
    spheres = []
    for _ in range(rng.choice([0, 1, 4, 8, 12, 19])):
        spheres.append([f32(rng.uniform(-1.0, 1.0)), f32(rng.uniform(-2.5, 2.5)), f32(rng.uniform(-0.6, 0.6)),
                        f32(rng.uniform(0.2, 1.1))])
    world = lambda x, y, z: [f32(position[i] + right[i] * x + forward[i] * y + up[i] * z) for i in range(3)]
    ped = world(rng.uniform(-7, 7), rng.uniform(-8, 8), rng.uniform(-1, 1))
    door = world(rng.choice([-1, 1]) * rng.uniform(0.8, 1.6), rng.uniform(-1.5, 1.5), rng.uniform(-0.6, 0.6))
    if rng.random() < 0.05:
        door = list(ped)
    model = rng.choice([MODEL, MODEL, MODEL, 0x241, 0x1CC])
    return matrix, model, spheres, ped, door


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('executable', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--seed', type=int, default=7417)
    parser.add_argument('--cases', type=int, default=3000)
    args = parser.parse_args()
    rng = random.Random(args.seed)
    oracle = Oracle(args.executable)
    numbers = lambda values: ' '.join(str(v) for v in values)
    out = [f'# gta_sa.exe {EXE_HASH} seed {args.seed}']
    doors = [8, 9, 10, 11, 18, 0, 5]
    for _ in range(args.cases):
        v = random_vehicle(rng)
        oracle.set_vehicle(v)
        vn = numbers(vehicle_numbers(v))
        # GetPositionToOpenCarDoor; with tandem seats (and no bike) not at the jump-on.
        tandem = v['flags'] & 0x200
        if True:
            door = rng.choice([8, 9, 10, 11] if tandem and v['type'] != 9 else [8, 9, 10, 11, 18])
            oracle.call(POSITION, OUT, VEHICLE, door)
            out.append(f'position {vn} {door} {numbers(oracle.read(OUT, "<3i"))}')
        # IsRoomForPedToLeaveCar, for the same vehicles.
        door = rng.choice([d for d in doors if not (tandem and d == 18)])
        offset = rng.random() < 0.4
        script = random_script(rng, v['matrix'][11])
        oracle.script = {k: list(q) for k, q in script.items()}
        oracle.calls = []
        quick = 0xC18C48
        oracle.write(quick, '<3I', 0xBFEBC001, 0xBEA70001, 0xBC4FFFFD)
        result = oracle.call(ROOM, VEHICLE, door, quick if offset else 0) & 0xFF
        if True:
                out.append(f'room {vn} {door} {int(offset)} {numbers(script_numbers(script))} {int(result != 0)} '
                       f'{len(oracle.calls)} ' + ' '.join(numbers(c) for c in oracle.calls))
        # GetNearestCarDoor; of the bikes only the BMX (a motorbike or quad first tries the
        # jump-on, which reads the ped's tasks and is not ported).
        if (v['type'] != 9 or v['subType'] == 10) and v['subType'] != 2:
            px = f32(v['matrix'][9] + rng.uniform(-6, 6))
            py = f32(v['matrix'][10] + rng.uniform(-6, 6))
            pz = f32(v['matrix'][11] + rng.uniform(-1, 1))
            oracle.set_ped(px, py, pz)
            start = rng.choice([0, 0, 0, 8, 10, 9])
            script = random_script(rng, v['matrix'][11])
            oracle.script = {k: list(q) for k, q in script.items()}
            oracle.calls = []
            oracle.write(OUT, '<3i', 0, 0, 0)
            oracle.write(OUT + 0x10, '<i', start)
            result = oracle.call(NEAREST, PED, VEHICLE, OUT, OUT + 0x10) & 0xFF
            position = oracle.read(OUT, '<3i')
            door_out = oracle.read(OUT + 0x10, '<i')[0]
            out.append(f'nearest {vn} {numbers([bits(px), bits(py), bits(pz)])} {start} '
                       f'{numbers(script_numbers(script))} {int(result != 0)} {door_out} {numbers(position)} '
                       f'{len(oracle.calls)} ' + ' '.join(numbers(c) for c in oracle.calls))
        # The small ones.
        d1, d2 = rng.choice(doors), rng.choice(doors)
        in_use = oracle.call(IN_USE, VEHICLE, d1, d2) & 0xFF
        slow = oracle.call(SLOW_JACK, VEHICLE, d1, 0) & 0xFF
        jacked = oracle.call(JACKED_PED, VEHICLE, d1)
        jacked_seat = -2 if jacked == 0 else (-1 if jacked == OCCUPANTS else (jacked - OCCUPANTS) // OCCUPANT_SIZE - 1)
        index = struct.unpack('<i', struct.pack('<I', oracle.call(PASSENGER_INDEX, VEHICLE, d1)))[0]
        seat = rng.choice([-1, 0, 1, 2, 3])
        ped = OCCUPANTS + (seat + 1) * OCCUPANT_SIZE
        exit_door = struct.unpack('<i', struct.pack('<I', oracle.call(EXIT_DOOR, VEHICLE, ped)))[0]
        oracle.write(TASK + 0x10, '<Ii', VEHICLE, d1)  # the task's vehicle and door
        oracle.write(OUT + 4, '<i', -1)
        oracle.call(DRAG_ANIM, OUT, OUT + 4, ecx=TASK)
        drag = oracle.read(OUT + 4, '<i')[0]
        oracle.write(OUT + 4, '<i', -1)
        oracle.call(DRAGGED_ANIM, OUT, OUT + 4, ecx=TASK)
        dragged = oracle.read(OUT + 4, '<i')[0]
        out.append(f'small {vn} {d1} {d2} {seat} {int(in_use != 0)} {int(slow != 0)} {jacked_seat} {index} {exit_door} '
                   f'{drag if d1 in (8, 9, 10, 11, 18) else -1} {dragged if d1 in (8, 9, 10, 11) else -1}')
        # MakeUndraggedPassengerPedsLeaveCar.
        dragged_seat = rng.choice([-1, 0, 1, 2])
        oracle.calls = []
        oracle.call(UNDRAGGED, VEHICLE, OCCUPANTS + (dragged_seat + 1) * OCCUPANT_SIZE, PED)
        out.append(f'undragged {vn} {dragged_seat} {len(oracle.calls)} ' + ' '.join(str(c[1]) for c in oracle.calls))
    # CVehicleAnimGroup::GetGroup over the car anims and beyond.
    group = ANIM_GROUPS + 3 * 0x94
    for _ in range(args.cases // 3):
        flags = rng.getrandbits(32)
        first, second = rng.randrange(80, 120), rng.randrange(80, 120)
        anim = rng.choice(list(range(0x15C, 0x18A)))
        oracle.write(group, '<BB', first, second)
        oracle.write(group + 4, '<I', flags)
        result = oracle.call(GET_GROUP, anim, ecx=group)
        out.append(f'group {flags} {first} {second} {anim} {result}')
    # IsPlayerToQuitCarEnter.
    for _ in range(args.cases * 2):
        matrix, model, spheres, ped, door = random_path_case(rng)
        blocked = oracle.path_blocked(matrix, model, spheres, ped, door)
        out.append('pathblock ' + numbers([bits(v) for v in matrix] + [model, len(spheres)]
                                          + [bits(v) for sphere in spheres for v in sphere]
                                          + [bits(v) for v in ped + door] + [blocked]))
        q = random_quit(rng)
        result, asked = oracle.quit(q)
        out.append('quit ' + numbers([bits(v) for v in q['matrix']] + [int(q['fire'])] + [bits(v) for v in q['ped']] +
                                     [bits(q['rotation']), q['type'], q['time'], q['start'], bits(q['camera']), q['disable'],
                                      q['upDown'], q['leftRight'], q['melee'], result, asked]))
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    args.fixture.write_text('\n'.join(out) + '\n', encoding='ascii')
    print(f'{len(out)} fixture lines written to {args.fixture}')


if __name__ == '__main__':
    main()
