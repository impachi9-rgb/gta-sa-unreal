"""Run the 1.0 US code of bloody footprints and of shots at peds in vehicles in Unicorn and write a
fixture for tests/bodies_comparison.cpp (docs/notes/blood.ru.md, docs/notes/vehicle-occupant-shot.ru.md).

Executes as original code:
- CPed::DoFootLanded (0x5E5380) up to the end of its blood (0x5E54FA), with the real
  CShadows::AddPermanentShadow; CPed::GetBonePosition and CLocalisation::Blood are stubs;
- the head of CPed::PlayFootSteps (0x5E5852..0x5E588E);
- the blood of CTaskSimpleJump::Launch (0x679D63..0x67A014); the bone matrix calls
  (GetAnimHierarchyFromSkinClump, RpHAnimIDGetIndex, RpHAnimHierarchyGetMatrixArray,
  RwV3dTransformPoints) are stubs that hand out the case's foot positions;
- the bloody feet of CTaskSimpleDead::ProcessPed (0x630939..0x630D21) on a ped scanner of 16 slots;
- CWeapon::CheckForShootingVehicleOccupant (0x73F480) with the real CColPoint copy, CColLine,
  CColSphere::Set and CCollision::ProcessLineSphere, on a vehicle that is not an automobile (the
  windscreen part is not ported); the head bone calls are stubs as above;
- CVehicle::CanPedStepOutCar (0x6D1F30);
- CTaskComplexDieInCar::PreparePedVehicleForPedDeath (0x62FD00) with CCarCtrl::SwitchVehicleToRealPhysics
  a stub; CreateFirstSubTask (0x6375F0) with the real CanPedStepOutCar through CAutomobile's vtable
  and PreparePedVehicleForPedDeath, and SetPedState, GetCurrentEvent (none), GetVehicleAppearance and
  CreateSubTask (recording the type) stubs; ControlSubTask (0x6377B0) and CreateNextSubTask (0x637850)
  with a subtask whose GetTaskType is a stub.
Only generated data is written; no executable bytes are stored. Needs unicorn and capstone.

Usage: python tools/prepare_bodies_oracle.py <gta_sa.exe> <fixture.txt> [--seed N] [--cases N]
"""
import argparse
from pathlib import Path
import random
import struct

import prepare_blood_oracle as blood
import prepare_vehicle_damage_oracle as base
from prepare_vehicle_damage_oracle import f32, fmt_f, RETURN, STACK, HEAP
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import (UC_X86_REG_EAX, UC_X86_REG_EBX, UC_X86_REG_ECX, UC_X86_REG_ESI, UC_X86_REG_ESP,
                               UC_X86_REG_FPCW)

DO_FOOT_LANDED = 0x5E5380
FOOT_BLOOD_END = 0x5E54FA
FOOT_RETURN = 0x5E57E3
TICK_START, TICK_END = 0x5E5852, 0x5E588E
JUMP_START, JUMP_END, JUMP_POP = 0x679D63, 0x67A014, 0x679FEF
DEAD_START, DEAD_END, DEAD_SKIP = 0x630939, 0x630D21, 0x630EB2
OCCUPANT = 0x73F480
STEP_OUT = 0x6D1F30
PREPARE = 0x62FD00
FIRST_SUBTASK = 0x6375F0
CONTROL_SUBTASK = 0x6377B0
NEXT_SUBTASK = 0x637850
AUTOMOBILE_VTABLE = 0x871120
STOPS = (FOOT_BLOOD_END, FOOT_RETURN, TICK_END, JUMP_END, JUMP_POP, DEAD_END, DEAD_SKIP)

BLOODY = 0x10000000
HIER = 0x6800000      # the bone matrix "array" the stubs hand out: 64 bytes a bone tag
PEDS = 0x6900000      # 0x800 bytes a ped
VEHICLE = 0x6A00000
TASK = 0x6A10000
SUBTASK = 0x6A10100
SUBTASK_VTABLE = 0x6A10200
TYPE_STUB = RETURN + 0x3000


def fmt_v(v):
    return ' '.join(fmt_f(x) for x in v)


class Oracle(blood.Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.uc.mem_map(0x6800000, 0x400000)
        handlers = {
            0x5E4280: self.bone_position,
            0x734A40: lambda uc: self.ret(uc, 0x1234, 0),             # GetAnimHierarchyFromSkinClump
            0x7C51A0: lambda uc: self.ret(uc, self.arg(uc, 1), 0),    # RpHAnimIDGetIndex: the tag
            0x7C5120: lambda uc: self.ret(uc, HIER, 0),               # RpHAnimHierarchyGetMatrixArray
            0x7EDD90: self.transform_points,
            0x423FC0: self.switch_to_real_physics,
            0x5E4500: self.set_ped_state,
            0x4B8CA0: lambda uc: self.ret(uc, 0, 0),                  # GetCurrentEvent: none
            0x6D1080: lambda uc: self.ret(uc, self.case['appearance'], 0),
            0x62FD50: self.create_subtask,
            TYPE_STUB: lambda uc: self.ret(uc, self.case['subtask'], 0),
        }
        for address, handler in handlers.items():
            if address not in self.stubs:
                if address >= RETURN:
                    self.uc.mem_write(address, b'\xC3')
                self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=address, end=address)
            self.stubs[address] = handler
        for address in STOPS:
            self.uc.hook_add(UC_HOOK_CODE, lambda uc, *_: uc.emu_stop(), begin=address, end=address)

    # --- stubs ---------------------------------------------------------------------------------

    def bone_position(self, uc):
        out, bone = self.arg(uc, 0), self.arg(uc, 1)
        self.bones.append(bone)
        self.write(out, '<3f', *self.case['bone'])
        self.ret(uc, out, 0xC)

    def transform_points(self, uc):
        out, matrix = self.arg(uc, 0), self.arg(uc, 3)
        tag = (matrix - HIER) // 64
        self.tags.append(tag)
        self.write(out, '<3f', *self.case['tags'][tag])
        self.ret(uc, out, 0)

    def switch_to_real_physics(self, uc):
        self.calls.append('switch')
        self.ret(uc, 0, 0)

    def set_ped_state(self, uc):
        self.calls.append(f'state{self.arg(uc, 0)}')
        self.ret(uc, 0, 4)

    def create_subtask(self, uc):
        kind = self.arg(uc, 0)
        self.calls.append(f'sub{kind:x}')
        self.ret(uc, kind, 8)

    # --- running -------------------------------------------------------------------------------

    def start(self, case, seed):
        self.begin({'seed': seed, 'time': case.get('time', 0), 'camera': (0.0, 0.0, 0.0), 'blood': case.get('blood', True),
                    **case})
        self.case = {**self.case, **case}
        self.bones, self.tags, self.calls = [], [], []
        self.write_permanent({})

    def run_from(self, address, esi=0, ebx=0, stack=()):
        data = struct.pack('<I', RETURN) + b''.join(struct.pack('<I', v & 0xFFFFFFFF) for v in stack)
        self.uc.mem_write(STACK, data + bytes(0x200))
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        self.uc.reg_write(UC_X86_REG_ESI, esi)
        self.uc.reg_write(UC_X86_REG_EBX, ebx)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        self.uc.emu_start(address, RETURN, count=5_000_000)

    def ped(self, index, position, matrix=None):
        address = PEDS + index * 0x800
        self.uc.mem_write(address, bytes(0x800))
        if matrix is None:
            self.write(address + 4, '<3f', *position)
        else:
            m = address + 0x7A0
            right, forward, up = matrix
            self.write(m, '<4f4f4f4f', *right, 0.0, *forward, 0.0, *up, 0.0, *position, 0.0)
            self.write(address + 0x14, '<I', m)
        return address


def random_axes(rng):
    if rng.random() < 0.3:
        return ((1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0))
    return tuple(tuple(f32(rng.uniform(-1, 1)) for _ in range(3)) for _ in range(3))


def random_point(rng, span=30.0):
    return tuple(f32(rng.uniform(-span, span)) for _ in range(3))


def permanent_out(oracle):
    return ' ; '.join(blood.fmt_permanent(i, s) for i, s in enumerate(oracle.read_permanent()) if s[11] != 0 or s[13] != 0)


def random_count(rng):
    return rng.choice([0, 1, 2, 19, 20, 21, 39, 40, 41, 200, 299, 300, 301, rng.randrange(0, 400),
                       rng.randrange(1 << 32)])


def run_foot(oracle, rng, index):
    time = rng.randrange(1 << 32)
    bone = random_point(rng)
    case = {'time': time, 'blood': rng.random() < 0.85, 'bone': bone}
    oracle.start(case, index)
    axes = random_axes(rng)
    ped = oracle.ped(0, random_point(rng), axes)
    flags = BLOODY if rng.random() < 0.8 else 0
    flags |= rng.choice([0, 0x1, 0x400])
    prerender = 0x400 if rng.random() < 0.85 else 0
    offscreen = 0x800000 if rng.random() < 0.15 else 0
    count = random_count(rng)
    oracle.write(ped + 0x46C, '<I', flags)
    oracle.write(ped + 0x474, '<I', prerender)
    oracle.write(ped + 0x1C, '<I', offscreen)
    oracle.write(ped + 0x750, '<I', count)
    left = int(rng.random() < 0.5)
    oracle.uc.reg_write(UC_X86_REG_ECX, ped)
    data = struct.pack('<III', RETURN, left, 0)
    oracle.uc.mem_write(STACK, data)
    oracle.uc.reg_write(UC_X86_REG_ESP, STACK)
    oracle.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
    oracle.uc.emu_start(DO_FOOT_LANDED, RETURN, count=5_000_000)
    flags_after, = oracle.read(ped + 0x46C, '<I')
    count_after, = oracle.read(ped + 0x750, '<I')
    return (f"foot {time} {int(case['blood'])} {left} {int(prerender != 0)} {int(offscreen != 0)} {flags} {count} "
            f"{fmt_v(bone)} {fmt_v(axes[0])} {fmt_v(axes[1])} = {' '.join(str(b) for b in oracle.bones) or '-'} "
            f"{flags_after} {count_after} | {permanent_out(oracle)}")


def run_tick(oracle, rng, index):
    oracle.start({}, index)
    ped = oracle.ped(0, (0.0, 0.0, 0.0), random_axes(rng))
    flags = (BLOODY if rng.random() < 0.8 else 0) | rng.choice([0, 0x1, 0x100])
    count = random_count(rng)
    oracle.write(ped + 0x46C, '<I', flags)
    oracle.write(ped + 0x750, '<I', count)
    oracle.uc.reg_write(UC_X86_REG_EAX, 0)
    oracle.uc.reg_write(UC_X86_REG_ECX, 0x55555555)
    oracle.run_from(TICK_START, esi=ped)
    flags_after, = oracle.read(ped + 0x46C, '<I')
    count_after, = oracle.read(ped + 0x750, '<I')
    return f'tick {flags} {count} = {flags_after} {count_after}'


def run_jump(oracle, rng, index):
    time = rng.randrange(1 << 32)
    left, right = random_point(rng), random_point(rng)
    case = {'time': time, 'blood': rng.random() < 0.85, 'tags': {1: left, 2: right}}
    oracle.start(case, index)
    axes = random_axes(rng)
    ped = oracle.ped(0, random_point(rng), axes)
    flags = BLOODY if rng.random() < 0.8 else 0
    count = random_count(rng)
    oracle.write(ped + 0x46C, '<I', flags)
    oracle.write(ped + 0x750, '<I', count)
    frames = HEAP + 0x3000
    oracle.write(frames + 0x14, '<I', 1)
    oracle.write(frames + 0x40 + 0x14, '<I', 2)
    oracle.write(ped + 0x4AC, '<I', frames)
    oracle.write(ped + 0x4B0, '<I', frames + 0x40)
    oracle.run_from(JUMP_START, esi=ped, ebx=0)
    flags_after, = oracle.read(ped + 0x46C, '<I')
    count_after, = oracle.read(ped + 0x750, '<I')
    return (f"jump {time} {int(case['blood'])} {flags} {count} {fmt_v(left)} {fmt_v(right)} {fmt_v(axes[0])} "
            f"{fmt_v(axes[1])} = {' '.join(str(t) for t in oracle.tags) or '-'} {flags_after} {count_after} | "
            f"{permanent_out(oracle)}")


def run_dead(oracle, rng, index):
    time = rng.randrange(1 << 32)
    case = {'time': time, 'blood': rng.random() < 0.9}
    oracle.start(case, index)
    oracle.write(0xB7CB84, '<I', time)
    edge = rng.random() < 0.15  # a ped exactly 0.75 m away: the radius's last bits decide
    body = tuple(float(rng.randrange(-20, 20)) for _ in range(3)) if edge else random_point(rng, 20.0)
    dead = oracle.ped(0, body, random_axes(rng) if rng.random() < 0.8 else None)
    elapsed = 40000 if edge and rng.random() < 0.7 else rng.choice([0, 1999, 2000, 2001, 2500, 4000, 6999, 7000, 7001, 40000, rng.randrange(0, 9000),
                          rng.randrange(1 << 32)])
    task = TASK
    flags = rng.choice([0, 0, 1, 2, 4, 6])
    oracle.uc.mem_write(task, bytes(0x40))
    oracle.write(task + 8, '<I', (time - elapsed) & 0xFFFFFFFF)
    oracle.write(task + 0xC, '<B', flags)
    intelligence = HEAP + 0x4000
    oracle.uc.mem_write(intelligence, bytes(0x200))
    oracle.write(dead + 0x47C, '<I', intelligence)
    slots = []
    for slot in range(16):
        if rng.random() < 0.3:
            slots.append(None)
            continue
        near = rng.random() < 0.7
        offset = tuple(f32(rng.uniform(-0.8, 0.8)) if near else f32(rng.uniform(-5, 5)) for _ in range(3))
        if rng.random() < 0.1:
            offset = (0.0, 0.0, 0.0)
        if edge and rng.random() < 0.5:
            offset = rng.choice([(0.75, 0.0, 0.0), (0.0, -0.75, 0.0), (0.0, 0.0, 0.75)])
        position = tuple(f32(b + o) for b, o in zip(body, offset))
        ped = oracle.ped(1 + slot, position, random_axes(rng) if rng.random() < 0.8 else None)
        flags_before = rng.choice([0, 1, BLOODY, BLOODY | 1])
        count_before = rng.choice([0, 7, 200, 500])
        oracle.write(ped + 0x46C, '<I', flags_before)
        oracle.write(ped + 0x750, '<I', count_before)
        oracle.write(intelligence + 0x130 + 4 * slot, '<I', ped)
        slots.append((ped, position, flags_before, count_before))
    oracle.run_from(DEAD_START, esi=dead, stack=(0,) * 4 + (task,) + (0,) * 30)
    shown, after = [], []
    for s in slots:
        if s is None:
            shown.append('-')
            after.append('-')
            continue
        ped, position, flags_before, count_before = s
        shown.append(f'{fmt_v(position)} {flags_before} {count_before}')
        f, = oracle.read(ped + 0x46C, '<I')
        c, = oracle.read(ped + 0x750, '<I')
        after.append(f'{f} {c}')
    return (f"dead {time} {int(case['blood'])} {elapsed} {flags} {fmt_v(body)} | " + ' ; '.join(shown) + ' = ' +
            ' ; '.join(after))


def colpoint_fmt(values):
    px, py, pz, _, nx, ny, nz, _, sa, pa, la, sb, pb, lb, depth = values
    return f'{fmt_v((px, py, pz))} {fmt_v((nx, ny, nz))} {sa} {pa} {la} {sb} {pb} {lb} {fmt_f(depth)}'


COLPOINT_FMT = '<3ff3ff6BxxF'.replace('F', 'f')


def run_occupant(oracle, rng, index):
    oracle.start({'tags': {}}, index)
    start = random_point(rng, 10.0)
    end = tuple(f32(s + rng.uniform(-30, 30)) for s in start)
    vehicle = VEHICLE
    oracle.uc.mem_write(vehicle, bytes(0xA00))
    oracle.write(vehicle + 0x36, '<B', rng.choice([2, 2, 2, 2, 3, 0x12]))
    oracle.write(vehicle + 0x590, '<I', rng.choice([1, 2, 3, 4, 5, 6, 9]))
    seats, tags = [], {}
    for seat in range(9):
        if rng.random() < (0.7 if seat == 0 else 0.3):
            seats.append(None)
            continue
        ped = oracle.ped(seat, (0.0, 0.0, 0.0), random_axes(rng))
        t = rng.random()
        if t < 0.6:  # a head on or near the line
            k = rng.uniform(-0.1, 1.1)
            head = tuple(f32(s + (e - s) * k + rng.uniform(-0.35, 0.35)) for s, e in zip(start, end))
        else:
            head = random_point(rng, 30.0)
        can = rng.random() < 0.9
        oracle.write(ped + 0x470, '<I', 0x4000000 if can else rng.choice([0, 0x10]))
        frame = HEAP + 0x5000 + seat * 0x40
        oracle.write(frame + 0x14, '<I', 10 + seat)
        oracle.write(ped + 0x490, '<I', frame)
        tags[10 + seat] = head
        oracle.write(vehicle + (0x460 if seat == 0 else 0x464 + 4 * (seat - 1)), '<I', ped)
        seats.append((ped, can, head))
    oracle.case['tags'] = tags
    point = (*random_point(rng), 0.0, *[f32(rng.uniform(-1, 1)) for _ in range(3)], 0.0,
             *[rng.randrange(256) for _ in range(6)], f32(rng.uniform(0, 1)))
    entity_at, point_at, start_at, end_at = HEAP + 0x6000, HEAP + 0x6010, HEAP + 0x6040, HEAP + 0x6050
    oracle.write(entity_at, '<I', vehicle)
    oracle.write(point_at, COLPOINT_FMT, *point)
    oracle.write(start_at, '<3f', *start)
    oracle.write(end_at, '<3f', *end)
    oracle.call(OCCUPANT, [entity_at, point_at, 22, start_at, end_at])
    entity, = oracle.read(entity_at, '<I')
    after = oracle.read(point_at, COLPOINT_FMT)
    vehicle_type, = oracle.read(vehicle + 0x36, '<B')
    seat_hit = -1 if entity == vehicle else next(i for i, s in enumerate(seats) if s and s[0] == entity)
    shown = ' ; '.join('-' if s is None else f'{int(s[1])} {fmt_v(s[2])}' for s in seats)
    return (f'occupant {vehicle_type & 7} {fmt_v(start)} {fmt_v(end)} {colpoint_fmt(point)} | {shown} = '
            f'{seat_hit} {colpoint_fmt(after)}')


def random_step_out(rng):
    up_z = f32(rng.choice([1.0, 0.1, -0.1, 0.0, -1.0, 0.05, rng.uniform(-1, 1)]))
    def speed(choices):
        return f32(rng.choice(choices) * rng.choice([1, -1]) if rng.random() < 0.6 else rng.uniform(-0.1, 0.1))
    move = (speed([0.0, 0.007, 0.0071, 0.01, 0.02]), speed([0.0, 0.007, 0.01]), speed([0.0, 0.05, 0.051, 0.01]))
    turn = (speed([0.0, 0.01, 0.02]), speed([0.0, 0.01, 0.0115]), speed([0.0, 0.01, 0.02]))
    vehicle_type = rng.choice([0, 0, 5, 9, 3])
    return up_z, move, turn, vehicle_type


def write_step_out(oracle, vehicle, up_z, move, turn, vehicle_type):
    matrix = vehicle + 0x9A0
    oracle.write(matrix + 0x20, '<3f', 0.0, 0.0, up_z)
    oracle.write(vehicle + 0x14, '<I', matrix)
    oracle.write(vehicle + 0x44, '<3f', *move)
    oracle.write(vehicle + 0x50, '<3f', *turn)
    oracle.write(vehicle + 0x590, '<I', vehicle_type)


def run_step_out(oracle, rng, index):
    oracle.start({}, index)
    vehicle = VEHICLE
    oracle.uc.mem_write(vehicle, bytes(0xA00))
    up_z, move, turn, vehicle_type = random_step_out(rng)
    write_step_out(oracle, vehicle, up_z, move, turn, vehicle_type)
    ignore = rng.randrange(2)
    oracle.call(STEP_OUT, [ignore], ecx=vehicle)
    result = oracle.uc.reg_read(UC_X86_REG_EAX) & 0xFF
    return f'stepout {fmt_f(up_z)} {fmt_v(move)} {fmt_v(turn)} {vehicle_type} {ignore} = {result}'


def write_autopilot(oracle, vehicle, rng):
    status = rng.choice([1, 2, 2, 0, 4])
    oracle.write(vehicle + 0x36, '<B', (status << 3) | 2)
    values = (rng.randrange(256), rng.randrange(256), rng.randrange(1 << 32), rng.randrange(256))
    oracle.write(vehicle + 0x3BA, '<BB', values[0], values[1])
    oracle.write(vehicle + 0x3BC, '<I', values[2])
    oracle.write(vehicle + 0x3D0, '<B', values[3])
    return status, values


def read_autopilot(oracle, vehicle):
    mission, temp = oracle.read(vehicle + 0x3BA, '<BB')
    time, = oracle.read(vehicle + 0x3BC, '<I')
    cruise, = oracle.read(vehicle + 0x3D0, '<B')
    return f'{mission} {temp} {time} {cruise}'


def run_prepare(oracle, rng, index):
    time = rng.randrange(1 << 32)
    oracle.start({'time': time}, index)
    vehicle = VEHICLE
    oracle.uc.mem_write(vehicle, bytes(0xA00))
    status, values = write_autopilot(oracle, vehicle, rng)
    oracle.call(PREPARE, [vehicle])
    return (f"prepare {time} {status} {' '.join(str(v) for v in values)} = {' '.join(oracle.calls) or '-'} "
            f"{read_autopilot(oracle, vehicle)}")


def setup_die_in_car(oracle, rng, time):
    vehicle, ped, task = VEHICLE, PEDS, TASK
    oracle.uc.mem_write(vehicle, bytes(0xA00))
    oracle.uc.mem_write(ped, bytes(0x800))
    oracle.uc.mem_write(task, bytes(0x40))
    oracle.write(vehicle, '<I', AUTOMOBILE_VTABLE)
    up_z, move, turn, vehicle_type = random_step_out(rng)
    write_step_out(oracle, vehicle, up_z, move, turn, vehicle_type)
    subclass = rng.choice([0, 0, 0, 3, 4, 9])
    oracle.write(vehicle + 0x594, '<I', subclass)
    status, values = write_autopilot(oracle, vehicle, rng)
    driver = rng.random() < 0.7
    oracle.write(vehicle + 0x460, '<I', ped if driver else PEDS + 0x800)
    oracle.write(ped + 0x58C, '<I', vehicle)
    oracle.write(ped + 0x47C, '<I', HEAP + 0x4000)
    force = rng.random() < 0.1
    oracle.write(ped + 0x478, '<B', 0x80 if force else rng.choice([0, 0x10]))
    created = rng.choice([1, 2, 2, 0])
    oracle.write(ped + 0x484, '<B', created)
    in_vehicle = rng.random() < 0.8
    oracle.write(ped + 0x46C, '<I', 0x100 if in_vehicle else 0)
    weapon = rng.choice([22, 24, 0x33, 31])
    oracle.write(task + 0xC, '<I', weapon)
    head = (f"{fmt_f(up_z)} {fmt_v(move)} {fmt_v(turn)} {vehicle_type} {subclass} {status} "
            f"{' '.join(str(v) for v in values)} {int(driver)} {int(force)} {created} {int(in_vehicle)} {weapon}")
    return vehicle, ped, task, head


def run_first(oracle, rng, index):
    time = rng.randrange(1 << 32)
    appearance = rng.choice([1, 1, 2, 3])
    oracle.start({'time': time, 'appearance': appearance}, index)
    vehicle, ped, task, head = setup_die_in_car(oracle, rng, time)
    oracle.call(FIRST_SUBTASK, [ped], ecx=task)
    result = oracle.uc.reg_read(UC_X86_REG_EAX)
    t_time, t_offset, t_flags = oracle.read(task + 0x10, '<IIH')
    return (f"first {time} {appearance} {head} = {result:x} {' '.join(oracle.calls)} {read_autopilot(oracle, vehicle)} "
            f"{t_time} {t_offset} {t_flags & 0xFF} {t_flags >> 8}")


def run_control(oracle, rng, index):
    time = rng.randrange(1 << 32)
    subtask = rng.choice([0x2C5, 0x2C5, 0x2C5, 0xD6, 0x2C1])
    oracle.start({'time': time, 'appearance': 1, 'subtask': subtask}, index)
    vehicle, ped, task, head = setup_die_in_car(oracle, rng, time)
    oracle.write(SUBTASK_VTABLE + 0x10, '<I', TYPE_STUB)
    oracle.write(SUBTASK, '<I', SUBTASK_VTABLE)
    oracle.write(task + 8, '<I', SUBTASK)
    start = (time - rng.choice([0, 1999, 2000, 2001, rng.randrange(0, 5000)])) & 0xFFFFFFFF
    offset = rng.choice([2000, 2000, 0, rng.randrange(1 << 32)])
    prepared, update = int(rng.random() < 0.85), int(rng.random() < 0.2)
    oracle.write(task + 0x10, '<IIBB', start, offset, prepared, update)
    oracle.call(CONTROL_SUBTASK, [ped], ecx=task)
    result = oracle.uc.reg_read(UC_X86_REG_EAX)
    t_time, t_offset, t_prepared, t_update = oracle.read(task + 0x10, '<IIBB')
    result_text = 'same' if result == SUBTASK else f'{result:x}'
    return (f"control {time} {subtask:x} {start} {offset} {prepared} {update} {head} = {result_text} "
            f"{' '.join(oracle.calls) or '-'} {t_time} {t_prepared} {t_update}")


def run_next(oracle, rng, index):
    subtask = rng.choice([0x2C5, 0xD6, 0x2C1, 0x2C1, 0xD7])
    oracle.start({'subtask': subtask, 'appearance': 1}, index)
    vehicle, ped, task, head = setup_die_in_car(oracle, rng, 0)
    if rng.random() < 0.2:
        oracle.write(ped + 0x58C, '<I', 0)
        head += ' novehicle'
    else:
        head += ' vehicle'
    oracle.write(SUBTASK_VTABLE + 0x10, '<I', TYPE_STUB)
    oracle.write(SUBTASK, '<I', SUBTASK_VTABLE)
    oracle.write(task + 8, '<I', SUBTASK)
    oracle.call(NEXT_SUBTASK, [ped], ecx=task)
    result = oracle.uc.reg_read(UC_X86_REG_EAX)
    return f"next {subtask:x} {head} = {result:x} {' '.join(oracle.calls) or '-'}"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--seed', type=int, default=20261116)
    parser.add_argument('--cases', type=int, default=1000)
    args = parser.parse_args()
    oracle = Oracle(args.exe)
    rng = random.Random(args.seed)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    runs = (run_foot, run_tick, run_jump, run_dead, run_occupant, run_step_out, run_prepare, run_first, run_control,
            run_next)
    with args.fixture.open('w', newline='\n') as out:
        out.write(f'# bodies oracle: exe sha256 {base.EXE_HASH}, unicorn {UNICORN_VERSION}, seed {args.seed}\n')
        index = 0
        for run in runs:
            for _ in range(args.cases):
                out.write(run(oracle, rng, index) + '\n')
                index += 1
    print(f'bodies oracle: {len(runs) * args.cases} cases -> {args.fixture}')


if __name__ == '__main__':
    main()
