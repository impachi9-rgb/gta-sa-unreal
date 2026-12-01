"""Run the pure parts of the 1.0 US ped reactions in Unicorn for tests/ped_reactions_behavior.cpp.

Usage: python tools/prepare_ped_events_oracle.py <gta_sa.exe> <fixture>

What runs, unmodified, on memory the script lays out the way the game's objects are:

- CDecision::MakeDecision (0x6040D0) with CDecisionSimple::MakeDecision (0x6007A0) on random
  decisions, and CDecisionMakerTypes::MakeDecision for a ped (0x606E70) on a table whose every
  decision names its own slot, so the answer tells which decision maker and event index was read;
- CGeneral::GetNodeHeadingFromVector (0x53CDC0), the direction of a flee;
- CPedIntelligence::IsInSeeingRange (0x600C60);
- CCarCtrl::SlowCarDownForPedsSectorList (0x425440) on one vehicle and one ped: the fixture
  records which of its two CEventPotentialGetRunOver it adds to the ped's event group (the horn
  at 0x4259BC, the approach at 0x425ACF) and the call that angers the ped at the player;
- CEventHandler::ComputeVehiclePotentialCollisionResponse (0x4C0BD0) with the real
  CPedGeometryAnalyser routines: the fixture records the task constructors it calls with their
  arguments and the rotations it writes to the ped.

rand() (0x821B1E) is the CRT's generator restarted from the case's seed; the fixture records how
many numbers each case took. Only generated oracle data is written.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import struct

from prepare_collision_oracle import EXE_HASH, Oracle, bits, f32
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

DECISION_MAKE = 0x6040D0
TYPES_MAKE = 0x606E70
NODE_HEADING = 0x53CDC0
IN_SEEING_RANGE = 0x600C60
SLOW_FOR_PEDS = 0x425440
RUN_OVER_RESPONSE = 0x4C0BD0
CRT_RAND = 0x821B1E
EVENT_GROUP_ADD = 0x4AB420
RUN_OVER_CTOR, RUN_OVER_DTOR = 0x4AE1A0, 0x4AE270
ANGER_AT_PLAYER = 0x421050
FIND_PLAYER_VEHICLE, FIND_PLAYER_PED = 0x56E0D0, 0x56E210
TASK_NEW = 0x61A5A0
REGISTER_REFERENCE = 0x571B70
IK_IS_LOOKING, IK_LOOK_AT = 0x6181A0, 0x618970
SET_HEADING = 0x43E0C0
MODEL_INFO_PTRS = 0xA9B0C8
TIME_MS = 0xB7CB84
SCAN_CODE = 0xB7CD78
ADD_FROM_HORN, ADD_FROM_APPROACH = 0x4259C1, 0x425AD4
# Task constructors of the run-over response: name, bytes of arguments, how to read them.
TASK_CTORS = {
    0x6532D0: ('step', 8), 0x6536B0: ('dive', 0x10), 0x48E970: ('handsup', 4), 0x690B80: ('fist', 0),
    0x65B930: ('flee', 0x18), 0x632BD0: ('sequence', 0), 0x667E20: ('heading', 0xC),
}
SEQUENCE_ADD = 0x632D10
MODEL = 400


def hexes(values):
    return ' '.join(f'{bits(v):08x}' for v in values)


class EventsOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.seed = 1
        self.rands = 0
        self.adds = []
        self.anger = 0
        self.players_vehicle = 0
        self.ctors = []
        self.set_heading = 0
        for address in (CRT_RAND, EVENT_GROUP_ADD, RUN_OVER_CTOR, RUN_OVER_DTOR, ANGER_AT_PLAYER, FIND_PLAYER_VEHICLE,
                        FIND_PLAYER_PED, TASK_NEW, REGISTER_REFERENCE, IK_IS_LOOKING, IK_LOOK_AT, SET_HEADING, SEQUENCE_ADD,
                        *TASK_CTORS):
            self.uc.hook_add(UC_HOOK_CODE, self.hook, begin=address, end=address)

    def write(self, address, fmt, *values):
        self.uc.mem_write(address, struct.pack(fmt, *values))

    def ret(self, uc, value, pop=0):
        sp = uc.reg_read(UC_X86_REG_ESP)
        target, = struct.unpack('<I', uc.mem_read(sp, 4))
        uc.reg_write(UC_X86_REG_EAX, value & 0xFFFFFFFF)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
        uc.reg_write(UC_X86_REG_EIP, target)

    def hook(self, uc, address, size, _):
        sp = uc.reg_read(UC_X86_REG_ESP)
        this = uc.reg_read(UC_X86_REG_ECX)
        if address == CRT_RAND:
            self.seed = (self.seed * 214013 + 2531011) & 0xFFFFFFFF
            self.rands += 1
            self.ret(uc, (self.seed >> 16) & 0x7FFF)
        elif address == EVENT_GROUP_ADD:
            self.adds.append(struct.unpack('<I', uc.mem_read(sp, 4))[0])
            self.ret(uc, 0, 8)
        elif address == RUN_OVER_CTOR:
            self.ret(uc, this, 4)
        elif address == RUN_OVER_DTOR:
            self.ret(uc, 0)
        elif address == ANGER_AT_PLAYER:
            self.anger += 1
            self.ret(uc, 0, 4)
        elif address == FIND_PLAYER_VEHICLE:
            self.ret(uc, self.players_vehicle)
        elif address == FIND_PLAYER_PED:
            self.ret(uc, 0)
        elif address == TASK_NEW:
            amount, = struct.unpack('<I', uc.mem_read(sp + 4, 4))
            self.ret(uc, self.alloc(bytes(amount)))
        elif address == REGISTER_REFERENCE:
            self.ret(uc, 0, 4)
        elif address == IK_IS_LOOKING:
            self.ret(uc, 0, 4)
        elif address == IK_LOOK_AT:
            self.ret(uc, 0, 0x2C)
        elif address == SET_HEADING:
            self.set_heading += 1
            self.ret(uc, 0, 4)
        elif address == SEQUENCE_ADD:
            self.ret(uc, 0, 4)
        else:
            name, pop = TASK_CTORS[address]
            args = struct.unpack(f'<{pop // 4}I', uc.mem_read(sp + 4, pop)) if pop else ()
            if name in ('step', 'dive'):
                pointer = args[1] if name == 'step' else args[2]
                self.ctors.append((name, struct.unpack('<3I', uc.mem_read(pointer, 12))))
            elif name == 'handsup':
                self.ctors.append((name, (args[0],)))
            elif name == 'flee':
                self.ctors.append((name, (args[3],)))
            elif name == 'heading':
                self.ctors.append((name, args))
            else:
                self.ctors.append((name, ()))
            self.ret(uc, this, pop)

    def restart(self, seed):
        self.seed = seed
        self.rands = 0

    def matrix(self, right, forward, up, position):
        return self.alloc(struct.pack('<16f', *right, 0, *forward, 0, *up, 0, *position, 0) + bytes(8))

    def code(self, value):
        """A function that returns value (mov eax, imm32; ret)."""
        return self.alloc(b'\xB8' + struct.pack('<I', value) + b'\xC3')


def axes(heading, pitch, roll):
    """The axes of a body turned by heading about z, then pitched and rolled a little."""
    ch, sh = math.cos(heading), math.sin(heading)
    cp, sp = math.cos(pitch), math.sin(pitch)
    cr, sr = math.cos(roll), math.sin(roll)
    forward = (-sh * cp, ch * cp, sp)
    right = (ch * cr + sh * sp * sr, sh * cr - ch * sp * sr, cp * sr)
    up = (right[1] * forward[2] - right[2] * forward[1], right[2] * forward[0] - right[0] * forward[2],
          right[0] * forward[1] - right[1] * forward[0])
    return tuple(map(f32, right)), tuple(map(f32, forward)), tuple(map(f32, up))


def decisions(oracle, out, rng, count):
    task = oracle.alloc(bytes(4))
    facial = oracle.alloc(bytes(4))
    pool = [200, 300, 415, 601, 911, 1000, 1200, 1700, 726, 413, -1]
    for _ in range(count):
        tasks = [rng.choice(pool) for _ in range(6)]
        probabilities = [rng.choice([0, 0, 5, 10, 20, 50, 75, 100, 150, 232, 255]) for _ in range(24)]
        allowed = [rng.choice([0, 1, 1]) for _ in range(12)]
        blob = oracle.alloc(struct.pack('<6i24B12B', *tasks, *probabilities, *allowed))
        source, vehicle = rng.randrange(4), rng.randrange(2)
        avoid = [rng.choice([-1, -1, 1700, 1200, 300, 911]) for _ in range(3)]
        seek = rng.choice([-1, -1, -1, 1200, 1700, 300, 911, 415])
        seed = rng.randrange(1 << 32)
        oracle.restart(seed)
        oracle.write(task, '<i', 0x7FFFFFFF)
        oracle.call(DECISION_MAKE, source, vehicle, *(a & 0xFFFFFFFF for a in avoid), seek & 0xFFFFFFFF, task, facial,
                    ecx=blob)
        result, = oracle.read(task, '<h')
        out.write(f'decision {source} {vehicle} {avoid[0]} {avoid[1]} {avoid[2]} {seek} {seed} '
                  f'{" ".join(map(str, tasks))} {" ".join(map(str, probabilities))} {" ".join(map(str, allowed))} '
                  f'= {result} {oracle.rands}\n')
        oracle.top = blob


def makers(oracle, out, rng, count):
    """Every decision of the table chooses one task that names its slot: maker * 41 + index."""
    size = 0xD4EC + 41 * 0x3C
    table = bytearray(size)

    def fill(offset, maker):
        for index in range(41):
            struct.pack_into('<6i24B12B', table, offset + index * 0x3C, maker * 41 + index, -1, -1, -1, -1, -1,
                             *([100] * 4 + [0] * 20), *([1, 1] + [0] * 10))
    for maker in range(20):
        fill(4 + maker * 0x99C, maker)
    for event in range(96):
        struct.pack_into('<i', table, 0xC034 + 4 * event, (event * 7) % 41)
    fill(0xC1B4, 20)
    fill(0xCB50, 21)
    fill(0xD4EC, 22)
    instance = oracle.alloc(table)
    intelligence = oracle.alloc(bytes(0x300))
    ped = oracle.alloc(bytes(0x7A0))
    oracle.write(ped + 0x47C, '<I', intelligence)
    task = oracle.alloc(bytes(4))
    facial = oracle.alloc(bytes(4))
    for _ in range(count):
        maker = rng.choice([-2, -1, -1] + list(range(20)))
        in_group_maker = rng.choice([-2, -1] + list(range(20)))
        mission = rng.randrange(2)
        in_group = rng.randrange(2)
        event = rng.randrange(96)
        oracle.write(intelligence + 0xB4, '<ii', maker, in_group_maker)
        oracle.write(ped + 0x484, '<B', 2 if mission else 1)
        oracle.restart(1)
        oracle.call(TYPES_MAKE, ped, event, 0, 0, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, in_group, task, facial,
                    ecx=instance)
        result, = oracle.read(task, '<h')
        out.write(f'makers {in_group_maker if in_group else maker} {mission} {event} = {result}\n')


def headings(oracle, out, rng, count):
    for index in range(count):
        if index < 16:
            angle = index * math.pi / 8
            x, y = f32(math.sin(angle) * 5), f32(math.cos(angle) * 5)
        else:
            x, y = f32(rng.uniform(-50, 50)), f32(rng.uniform(-50, 50))
            if rng.random() < 0.1:
                x = 0.0
            if rng.random() < 0.1:
                y = 0.0
        result = oracle.call(NODE_HEADING, bits(x), bits(y)) & 0xFF
        out.write(f'heading {hexes((x, y))} = {result}\n')


def seeing(oracle, out, rng, count):
    intelligence = oracle.alloc(bytes(0x300))
    ped = oracle.alloc(bytes(0x7A0))
    oracle.write(intelligence, '<I', ped)
    point = oracle.alloc(bytes(12))
    mark = oracle.top
    for _ in range(count):
        oracle.top = mark
        heading = rng.uniform(-math.pi, math.pi)
        right, forward, up = axes(heading, 0.0, 0.0)
        position = tuple(f32(rng.uniform(-100, 100)) for _ in range(3))
        oracle.write(ped + 0x14, '<I', oracle.matrix(right, forward, up, position))
        reach = f32(rng.choice([15.0, 15.0, 40.0, rng.uniform(1, 60)]))
        oracle.write(intelligence + 0xC0, '<f', reach)
        distance = rng.choice([reach, rng.uniform(0, 2 * reach)])
        angle = rng.uniform(-math.pi, math.pi)
        target = (f32(position[0] + math.sin(angle) * distance), f32(position[1] + math.cos(angle) * distance),
                  f32(position[2] + rng.uniform(-3, 3)))
        oracle.write(point, '<3f', *target)
        result = oracle.call(IN_SEEING_RANGE, point, ecx=intelligence) & 0xFF
        out.write(f'seeing {hexes(position + forward + (reach,) + target)} = {result}\n')


class Scene:
    """One vehicle and one ped as the routines read them."""

    def __init__(self, oracle):
        self.oracle = oracle
        self.colmodel = oracle.alloc(bytes(0x30))
        info = oracle.alloc(bytes(0x40))
        oracle.write(info + 0x14, '<I', self.colmodel)
        oracle.write(MODEL_INFO_PTRS + 4 * MODEL, '<I', info)
        self.vehicle = oracle.alloc(bytes(0xA00))
        oracle.write(self.vehicle + 0x22, '<h', MODEL)
        self.driver = oracle.alloc(bytes(0x7A0))
        self.intelligence = oracle.alloc(bytes(0x300))
        self.ped = oracle.alloc(bytes(0x7A0))
        oracle.write(self.ped + 0x47C, '<I', self.intelligence)
        oracle.write(self.ped + 0x36, '<B', 3 | 3 << 3)
        oracle.write(self.ped + 0x598, '<I', 4)
        self.mark = oracle.top

    def vehicle_state(self, rng):
        o = self.oracle
        o.top = self.mark
        heading = rng.uniform(-math.pi, math.pi)
        steep = rng.random() < 0.08
        pitch = rng.uniform(-1.5, 1.5) if steep else rng.uniform(-0.25, 0.25)
        roll = rng.uniform(-1.5, 1.5) if steep else rng.uniform(-0.2, 0.2)
        self.right, self.forward, self.up = axes(heading, pitch, roll)
        self.position = (f32(rng.uniform(-2500, 2500)), f32(rng.uniform(-2500, 2500)), f32(rng.uniform(0, 40)))
        o.write(self.vehicle + 0x14, '<I', o.matrix(self.right, self.forward, self.up, self.position))
        speed = rng.choice([0.0, rng.uniform(-0.2, 0.9), rng.uniform(-0.06, 0.06), rng.uniform(0.2, 0.5)])
        slide = rng.choice([0.0, 0.0, rng.uniform(-0.1, 0.1)])
        self.speed = tuple(f32(self.forward[i] * speed + self.right[i] * slide) for i in range(3))
        o.write(self.vehicle + 0x44, '<3f', *self.speed)
        half_x, half_y = rng.uniform(0.7, 1.4), rng.uniform(1.6, 3.5)
        self.box_min = (f32(-half_x), f32(-half_y - rng.uniform(0, 0.4)), f32(-rng.uniform(0.5, 0.9)))
        self.box_max = (f32(half_x + rng.uniform(0, 0.1)), f32(half_y), f32(rng.uniform(0.6, 1.4)))
        o.write(self.colmodel, '<6f', *self.box_min, *self.box_max)
        return speed

    def place_ped(self, position, heading):
        o = self.oracle
        self.ped_position = tuple(map(f32, position))
        self.ped_right, self.ped_forward, up = axes(heading, 0.0, 0.0)
        o.write(self.ped + 0x14, '<I', o.matrix(self.ped_right, self.ped_forward, up, self.ped_position))

    def local(self, ahead, side, height):
        return tuple(self.position[i] + self.forward[i] * ahead + self.right[i] * side + self.up[i] * height
                     for i in range(3))


def danger(oracle, out, rng, count):
    scene = Scene(oracle)
    node = oracle.alloc(struct.pack('<II', scene.ped, 0))
    head = oracle.alloc(struct.pack('<I', node))
    limit = oracle.alloc(bytes(4))
    scene.mark = oracle.top
    totals = [0, 0, 0]
    for _ in range(count):
        speed = scene.vehicle_state(rng)
        vehicle_type = rng.choice([0, 0, 0, 0, 9, 9, 6, 4, 3, 5, 1])
        style = rng.choice([0, 0, 0, 1, 2, 3, 4, 5, 6])
        status = rng.choice([0, 1, 3, 3, 4, 5])
        players = rng.random() < 0.3
        horn = rng.choice([0, 0, 0, 1, 37])
        driver = rng.choice([0, 1, 2])   # none, the player, a civilian
        oracle.write(scene.vehicle + 0x590, '<I', vehicle_type)
        oracle.write(scene.vehicle + 0x3B9, '<B', style)
        oracle.write(scene.vehicle + 0x3BB, '<BI', 0, 0)
        oracle.write(scene.vehicle + 0x3DB, '<B', 0)
        oracle.write(scene.vehicle + 0x36, '<B', 2 | status << 3)
        oracle.write(scene.vehicle + 0x514, '<I', horn)
        oracle.write(scene.vehicle + 0x460, '<I', scene.driver if driver else 0)
        oracle.write(scene.driver + 0x598, '<I', 0 if driver == 1 else 4)
        oracle.players_vehicle = scene.vehicle if players else 0
        reach = abs(speed) * 50
        kind = rng.randrange(6)
        if kind == 0:      # in the way, around the warning range
            ahead = math.copysign(scene.box_max[1] + rng.uniform(0, 1.3) * reach + rng.uniform(-0.2, 0.5), speed or 1)
            side = rng.uniform(-1.4, 1.4) * (scene.box_max[0] + 0.35)
        elif kind == 1:    # beside or behind
            ahead = rng.uniform(-12, 12)
            side = rng.uniform(-8, 8)
        elif kind == 2:    # around the horn's 7 m
            angle = rng.uniform(-math.pi, math.pi)
            distance = rng.uniform(5, 9)
            ahead, side = math.cos(angle) * distance, math.sin(angle) * distance
        elif kind == 3:    # at the edge of the scan box
            ahead, side = rng.uniform(-60, 60), rng.uniform(-60, 60)
        else:
            ahead = math.copysign(rng.uniform(0, 30), speed or 1)
            side = rng.uniform(-3, 3)
        height = rng.choice([0.0, 0.3, rng.uniform(-7, 7), rng.uniform(-3.5, 3.5)])
        scene.place_ped(scene.local(ahead, side, height), rng.uniform(-math.pi, math.pi))
        uses_collision = rng.random() < 0.95
        oracle.write(scene.ped + 0x1C, '<I', 1 if uses_collision else 0)
        oracle.write(scene.ped + 0x2C, '<H', 0)
        oracle.write(SCAN_CODE, '<H', 7)
        radius = 44.0 if players else 11.0
        box = (f32(scene.position[0] - radius), f32(scene.position[1] - radius), f32(radius + scene.position[0]),
               f32(radius + scene.position[1]))
        cruise = f32(rng.uniform(8, 30))
        oracle.write(limit, '<f', cruise)
        oracle.write(TIME_MS, '<I', 100000)
        oracle.adds, oracle.anger = [], 0
        oracle.call(SLOW_FOR_PEDS, head, scene.vehicle, *(bits(v) for v in box), limit, bits(cruise))
        horn_event = int(ADD_FROM_HORN in oracle.adds)
        approach = int(ADD_FROM_APPROACH in oracle.adds)
        if len(oracle.adds) != horn_event + approach:
            raise RuntimeError(f'unexpected CEventGroup::Add callers {[hex(a) for a in oracle.adds]}')
        totals[0] += horn_event
        totals[1] += approach
        totals[2] += oracle.anger
        out.write(f'danger {hexes(scene.right + scene.forward + scene.position + scene.speed)} '
                  f'{hexes((scene.box_max[0], scene.box_max[1]))} {vehicle_type} {style} {status} {int(players)} {horn} '
                  f'{driver} {hexes(scene.ped_position)} {int(uses_collision)} = {horn_event} {approach} {oracle.anger}\n')
    return totals


def run_over(oracle, out, rng, count):
    scene = Scene(oracle)
    handler = oracle.alloc(bytes(0x40))
    oracle.write(handler, '<I', scene.ped)
    event = oracle.alloc(bytes(0x20))
    oracle.write(event + 0x14, '<I', scene.vehicle)
    # An event of the handler history: a vtable whose GetEventType answers 12 or 15.
    history = {}
    for kind in (12, 15):
        vtable = oracle.alloc(struct.pack('<8I', *([oracle.code(kind)] * 8)))
        history[kind] = oracle.alloc(struct.pack('<I', vtable) + bytes(0x20))
    scene.mark = oracle.top
    kinds = {}
    for _ in range(count):
        speed = scene.vehicle_state(rng)
        status = rng.choice([0, 0, 0, 3, 5])
        horn = rng.choice([0, 0, 1, 50])
        oracle.write(scene.vehicle + 0x36, '<B', 2 | status << 3)
        oracle.write(scene.vehicle + 0x514, '<I', horn)
        where = rng.randrange(4)
        if where == 0:     # in front of the bumper it moves with, within two seconds
            ahead = math.copysign(scene.box_max[1] + 0.35 + rng.uniform(0, 2.4) * abs(speed) * 50, speed or 1)
            side = rng.uniform(-1.3, 1.3) * scene.box_max[0]
        elif where == 1:
            ahead = rng.uniform(-40, 40)
            side = rng.uniform(-6, 6)
        elif where == 2:   # close to a corner
            ahead = math.copysign(scene.box_max[1] + rng.uniform(0.2, 3.0), speed or 1)
            side = rng.choice([-1, 1]) * (scene.box_max[0] + rng.uniform(-0.9, 0.5))
        else:
            ahead, side = rng.uniform(-8, 8), rng.uniform(-4, 4)
        position = scene.local(ahead, side, rng.uniform(-0.5, 0.5))
        scene.place_ped(position, rng.uniform(-math.pi, math.pi))
        created_by = rng.choice([1, 1, 1, 2])
        ped_type = rng.choice([4, 4, 5, 6, 7])
        current = rng.choice([0, 0, 0, 12, 15])
        temporary = current == 12 or (current and rng.random() < 0.5)
        oracle.write(scene.ped + 0x484, '<B', created_by)
        oracle.write(scene.ped + 0x598, '<I', ped_type)
        oracle.write(scene.ped + 0x46C, '<I', 0)
        oracle.write(scene.ped + 0x558, '<2f', 0.0, 0.0)
        oracle.write(scene.intelligence + 0x3C, '<II', 0 if temporary or not current else history[current],
                     history[current] if temporary and current else 0)
        oracle.write(handler + 0x24, '<I', 0)
        oracle.write(handler + 0x30, '<I', 0)
        seed = rng.randrange(1 << 32)
        oracle.restart(seed)
        oracle.ctors, oracle.set_heading = [], 0
        top = oracle.top
        oracle.call(RUN_OVER_RESPONSE, event, 0, 0, ecx=handler)
        oracle.top = top
        current_rotation, aiming_rotation = oracle.read(scene.ped + 0x558, '<2I')
        names = '+'.join(name for name, _ in oracle.ctors) or 'none'
        kinds[names] = kinds.get(names, 0) + 1
        values = []
        for name, args in oracle.ctors:
            values.extend(args)
        values = (values + [0, 0, 0])[:3]
        out.write(f'runover {hexes(scene.right + scene.forward + scene.up + scene.position + scene.speed)} '
                  f'{hexes(scene.box_min + scene.box_max)} {status} {horn} {hexes(scene.ped_position + scene.ped_forward)} '
                  f'{created_by} {ped_type} {current} {seed} = {names} {values[0]:08x} {values[1]:08x} {values[2]:08x} '
                  f'{current_rotation:08x} {aiming_rotation:08x} {oracle.set_heading} {oracle.rands}\n')
    return kinds


def prepare(args):
    if hashlib.sha256(args.exe.read_bytes()).hexdigest() != EXE_HASH:
        raise ValueError('Executable bytes differ from the reviewed 1.0 US image')
    oracle = EventsOracle(args.exe)
    rng = random.Random(0x50454452)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        decisions(oracle, out, rng, args.decisions)
        makers(oracle, out, rng, 400)
        headings(oracle, out, rng, 2000)
        seeing(oracle, out, rng, 3000)
        totals = danger(oracle, out, rng, args.danger)
        kinds = run_over(oracle, out, rng, args.responses)
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION,
                'decisions': args.decisions, 'danger_cases': args.danger, 'danger_horn_events': totals[0],
                'danger_approach_events': totals[1], 'danger_anger_calls': totals[2], 'run_over_responses': kinds,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original routines on laid-out objects, rand() restarted per case'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{args.decisions} decisions, {args.danger} danger cases ({totals[0]} horn, {totals[1]} approach, '
          f'{totals[2]} anger), run-over responses {kinds}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--decisions', type=int, default=20000)
    parser.add_argument('--danger', type=int, default=20000)
    parser.add_argument('--responses', type=int, default=12000)
    prepare(parser.parse_args())
