"""Run the 1.0 US code that places a ped at a car door while it gets in or out in Unicorn and write
a fixture for tests/car_line_up_comparison.cpp (docs/notes/car-line-up.ru.md).

Executes as original code:
- CTaskUtilityLineUpPedWithCar::ProcessPed (0x6513A0) with its GetPositionToOpenCarDoor,
  GetLocalPositionToOpenCarDoor, CVehicleAnimGroup::ComputeCriticalBlendTime, LimitRadianAngle,
  CVehicle::IsUpsideDown, RtQuatConvertFromMatrix, RtQuatSetupSlerpCache, CMatrix and CPlaceable;
- CUpsideDownCarCheck::IsCarUpsideDown (0x463830) with CAutomobile's CanPedStepOutCar;
- CTaskSimpleCarGetOut::ComputeAnimID (0x647330) with the real IsCarUpsideDown and GetGroup.
Python stubs: CPedPlacement::FindZCoorForPed (the case's ground height), CVehicleAnimGroup::
ComputeAnimDoorOffsets (the case's offsets by index) and the vehicle's GetHeightAboveRoad (vtable
+0xD4, the case's height). CTimer::m_snTimeInMilliseconds (0xB7CB84), ms_fTimeStep (0xB7CB5C) and
the anim group table (0xC1CDC0) are written per case. Only generated data is written; no executable
bytes are stored. Needs unicorn and capstone.

Usage: python tools/prepare_car_line_up_oracle.py <gta_sa.exe> <fixture.txt> [--seed N] [--cases N]
"""
import argparse
import math
from pathlib import Path
import random
import struct

import prepare_bodies_oracle as bodies
import prepare_vehicle_damage_oracle as base
from prepare_vehicle_damage_oracle import f32, fmt_f, RETURN
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ESP, UC_X86_REG_FPCW

LINE_UP = 0x6513A0
UPSIDE_DOWN = 0x463830
GET_OUT_ANIM = 0x647330
FIND_Z = 0x616920
DOOR_OFFSETS = 0x6E3D10
TIME_MS = 0xB7CB84
TIME_STEP = 0xB7CB5C
ANIM_GROUPS = 0xC1CDC0
MODEL_INFOS = 0xA9B0C8
VEHICLE = bodies.VEHICLE
TASK = bodies.TASK
PED = bodies.PEDS
HEIGHT_STUB = RETURN + 0x3100
FAKE_VTABLE = RETURN + 0x3200
MODEL_INFO = RETURN + 0x4000
VEHICLE_STRUCT = RETURN + 0x4100
HANDLING = RETURN + 0x4200
ANIM = RETURN + 0x4400
HIERARCHY = RETURN + 0x4500
VEHICLE_MATRIX = VEHICLE + 0x9A0
PED_MATRIX = PED + 0x7A0
MODEL = 400
GROUP = 7
VECTOR_OPEN = 0x7EDE90
MALLOC = RETURN + 0x5000
ENGINE = RETURN + 0x10000
TABLES = RETURN + 0x20000

# The anims the port covers (CarLineUp.h LineUpAnimPorted), and none (-1).
ANIMS = ([0x6C, 0x6D] + list(range(0x15F, 0x16B)) + list(range(0x16C, 0x179)) + list(range(0x17A, 0x180))
         + [0x183, 0x184, -1])


def fmt_v(v):
    return ' '.join(fmt_f(x) for x in v)


def rotation(yaw, pitch, roll):
    """Right, forward, up of a yaw-pitch-roll rotation, each component rounded to float."""
    cy, sy, cp, sp, cr, sr = math.cos(yaw), math.sin(yaw), math.cos(pitch), math.sin(pitch), math.cos(roll), math.sin(roll)
    forward = (-sy * cp, cy * cp, sp)
    right = (cy * cr + sy * sp * sr, sy * cr - cy * sp * sr, -cp * sr)
    up = (right[1] * forward[2] - right[2] * forward[1], right[2] * forward[0] - right[0] * forward[2],
          right[0] * forward[1] - right[1] * forward[0])
    return tuple(tuple(f32(c) for c in axis) for axis in (right, forward, up))


def car_axes(rng):
    kind = rng.random()
    yaw = rng.uniform(-math.pi, math.pi)
    if kind < 0.35:
        return rotation(yaw, 0.0, 0.0)
    if kind < 0.65:
        return rotation(yaw, rng.uniform(-0.3, 0.3), rng.uniform(-0.3, 0.3))
    if kind < 0.85:
        return rotation(yaw, rng.uniform(-0.2, 0.2), math.pi + rng.uniform(-0.6, 0.6))  # on its roof
    return rotation(yaw, rng.uniform(-0.2, 0.2), rng.choice([1, -1]) * rng.uniform(1.0, 2.0))  # on its side


def small(rng, span):
    return f32(rng.uniform(-span, span))


def timing(rng):
    return f32(rng.choice([0.0, 0.3, -0.3, 0.5, -0.6, 10.0, 10.4, 11.0, 11.6, -10.5, 12.5, 9.99,
                           rng.uniform(-1, 1), rng.uniform(10, 12)]))


def line_up_case(rng):
    c = {}
    c['axes'] = car_axes(rng)
    if rng.random() < 0.05:
        # up.z exactly at the roof threshold (-0.8, 0x858C9C), which takes the roof heading.
        right, forward, up = c['axes']
        c['axes'] = (right, forward, (up[0], up[1], f32(-0.8)))
    c['pos'] = (small(rng, 100), small(rng, 100), f32(rng.uniform(5, 30)))
    c['type'] = rng.choice([0, 0, 0, 0, 5])
    c['sub'] = rng.choice([0, 0, 0, 2])
    c['model'] = rng.choice([MODEL, MODEL, MODEL, 0x241])
    c['van'] = rng.random() < 0.2
    c['water'] = rng.random() < 0.15
    c['boat_model'] = rng.random() < 0.1
    c['front'] = (f32(rng.uniform(0.2, 0.6)), small(rng, 0.4), small(rng, 0.3))
    c['back'] = (f32(rng.uniform(0.2, 0.6)), f32(rng.uniform(-1.2, -0.3)), small(rng, 0.3))
    c['boat_seat'] = (f32(rng.uniform(0.2, 0.6)), small(rng, 0.4), small(rng, 0.3))
    c['seat_offset'] = f32(rng.choice([0.0, 0.25, rng.uniform(0, 0.6)]))
    c['timings'] = tuple(timing(rng) for _ in range(5))
    c['special'] = rng.choice([0, 0x20, rng.randrange(1 << 16)])
    c['offsets'] = tuple((small(rng, 1.2), small(rng, 0.6), small(rng, 0.6)) for _ in range(3))
    c['height'] = f32(rng.uniform(0.2, 1.4))
    c['ground'] = f32(c['pos'][2] + rng.uniform(-2.0, 1.0))
    c['door'] = rng.choice([8, 9, 10, 11, 8, 10, 0x12])
    c['mode'] = rng.choice([0, 0, 0, 1, 2])
    c['anim'] = rng.choice(ANIMS)
    total = f32(rng.choice([1.0, 0.5, 1.2333, rng.uniform(0.1, 3.0)]))
    c['total'] = total
    c['current'] = f32(rng.choice([0.0, total, rng.uniform(0, 1) * total, rng.uniform(0, 1.2) * total]))
    c['blend'] = f32(rng.uniform(0, 1))
    yaw = rng.uniform(-math.pi, math.pi)
    c['ped_axes'] = rotation(yaw, rng.uniform(-0.1, 0.1), rng.uniform(-0.1, 0.1)) if rng.random() < 0.5 \
        else rotation(yaw, 0.0, 0.0)
    c['ped_pos'] = tuple(f32(c['pos'][i] + rng.uniform(-3, 3)) for i in range(3))
    c['move'] = (small(rng, 0.1), small(rng, 0.1), small(rng, 0.1))
    c['rotation'] = f32(rng.uniform(-7, 7))
    c['aiming'] = f32(rng.uniform(-7, 7))
    c['offset'] = (small(rng, 2), small(rng, 2), small(rng, 1))
    c['task_z'] = f32(rng.uniform(0, 30))
    now = rng.choice([rng.randrange(1 << 32), rng.randrange(1000, 100000)])
    c['now'] = now
    # The line-up's end time is at most 600 ms ahead (CreateTaskUtilityLineUpPedWithCar); further
    # ahead the exe's FILD keeps the whole count where the port rounds it to a float first.
    c['end'] = rng.choice([now, (now + rng.randrange(1, 601)) & 0xFFFFFFFF, (now - rng.randrange(1, 600)) & 0xFFFFFFFF,
                           now - rng.randrange(0, min(now, 1 << 30) + 1)])
    c['step'] = f32(rng.choice([1.0, 0.5, 1.6666666, rng.uniform(0.2, 3.0)]))
    return c


class Oracle(bodies.Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        handlers = {
            FIND_Z: self.find_z,
            DOOR_OFFSETS: self.door_offsets,
            HEIGHT_STUB: lambda uc: self.ret_float(uc, self.case['height']),
        }
        for address, handler in handlers.items():
            if address >= RETURN:
                self.uc.mem_write(address, b'\xC3')
            self.stubs[address] = handler
            self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=address, end=address)
        self.door_indices = []
        # The RenderWare vector module's tables (RwSqrt, RwInvSqrt), built at engine open with the
        # precision at 53 bits, as tools/prepare_use_gun_oracle.py does.
        # RwEngineInstance is a fake engine whose malloc hands out 0x4000-byte table blocks.
        self.blocks = 0
        def malloc(uc):
            self.blocks += 1
            self.ret(uc, TABLES + 0x4000 * (self.blocks - 1), 0)
        self.uc.mem_write(MALLOC, bytes([0xC3]))
        self.stubs[MALLOC] = malloc
        self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=MALLOC, end=MALLOC)
        engine = ENGINE
        self.write(0xC97B24, '<I', engine)
        self.write(0xC979BC, '<I', 0x100)
        self.write(engine + 0x104, '<I', 0xFFFFFFFF)
        self.write(engine + 0x134, '<I', MALLOC)
        self.write(0x20F0000, '<III', RETURN, engine, 0x200)
        self.uc.reg_write(UC_X86_REG_ESP, 0x20F0000)
        # The vector module's tables are built by its plugin constructor in RwEngineStart
        # (0x7F2E70), after the Direct3D device exists (created without FPU_PRESERVE): FPCW 0x7F.
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        self.uc.emu_start(VECTOR_OPEN, RETURN, count=2_000_000)

    def find_z(self, uc):
        point = self.arg(uc, 0)
        self.write(point + 8, '<f', self.case['ground'])
        self.ret(uc, 1, 0)

    def door_offsets(self, uc):
        out, index = self.arg(uc, 0), self.arg(uc, 1)
        self.door_indices.append(index)
        self.write(out, '<3f', *self.case['offsets'][index])
        self.ret(uc, out, 8)

    def write_vehicle(self, c, vtable=FAKE_VTABLE):
        self.uc.mem_write(VEHICLE, bytes(0xA00))
        self.write(VEHICLE, '<I', vtable)
        right, forward, up = c['axes']
        self.write(VEHICLE_MATRIX, '<4f4f4f4f', *right, 0.0, *forward, 0.0, *up, 0.0, *c['pos'], 0.0)
        self.write(VEHICLE + 0x14, '<I', VEHICLE_MATRIX)
        self.write(VEHICLE + 0x22, '<h', c['model'])
        self.write(VEHICLE + 0x40, '<I', 0x100 if c['water'] else 0)
        self.write(VEHICLE + 0x384, '<I', HANDLING)
        self.write(VEHICLE + 0x429, '<B', 1 if c['van'] else 0)
        self.write(VEHICLE + 0x590, '<I', c['type'])
        self.write(VEHICLE + 0x594, '<I', c['sub'])
        self.uc.mem_write(HANDLING, bytes(0x100))
        self.write(HANDLING + 0xD4, '<f', c['seat_offset'])
        self.write(HANDLING + 0xDE, '<B', GROUP)
        group = ANIM_GROUPS + GROUP * 0x94
        self.write(group + 8, '<I', c['special'])
        self.write(group + 0xC, '<5f', *c['timings'])
        self.uc.mem_write(FAKE_VTABLE, bytes(0x100))
        self.write(FAKE_VTABLE + 0xD4, '<I', HEIGHT_STUB)
        self.uc.mem_write(MODEL_INFO, bytes(0x100))
        self.write(MODEL_INFO + 0x3C, '<I', 5 if c['boat_model'] else 0)
        self.write(MODEL_INFO + 0x5C, '<I', VEHICLE_STRUCT)
        self.write(VEHICLE_STRUCT, '<3f', *c['boat_seat'])
        self.write(VEHICLE_STRUCT + 0x30, '<3f', *c['front'])
        self.write(VEHICLE_STRUCT + 0x3C, '<3f', *c['back'])
        self.write(MODEL_INFOS + 4 * c['model'], '<I', MODEL_INFO)


def fmt_line_up_case(c):
    right, forward, up = c['axes']
    pr, pf, pu = c['ped_axes']
    words = [fmt_v(right), fmt_v(forward), fmt_v(up), fmt_v(c['pos']), c['type'], c['sub'], c['model'],
             int(c['van']), int(c['water']), fmt_v(c['boat_seat'] if c['boat_model'] else c['front']),
             fmt_v(c['back']), fmt_f(c['seat_offset']), fmt_v(c['timings']), c['special'],
             fmt_v(c['offsets'][0]), fmt_v(c['offsets'][1]), fmt_v(c['offsets'][2]), fmt_f(c['height']),
             fmt_f(c['ground']), c['door'], c['mode'], c['anim'], fmt_f(c['total']), fmt_f(c['current']),
             fmt_f(c['blend']), fmt_v(pr), fmt_v(pf), fmt_v(pu), fmt_v(c['ped_pos']), fmt_v(c['move']),
             fmt_f(c['rotation']), fmt_f(c['aiming']), fmt_v(c['offset']), fmt_f(c['task_z']), c['now'], c['end'],
             fmt_f(c['step'])]
    return ' '.join(str(w) for w in words)


def run_line_up(oracle, rng, index):
    oracle.start({}, index)
    c = line_up_case(rng)
    oracle.case = {**oracle.case, **c}
    oracle.write_vehicle(c)
    oracle.uc.mem_write(PED, bytes(0x800))
    pr, pf, pu = c['ped_axes']
    oracle.write(PED_MATRIX, '<4f4f4f4f', *pr, 0.0, *pf, 0.0, *pu, 0.0, *c['ped_pos'], 0.0)
    oracle.write(PED + 0x14, '<I', PED_MATRIX)
    oracle.write(PED + 0x44, '<3f', *c['move'])
    oracle.write(PED + 0x558, '<f', c['rotation'])
    oracle.write(PED + 0x55C, '<f', c['aiming'])
    oracle.uc.mem_write(TASK, bytes(0x40))
    oracle.write(TASK, '<3ff', *c['offset'], c['task_z'])
    oracle.write(TASK + 0x10, '<Iii', c['end'], c['mode'], c['door'])
    anim = 0
    if c['anim'] >= 0:
        anim = ANIM
        oracle.uc.mem_write(ANIM, bytes(0x40))
        oracle.uc.mem_write(HIERARCHY, bytes(0x20))
        oracle.write(HIERARCHY + 0x10, '<f', c['total'])
        oracle.write(ANIM + 0x14, '<I', HIERARCHY)
        oracle.write(ANIM + 0x18, '<f', c['blend'])
        oracle.write(ANIM + 0x20, '<f', c['current'])
        oracle.write(ANIM + 0x2C, '<h', c['anim'])
    oracle.write(TIME_MS, '<I', c['now'])
    oracle.write(TIME_STEP, '<f', c['step'])
    oracle.call(LINE_UP, [PED, VEHICLE, anim], ecx=TASK)
    matrix = oracle.read(PED_MATRIX, '<3fx3fx3fx3f'.replace('x', '4x'))
    move = oracle.read(PED + 0x44, '<3f')
    rotations = oracle.read(PED + 0x558, '<2f')
    task = oracle.read(TASK, '<3ff')
    return (f'lineup {fmt_line_up_case(c)} = {fmt_v(matrix)} {fmt_v(move)} {fmt_v(rotations)} '
            f'{fmt_v(task)}')


def upside_case(rng):
    up_z, move, turn, vehicle_type = bodies.random_step_out(rng)
    up_z = f32(rng.choice([up_z, 0.3, 0.29999998, -0.0, 0.2, -0.5, 0.31]))
    vehicle_type = rng.choice([vehicle_type, 0, 0, 9])
    wheels = rng.choice([0, 1, 2, 3, 4, 4, 5])
    return up_z, move, turn, vehicle_type, wheels


def write_upside(oracle, case):
    up_z, move, turn, vehicle_type, wheels = case
    oracle.uc.mem_write(VEHICLE, bytes(0xA00))
    oracle.write(VEHICLE, '<I', bodies.AUTOMOBILE_VTABLE)
    bodies.write_step_out(oracle, VEHICLE, up_z, move, turn, vehicle_type)
    oracle.write(VEHICLE + 0x960, '<B', wheels if vehicle_type == 0 else 7)
    oracle.write(VEHICLE + 0x804, '<B', wheels if vehicle_type == 9 else 7)


def fmt_upside(case):
    up_z, move, turn, vehicle_type, wheels = case
    return f'{vehicle_type} {fmt_f(up_z)} {fmt_v(move)} {fmt_v(turn)} {wheels}'


def run_upside(oracle, rng, index):
    oracle.start({}, index)
    case = upside_case(rng)
    write_upside(oracle, case)
    oracle.call(UPSIDE_DOWN, [VEHICLE])
    return f'upside {fmt_upside(case)} = {oracle.uc.reg_read(UC_X86_REG_EAX) & 0xFF}'


def run_get_out_anim(oracle, rng, index):
    oracle.start({}, index)
    case = upside_case(rng)
    write_upside(oracle, case)
    right_z = f32(rng.choice([0.0, -0.5, 0.5, -0.50000006, 0.50000006, -0.9, 0.9, rng.uniform(-1, 1)]))
    oracle.write(VEHICLE + 0x9A0 + 8, '<f', right_z)
    oracle.write(VEHICLE + 0x384, '<I', HANDLING)
    oracle.uc.mem_write(HANDLING, bytes(0x100))
    oracle.write(HANDLING + 0xDE, '<B', GROUP)
    group = ANIM_GROUPS + GROUP * 0x94
    first, second, flags = rng.randrange(256), rng.randrange(256), rng.randrange(1 << 32)
    oracle.write(group, '<BBxxI', first, second, flags)
    flag = rng.random() < 0.5
    door = rng.choice([8, 9, 10, 11])
    oracle.uc.mem_write(TASK, bytes(0x40))
    oracle.write(TASK + 0x10, '<B', int(flag))
    oracle.write(TASK + 0x14, '<I', VEHICLE)
    oracle.write(TASK + 0x18, '<i', door)
    out_group, out_anim = TASK + 0x20, TASK + 0x24
    oracle.write(out_group, '<ii', -7, -7)
    oracle.call(GET_OUT_ANIM, [out_group, out_anim], ecx=TASK)
    got_group, got_anim = oracle.read(out_group, '<ii')
    after = oracle.read(TASK + 0x10, '<B')[0]
    return (f'getout {fmt_upside(case)} {fmt_f(right_z)} {first} {second} {flags} {int(flag)} {door} = '
            f'{got_group} {got_anim} {after}')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--seed', type=int, default=20261124)
    parser.add_argument('--cases', type=int, default=3000)
    args = parser.parse_args()
    oracle = Oracle(args.exe)
    rng = random.Random(args.seed)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    runs = ((run_line_up, args.cases * 2), (run_upside, args.cases // 2), (run_get_out_anim, args.cases // 2))
    with args.fixture.open('w', newline='\n') as out:
        out.write(f'# car line-up oracle: exe sha256 {base.EXE_HASH}, unicorn {UNICORN_VERSION}, seed {args.seed}\n')
        index = 0
        for run, count in runs:
            for _ in range(count):
                out.write(run(oracle, rng, index) + '\n')
                index += 1
    print(f'car line-up oracle: {index} cases -> {args.fixture}')


if __name__ == '__main__':
    main()
