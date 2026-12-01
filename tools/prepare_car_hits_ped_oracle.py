"""Run the 1.0 US "vehicle knocks a ped down" code in Unicorn: collision scan, CPed::KillPedWithCar,
the damage event and the fall or death that answers it.

Usage: python tools/prepare_car_hits_ped_oracle.py <gta_sa.exe> <content dir> <fixture> [--upstream DIR]

Builds on tools/prepare_ped_fall_oracle.py (the same floor scenes, clump, clips, real
CPedIntelligence, CEventHandler::HandleEvents, CTaskManager and ped physics) and adds a vehicle: a
CVehicle-sized block with the fields the code reads (matrix, speeds, mass, turn mass, centre of
mass, status, type, sub type, handling flags, driver, the bounding box of its collision model). It
is in no sector list, so the ped's own collision never touches it; what a collision would leave is
written by the harness:

- "scan": before a frame the ped's collision record names the vehicle (m_pDamageEntity,
  m_fDamageIntensity, the impact normal). CPedIntelligence::ProcessFirst (0x6073A0), a stub in the
  fall oracle, then runs the original CCollisionEventScanner::ScanForCollisionEvents (0x604500)
  from CPed::ProcessControl, which decides whether CPed::KillPedWithCar (0x5F0360) is called.
- "pass": between two frames the original KillPedWithCar is called directly with an intensity, as
  the vehicle's own collision pass does (CPhysical::ProcessCollisionSectorList 0x54C5CC).

Everything KillPedWithCar reaches runs unmodified: CEventDamage's constructor and AffectsPed,
CPedDamageResponseCalculator, CEventGroup::Add, CPhysical::ApplyForce on the vehicle; in the
following frames CEventHandler::ComputeDamageResponse (0x4C0170), CTaskComplexFallAndGetUp,
CTaskSimpleFall, CTaskSimpleGetUp and CTaskComplexDie. rand (0x821B1E) inside KillPedWithCar takes
the values the fixture lists. Replaced services (recorded where they matter): the vehicle's audio
events, CPed::Say, CPad::StartShake, CCrime::ReportCrime, CAutomobile::RemoveBonnetInPedCollision
(returns a blank object in some scenes), CLocalisation::KnockDownPeds (true),
CEventGotKnockedOverByCar::AffectsPed (false: its response is not ported; counted), CEventDeath
(not added to the group: its response is not ported; counted), CEventVehicleCollision (the scan
raises it for a ped that is not the player against a slow vehicle; its response,
CEventHandler::ComputeVehicleCollisionResponse, is not ported: not added, counted),
IsVehiclePointerValid (true for the vehicle, which has no collision data, so CTaskSimpleGetUp
finds a lying ped clear of it at its next eighth-frame test), CInterestingEvents::Add,
CEventHandler::RegisterKill, CEventDamage::ProcessDamage.

After every frame the fixture holds what the fall oracle holds (ped physics, event group, task
trees, associations) with the physical-response and persistent task slots added, and a line with
the vehicle's speeds, the recorded calls, the damage event and the ped's health. The fixture is
derived data and stays in the build directory.
"""
import argparse
import json
import math
from pathlib import Path
import random
import struct

import prepare_ped_fall_oracle as pf
import prepare_ped_jump_oracle as pj
import prepare_ped_physics_oracle as ppo
from prepare_anim_manager_oracle import GROUPS, NUM_DEFINITIONS, setup_blocks
from prepare_anim_oracle import skin
from anim_oracle import FAKE_CLUMP, f32, hexf
from surfaces_handling_oracle import identity
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

SOURCES = dict(pf.SOURCES)
SOURCES.update({
    'Tasks/TaskTypes/TaskComplexFallAndGetUp.cpp': 'f99b0d738342352e575b5e7829245a773d46a90bae22ef5167f4edd54ae6f1f3',
    'Tasks/TaskTypes/TaskSimpleKillPedWithCar.cpp': '9d125fd1dbe6c064972b4b62e3c32ca1540f817bf9c8e11ececc1ca0fd17954c',
    'Events/EventGotKnockedOverByCar.cpp': '0e73a9fe0c64add49e14b3a767477537b42efa3750dcc2a61d3f69fd2be25b14',
    'Events/EventDamage.cpp': '42aaea96b55148f175c882d8c44f36fcb2ecdc17b9f56796a308bc20e9780661',
})
KILL_PED_WITH_CAR, KILL_END = 0x5F0360, 0x5F1309
SCAN_FOR_COLLISION_EVENTS = 0x604500
PROCESS_FIRST = 0x6073A0
EVENT_DAMAGE_VTABLE, EVENT_IN_AIR_VTABLE, EVENT_DEATH_VTABLE = 0x85AD78, 0x85B3C0, 0x85ADC0
EVENT_VEHICLE_COLLISION_VTABLE = 0x85AC28
EVENT_DAMAGE_CTOR, EVENT_DAMAGE_AFFECTS = 0x4AD830, 0x4B35A0
SAY = 0x5EFFE0
PLAYERS = 0xB7CD98
CAR_MODEL = 1500
SCAN_TRAMPOLINE = pf.TRAMPOLINE + 0x200
# Services replaced for the whole run: address -> bytes the callee pops.
SERVICES = {
    0x56E0D0: 0,    # FindPlayerVehicle
    0x60A040: 4,    # CPlayerPed::AnnoyPlayerPed
    0x56D290: 0,    # CLocalisation::KnockDownPeds
    0x56D2C0: 0,    # CLocalisation's flag the calculator reads for explosives
    0x4F6420: 8,    # CAEVehicleAudioEntity::AddAudioEvent
    0x532010: 0,    # CCrime::ReportCrime
    0x53FB70: 0,    # CPad::GetPad
    0x53F920: 0xC,  # CPad::StartShake
    0x6AA200: 0,    # CAutomobile::RemoveBonnetInPedCollision
    0x4B1C70: 4,    # CEventGotKnockedOverByCar::AffectsPed
    0x602590: 8,    # CInterestingEvents::Add
    0x4B9340: 0,    # CEventHandler::RegisterKill
    0x4B3A20: 4,    # CEventDamage::ProcessDamage
    0x6E38F0: 0,    # IsVehiclePointerValid
}
# The move, fall and get-up clips of the fall oracle plus the knock-down clips 22..27 and the
# floor hits of a death on the ground.
PAIRS = pf.PAIRS + [(0, n) for n in (15, 17, 22, 23, 24, 25, 27, 36, 39)]


def hexes(values):
    return ' '.join(hexf(v) for v in values)


class CarHitsPedOracle(pf.FallOracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.car = 0
        self.scene_player = False
        self.player_vehicle = False
        self.bonnet = 0
        self.window = False       # inside a scan or a direct KillPedWithCar call
        self.scan_now = False
        self.rands = []
        self.reset_records()
        self.knocked_over = 0
        self.kills = 0
        self.deaths = 0
        self.vehicle_collisions = 0
        # CPedIntelligence::ProcessFirst -> the collision scanner: push the event group and the ped,
        # this = the scanner at +0x260, call, ret.
        code = bytes([0x8D, 0x91, 0x68, 0, 0, 0, 0x52, 0xFF, 0x31, 0x81, 0xC1, 0x60, 0x02, 0, 0])
        code += b'\xE8' + struct.pack('<i', SCAN_FOR_COLLISION_EVENTS - (SCAN_TRAMPOLINE + len(code) + 5))
        self.scan_return = SCAN_TRAMPOLINE + len(code)
        code += b'\xC3'
        self.uc.mem_write(SCAN_TRAMPOLINE, code)
        self.pad = self.alloc(0x200)
        for address in list(SERVICES) + [KILL_PED_WITH_CAR, self.scan_return]:
            self.uc.hook_add(UC_HOOK_CODE, self.car_hook, begin=address, end=address)

    def reset_records(self):
        self.audio, self.said, self.shake, self.crime, self.event = [], [], None, -1, None

    def skip(self, uc, address, size, _):
        if address in (EVENT_DAMAGE_CTOR, EVENT_DAMAGE_AFFECTS):
            return  # the original constructor and AffectsPed
        if address == PROCESS_FIRST and self.scan_now:
            self.scan_now = False
            self.window = True
            uc.reg_write(UC_X86_REG_EIP, SCAN_TRAMPOLINE)
            return
        if address == SAY and self.window:
            self.said.append(self.read(uc.reg_read(UC_X86_REG_ESP) + 4, '<I')[0])
        super().skip(uc, address, size, _)

    def fall_hook(self, uc, address, size, _):
        sp = uc.reg_read(UC_X86_REG_ESP)
        if address == pf.CRT_RAND:
            caller, = self.read(sp, '<I')
            if KILL_PED_WITH_CAR <= caller < KILL_END:
                self.ret(uc, self.rands.pop(0) if self.rands else 0)
                return
        elif address == pf.EVENT_GROUP_ADD and self.read(self.read(sp + 4, '<I')[0], '<I')[0] == EVENT_DEATH_VTABLE:
            # CEventDeath of CTaskSimpleDie: its response (the ped is dead) is not ported; dropped.
            self.deaths += 1
            self.ret(uc, 0, 8)
            return
        elif address == pf.EVENT_GROUP_ADD and                 self.read(self.read(sp + 4, '<I')[0], '<I')[0] == EVENT_VEHICLE_COLLISION_VTABLE:
            # CEventVehicleCollision of the scan (a ped that is not the player, a slow vehicle): its
            # response (CEventHandler::ComputeVehicleCollisionResponse 0x4BD6A0) is not ported; dropped.
            self.vehicle_collisions += 1
            self.ret(uc, 0, 8)
            return
        elif address == pf.EVENT_GROUP_ADD and self.window:
            event, = self.read(sp + 4, '<I')
            if self.read(event, '<I')[0] == EVENT_DAMAGE_VTABLE:
                weapon, piece, side = self.read(event + 0x1C, '<iiB')
                group, anim, blend, speed, health, armour = self.read(event + 0x28, '<iiIIII')
                flags = self.read(event + 0x40, '<4B')
                self.event = (f'{weapon} {piece} {side} {group} {anim} {blend:08x} {speed:08x} {health:08x} '
                              f'{armour:08x} ' + ' '.join(map(str, flags)))
        super().fall_hook(uc, address, size, _)

    def car_hook(self, uc, address, size, _):
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda i: self.read(sp + 4 + 4 * i, '<I')[0]
        if address == KILL_PED_WITH_CAR:
            self.kills += 1
            return
        if address == self.scan_return:
            self.window = False
            return
        value = 0
        if address == 0x56E0D0:
            value = self.car if self.player_vehicle else 0
        elif address in (0x56D290, 0x56D2C0):
            value = 1
        elif address == 0x4F6420:
            self.audio.append(arg(0))
        elif address == 0x532010:
            self.crime = arg(0)
        elif address == 0x53FB70:
            value = self.pad
        elif address == 0x53F920:
            self.shake = (arg(0) & 0xFFFF, arg(1) & 0xFF)
        elif address == 0x6AA200:
            value = self.bonnet
        elif address == 0x6E38F0:
            value = int(arg(0) == self.car)
        elif address == 0x4B1C70:
            event = uc.reg_read(UC_X86_REG_ECX)
            ped = arg(0)
            state, = self.read(ped + 0x530, '<i')
            if self.read(event + 0x14, '<I')[0] and self.read(ped + 0x598, '<i')[0] not in (0, 1) and \
                    state not in (0x36, 0x37):
                self.knocked_over += 1
        self.ret(uc, value, SERVICES[address])

    # --- the vehicle --------------------------------------------------------------------------

    def create_car(self, v):
        car = self.alloc(0xA00)
        mat = self.alloc(struct.pack('<16f', *v['right'], 0, *v['forward'], 0, *v['up'], 0, *v['position'], 0) +
                         bytes(8))
        colmodel = self.alloc(struct.pack('<6f4f', *v['boxMin'], *v['boxMax'], 0.0, 0.0, 0.0, 4.0) + bytes(8))
        self.model_info(CAR_MODEL, colmodel)
        handling = self.alloc(0x100)
        self.write(handling + 0xCC, '<I', v['handlingFlags'])
        self.write(car + 0x14, '<I', mat)
        self.write(car + 0x1C, '<I', v['entityFlags'])
        self.write(car + 0x22, '<h', CAR_MODEL)
        self.uc.mem_write(car + 0x36, bytes([2 | v['status'] << 3]))
        self.write(car + 0x40, '<I', v['physicalFlags'])
        self.write(car + 0x44, '<3f', *v['move'])
        self.write(car + 0x50, '<3f', *v['turn'])
        self.write(car + 0x8C, '<2f', v['mass'], v['turnMass'])
        self.write(car + 0xA4, '<3f', *v['com'])
        self.write(car + 0x384, '<I', handling)
        self.write(car + 0x460, '<I', self.alloc(0x40) if v['driver'] else 0)
        self.uc.mem_write(car + 0x48B, b'\xFF')
        self.write(car + 0x590, '<2I', v['type'], v['subType'])
        self.car = car
        self.player_vehicle = bool(v['playerVehicle'])
        self.bonnet = 0
        if v['bonnet']:
            self.bonnet = self.alloc(0x200)
            bmat = self.alloc(struct.pack('<16f', 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0) + bytes(8))
            self.write(self.bonnet + 0x14, '<I', bmat)
            self.write(self.bonnet + 0x8C, '<2f', 10.0, 10.0)
        return car

    def car_line(self, v, health, armour):
        floats = v['right'] + v['forward'] + v['up'] + v['position'] + v['move'] + v['turn'] + \
            (v['mass'], v['turnMass']) + v['com'] + v['boxMin'] + v['boxMax'] + (health, armour)
        ints = (v['entityFlags'], v['physicalFlags'], v['status'], v['type'], v['subType'], v['handlingFlags'],
                v['driver'], v['playerVehicle'], v['bonnet'])
        return 'car ' + hexes(floats) + ' ' + ' '.join(map(str, ints))

    def result_line(self, ped):
        car = self.car
        ignored, = self.read(ped + 0x128, '<I')
        bonnet = hexes(self.read(self.bonnet + 0x44, '<3f')) if self.bonnet else '-'
        shake = f'{self.shake[0]} {self.shake[1]}' if self.shake else '-'
        line = (f"carstate {hexes(self.read(car + 0x44, '<3f'))} {hexes(self.read(car + 0x50, '<3f'))} | "
                f"{','.join(map(str, self.audio)) or '-'} | {','.join('%x' % s for s in self.said) or '-'} | {shake} | "
                f"{self.crime} | {bonnet} | {'car' if ignored == car else ('none' if not ignored else 'other')} "
                f"{self.read(self.intelligence + 0x260, '<B')[0]} {hexes(self.read(ped + 0x540, '<f'))} "
                f"{hexes(self.read(ped + 0x548, '<f'))} {self.read(ped + 0x760, '<B')[0]} | {self.kills} "
                f"{self.knocked_over} {self.deaths} {self.vehicle_collisions} | {self.event or '-'}")
        self.reset_records()
        return line

    # --- the fixture lines with every task slot -------------------------------------------------

    def tree_line(self, slot, listed):
        root, = self.read(self.intelligence + 4 + 4 * slot, '<I')
        ref = lambda a: listed.index(a) if a in listed else (-1 if a == 0 else -2)
        parts = []
        task = root
        while task:
            kind = self.task_type(task)
            if kind == 0xD0:
                fields = ' '.join(map(str, self.read(task + 0xC, '<3i')))
            elif kind == 0xCF:
                finished, anim_id, group, anim, total, current = self.read(task + 8, '<BxxxiiIiI')
                fields = f'{finished} {anim_id} {group} {ref(anim)} {total} {current}'
            elif kind == 0xCD:
                got_up, finished, anim = self.read(task + 8, '<BBxxI')
                fields = f'{got_up} {finished} {ref(anim)}'
            elif kind == 0xF0:
                fields = ' '.join(map(str, self.read(task + 0xC, '<3B')))
            elif kind == 0xF1:
                anim, minz, flags, counter, start, interval, started, stopped = self.read(task + 0x1C, '<IIBxxxiIIBB')
                fields = f'{flags & 7} {ref(anim)} {minz:08x} {counter} {start} {interval} {started} {stopped}'
            elif kind == 0xF2:
                anim, anim_id, flags = self.read(task + 8, '<IiB')
                fields = f'{anim_id} {flags & 1} {(flags >> 1) & 1} {(flags >> 2) & 1} {ref(anim)}'
            else:
                fields = '?'
            parts.append(f'{kind:x}: {fields}')
            task = self.read(task + 8, '<I')[0] if kind in (0xD0, 0xD9, 0xF0) else 0
        return f'tree {slot} ' + (' / '.join(parts) if parts else 'none')

    def events_line(self):
        group = self.intelligence + 0x68
        count, = self.read(group + 8, '<I')
        known = {EVENT_IN_AIR_VTABLE: 0x21, EVENT_DAMAGE_VTABLE: 9}
        events = []
        for i in range(count):
            event, = self.read(group + 0xC + 4 * i, '<I')
            if not event:
                events.append('x')
                continue
            vtable, time_active, valid = self.read(event, '<IiB')
            events.append(f'{time_active}:{valid}' if vtable in known else f'other{vtable:x}')
        aborted, nontemp, temp, stored = self.read(self.intelligence + 0x38, '<4I')
        slots = self.read(self.intelligence + 4, '<5I')
        kind = lambda e: known.get(self.read(e, '<I')[0], 'other') if e else -1
        which = 'none' if not aborted else (f'slot{slots.index(aborted)}' if aborted in slots else 'other')
        return f"events {count} {' '.join(events)} | {kind(temp)} {kind(nontemp)} {kind(stored)} {which}"


def unit(v):
    length = math.sqrt(sum(c * c for c in v)) or 1.0
    return tuple(c / length for c in v)


def make_car(rng, ped_position, ped_heading, ped_type):
    """A vehicle near the ped: ahead of it, at one of its sides or behind it, moving forwards,
    backwards or across, level or pitched."""
    heading = rng.uniform(-math.pi, math.pi)
    pitch = rng.choice([0.0, 0.0, 0.0, 0.05, -0.05, 0.3, -0.35])
    c, s = math.cos(heading), math.sin(heading)
    forward = (-s * math.cos(pitch), c * math.cos(pitch), math.sin(pitch))
    right = (c, s, 0.0)
    up = (right[1] * forward[2] - right[2] * forward[1], right[2] * forward[0] - right[0] * forward[2],
          right[0] * forward[1] - right[1] * forward[0])
    half_x = rng.uniform(0.85, 1.25)
    box_min = (f32(-half_x), f32(-rng.uniform(2.0, 3.2)), f32(-rng.uniform(0.5, 0.9)))
    box_max = (f32(half_x), f32(rng.uniform(2.0, 3.2)), f32(rng.uniform(0.6, 1.3)))
    other = ped_type != 0  # a ped that is not the player: the bonnet and run-over branches
    where = rng.choice(['front', 'front', 'front', 'front', 'side', 'side', 'back', 'corner'] if other else
                       ['front', 'front', 'front', 'side', 'side', 'back', 'corner'])
    if where == 'front':
        local = (rng.uniform(-0.95, 0.95) * half_x, box_max[1] + rng.uniform(0.1, 0.7))
    elif where == 'back':
        local = (rng.uniform(-0.95, 0.95) * half_x, box_min[1] - rng.uniform(0.1, 0.7))
    elif where == 'side':
        local = (rng.choice([-1, 1]) * (half_x + rng.uniform(0.02, 0.5)), rng.uniform(box_min[1], box_max[1]) * 1.1)
    else:
        local = (rng.choice([-1, 1]) * (half_x + rng.uniform(-0.1, 0.3)),
                 rng.choice([box_min[1], box_max[1]]) * rng.uniform(0.8, 1.15))
    height = rng.choice([0.0, 0.2, -0.2, 0.45, rng.uniform(-0.5, 0.5)])
    # The ped is at local (x, y, height) of the vehicle.
    position = tuple(f32(ped_position[i] - right[i] * local[0] - forward[i] * local[1] - up[i] * height)
                     for i in range(3))
    speed = rng.choice([0.0, 0.02, 0.04, 0.08, 0.15, 0.3, 0.5, 0.9]) * rng.uniform(0.8, 1.2)
    direction = rng.choice(['forward'] * (8 if other else 3) + ['reverse', 'left', 'right', 'at ped'])
    if direction == 'forward':
        move = tuple(forward[i] * speed for i in range(3))
    elif direction == 'reverse':
        move = tuple(-forward[i] * speed for i in range(3))
    elif direction == 'left':
        move = tuple((-right[i] * 0.9 + forward[i] * 0.3) * speed for i in range(3))
    elif direction == 'right':
        move = tuple((right[i] * 0.9 + forward[i] * 0.3) * speed for i in range(3))
    else:
        to_ped = unit(tuple(ped_position[i] - position[i] for i in range(3)))
        move = tuple(to_ped[i] * speed for i in range(3))
    vehicle_type = rng.choice([0, 0, 0, 0, 0, 0, 0, 9, 5, 6])
    sub_type = vehicle_type if vehicle_type != 0 or rng.random() < 0.9 else 4
    return {
        'right': tuple(map(f32, right)), 'forward': tuple(map(f32, forward)), 'up': tuple(map(f32, up)),
        'position': position, 'move': tuple(map(f32, move)),
        'turn': tuple(f32(rng.uniform(-0.01, 0.01)) for _ in range(3)),
        'mass': f32(rng.choice([400.0, 1200.0, 1600.0, 1700.0, 3500.0, 8500.0])),
        'turnMass': f32(rng.choice([900.0, 3000.0, 4500.0, 14000.0])),
        'com': (0.0, f32(rng.uniform(-0.3, 0.3)), f32(rng.uniform(-0.4, 0.0))),
        'boxMin': box_min, 'boxMax': box_max,
        'entityFlags': 1, 'physicalFlags': rng.choice([2, 2, 2, 6]), 'status': rng.choice([0, 3, 3, 4]),
        'type': vehicle_type, 'subType': sub_type, 'handlingFlags': rng.choice([0, 0, 0, 8]),
        'driver': int(rng.random() < 0.7), 'playerVehicle': int(ped_type != 0 and rng.random() < 0.4),
        'bonnet': int(vehicle_type == 0 and rng.random() < 0.3),
    }, where, direction


def run_scene(oracle, args, number, rng, emit, stats):
    oracle.heap = oracle.scene_mark
    oracle.buildings = []
    oracle.damage = []
    oracle.reset_records()
    oracle.kills = oracle.knocked_over = oracle.deaths = oracle.vehicle_collisions = 0
    oracle.window = oracle.scan_now = False
    oracle.rands = []
    oracle.clear_sectors()
    emit('world')
    centre = (f32(50 * rng.randrange(-40, 40) + rng.uniform(-3, 3)),
              f32(50 * rng.randrange(-40, 40) + rng.uniform(-3, 3)))
    base_z = f32(rng.uniform(0, 40))
    heading = f32(rng.uniform(-math.pi, math.pi))
    shape = pj.Shape()
    shape.floor(-30, -30, 30, 30, 0.0, rng.choice([0, 1, 4, 9]))
    if rng.random() < 0.25:
        shape.wall_facing_minus_y(-30, 30, rng.uniform(1.0, 2.5), 0.0, 4.0, 0)  # a wall to be pressed against
    model = shape.model()
    matrix = pj.rotation_matrix(heading, (centre[0], centre[1], base_z))
    oracle.add_building(model, matrix)
    emit(pj.synth_line(model))
    emit('place', *('%08x' % pj.bits(v) for row in matrix for v in row))
    start = tuple(f32(v) for v in ppo.transform(matrix, (rng.uniform(-0.5, 0.5), rng.uniform(-0.5, 0.5), 1.0)))
    ped_type = 0 if rng.random() < 0.5 else 7
    oracle.clump(oracle.bones, 8, True)
    ped = oracle.create_ped(ped_type, start, heading)
    oracle.make_intelligence(ped)
    oracle.write(ped + 0x18, '<I', FAKE_CLUMP)
    oracle.write(oracle.data + 0xC, '<I', ped + 0x4D8)
    move = rng.choice(['idle', 'idle', 'walk', 'walk', 'run', 'sprint'])
    ped_state = 1
    oracle.write(ped + 0x530, '<i', ped_state)
    move_state = {'idle': 1, 'walk': 4, 'run': 6, 'sprint': 7}[move]
    oracle.write(ped + 0x534, '<i', move_state)
    health = f32(rng.choice([100.0, 100.0, 100.0, 60.0, 12.0, 6.0, 176.0]))
    armour = f32(rng.choice([0.0, 0.0, 0.0, 25.0, 100.0]))
    oracle.write(ped + 0x540, '<3f', health, 100.0, armour)
    oracle.uc.mem_write(ped + 0x760, b'\xFF')
    stats_block = oracle.alloc(0x40)
    oracle.write(stats_block + 0x2C, '<f', 1.0)
    oracle.write(ped + 0x59C, '<I', stats_block)
    oracle.scene_player = ped_type == 0
    oracle.uc.mem_write(PLAYERS, bytes(0x190))
    oracle.write(0xB7CD74, '<B', 0)
    if ped_type == 0:
        oracle.write(PLAYERS, '<I', ped)
        oracle.write(oracle.read(ped + 0x480, '<I')[0] + 0x34, '<B', 0x10)  # m_bCanBeDamaged
    mbr = f32(rng.choice([0.0, 1.0, 1.6, 2.0]))
    if ped_type == 0:
        oracle.write(oracle.read(ped + 0x480, '<I')[0] + 0x14, '<f', mbr)
    pad = [0] * 24
    oracle.write(pj.PADS, '<24h', *pad)
    oracle.write(pj.PADS + 0x30, '<24h', *pad)
    oracle.write(pj.PADS + 0x10E, '<h', 0)
    fat, muscle = f32(200.0), f32(50.0)
    oracle.write(pj.STAT_FAT, '<f', fat)
    oracle.write(pj.STAT_MUSCLE, '<f', muscle)
    oracle.uc.mem_write(pj.CHEAT_MEGAJUMP, b'\0')
    oracle.write(pj.CURR_AREA, '<I', 0)
    oracle.players_group = 0
    base_step = rng.choice([1.0, 1.0, 1.0, 0.5, 1.6666666])
    modifier = oracle.floating(pj.GET_FAT_AND_MUSCLE_MODIFIER, 2)
    kind = rng.choice(['scan', 'scan', 'scan', 'pass', 'pass', 'both'])
    emit('scene', number, kind, ped_type, move_state, hexf(heading), hexf(mbr), 0, 0, 0, hexf(fat), hexf(muscle),
         '%08x' % modifier, 0, 0, 0, ped_state, 0)
    emit(oracle.ped_line(ped))
    pj.apply_ops(oracle, pj.anim_ops(rng, move), emit)
    _, lines = oracle.assoc_lines()
    for line in lines:
        emit(line)
    # The hits: one or two, the second while the ped lies or after it got up.
    first = rng.choice([2, 5, 9, 14])
    hits = {first: rng.choice(['scan', 'pass']) if kind == 'both' else kind}
    if rng.random() < 0.5:
        hits[first + rng.choice([1, 2, 6, 15, 40, 90, 160])] = rng.choice(['scan', 'pass'])
    car = None
    vehicle = None
    time_ms = rng.randrange(0, 1 << 30)
    quiet = 0
    for frame in range(args.frames):
        hit = hits.get(frame)
        if hit:
            position = oracle.read(oracle.read(ped + 0x14, '<I')[0] + 0x30, '<3f')
            if car is None:
                vehicle, where, direction = make_car(rng, position, heading, ped_type)
                car = oracle.create_car(vehicle)
                emit(oracle.car_line(vehicle, health, armour))
                stats[where] = stats.get(where, 0) + 1
            strengths = [0.0, 2.0, 4.0, 5.0, 7.0, 9.0, 11.0, 13.0, 18.0, 30.0, 60.0]
            if ped_type != 0 and rng.random() < 0.6:
                strengths = [13.5, 18.0, 30.0, 60.0]
            intensity = f32(rng.choice(strengths) * rng.uniform(0.9, 1.1))
            oracle.rands = [rng.randrange(0, 0x8000) for _ in range(6)]
            rands = ' '.join(map(str, oracle.rands))
            flags, = oracle.read(ped + 0x1C, '<I')
            wall = int(rng.random() < 0.25)
            oracle.write(ped + 0x1C, '<I', flags | 0x1000 if wall else flags & ~0x1000)
            if hit == 'scan':
                normal = unit(tuple(position[i] - vehicle['position'][i] for i in range(3)))
                if rng.random() < 0.2:
                    normal = unit((rng.uniform(-0.3, 0.3), rng.uniform(-0.3, 0.3), -1.0))
                normal = tuple(map(f32, normal))
                oracle.write(ped + 0xD8, '<f', intensity)
                oracle.write(ped + 0xDC, '<I', car)
                oracle.write(ped + 0xE0, '<3f', *normal)
                oracle.scan_now = True
                emit('hit scan', hexf(intensity), hexes(normal), wall, rands)
                stats['scans'] += 1
            else:
                emit('hit pass', hexf(intensity), wall, rands)
                oracle.window = True
                oracle.call(KILL_PED_WITH_CAR, car, pj.bits(intensity), 0, this=ped)
                oracle.window = False
                emit(oracle.result_line(ped))
                stats['passes'] += 1
        time_step = f32(base_step * (rng.uniform(0.8, 1.2) if frame % 7 == 3 else 1.0))
        time_ms = (time_ms + int(time_step * 20)) & 0xFFFFFFFF
        oracle.frame(ped, time_step, time_ms, frame)
        oracle.scan_now = False
        listed, assoc = oracle.assoc_lines()
        emit('step', '%08x' % pj.bits(time_step), time_ms)
        for line in oracle.damage_lines():
            emit(line)
            stats['damage'] += 1
        emit(oracle.ped_line(ped))
        if car is not None:
            line = oracle.result_line(ped)
            emit(line)
            if not line.endswith('| -'):
                stats['events'] += 1
        emit(oracle.events_line())
        trees = [oracle.tree_line(slot, listed) for slot in range(4)]
        for line in trees:
            emit(line)
        for line in assoc:
            emit(line)
        emit('end')
        stats['frames'] += 1
        for name, code in (('fall', 'cf:'), ('getup', 'cd:'), ('die', 'd9:'), ('knocked down', 'tree 0 d0')):
            if any(code in line for line in trees):
                stats[name] = stats.get(name, 0) + 1
        slots = oracle.read(oracle.intelligence + 4, '<5I')
        quiet = 0 if any(slots[:4]) else quiet + 1
        if frame > max(hits) and quiet > 12:
            break
    stats['kills'] += oracle.kills
    stats['knocked over events'] += oracle.knocked_over
    stats['deaths'] += oracle.deaths
    stats['vehicle collision events'] += oracle.vehicle_collisions


def prepare(args):
    oracle = CarHitsPedOracle(args.exe)
    text = (args.content / 'data' / 'animgrp.dat').read_bytes().decode('latin1')
    args.output.parent.mkdir(parents=True, exist_ok=True)
    rng = random.Random(0x43415250)
    stats = {'frames': 0, 'damage': 0, 'scans': 0, 'passes': 0, 'events': 0, 'kills': 0, 'knocked over events': 0,
             'deaths': 0, 'vehicle collision events': 0}
    with args.output.open('w', encoding='ascii', newline='\n') as output:
        emit = lambda *values: output.write(' '.join(map(str, values)) + '\n')
        emit('animgrp', text.encode('latin1').hex())
        oracle.load(0x5BC910, text, 0)
        count, = oracle.read(NUM_DEFINITIONS, '<I')
        definitions = [oracle.definition(i) for i in range(count)]
        real = set()
        for group, anim in PAIRS:
            _, block, _, names, descriptors = definitions[group]
            offset, = oracle.read(descriptors, '<i')
            real.add((block.lower(), names[anim - offset].upper()))
        oracle.bones = skin(oracle, args.content, emit)
        oracle.clump(oracle.bones, 8, True)
        block_files = setup_blocks(oracle, args.content, definitions, real, emit)
        groups = oracle.alloc(0x14 * count)
        for i in range(count):
            oracle.write(groups + 0x14 * i, '<IIIIi', 0, 0, 0, 0, -1)
        oracle.write(GROUPS, '<I', groups)
        oracle.call(0x4D3CC0)
        oracle.load_surfaces(args.content / 'data')
        oracle.ped_col_model()
        oracle.scene_mark = oracle.heap
        for number in range(args.scenes):
            try:
                run_scene(oracle, args, number, rng, emit, stats)
            except Exception as error:
                raise RuntimeError(f'scene {number}') from error
    data = [args.content / 'data' / n for n in ('animgrp.dat', 'surface.dat', 'surfinfo.dat')]
    data += [args.content / 'peds' / 'fam1.glb'] + block_files
    identity(args.exe, data, args.output, SOURCES, args.upstream)
    manifest = json.loads(args.output.with_suffix('.identity.json').read_text())
    manifest.update({'scenes': args.scenes, 'stats': stats, 'unicorn_version': UNICORN_VERSION,
                     'method': 'Unicorn x86, x87 PC=24; original CCollisionEventScanner::ScanForCollisionEvents, '
                               'CPed::KillPedWithCar, CEventDamage, CPedDamageResponseCalculator, '
                               'CEventHandler::HandleEvents, task manager, fall/get-up/die tasks, CAnimManager, '
                               'CAnimBlend* and ped physics; a synthetic vehicle; services as listed in the script'})
    args.output.with_suffix('.identity.json').write_text(json.dumps(manifest, indent=2) + '\n', encoding='utf-8')
    print(f'{args.scenes} scenes, {stats}')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--scenes', type=int, default=400)
    parser.add_argument('--frames', type=int, default=260)
    parser.add_argument('--upstream', type=Path, help='gta-reversed checkout to verify the consulted sources')
    prepare(parser.parse_args())


if __name__ == '__main__':
    main()
