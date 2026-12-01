"""Run the 1.0 US fall and get-up of a ped in Unicorn: events, tasks, animations and physics together.

Usage: python tools/prepare_ped_fall_oracle.py <gta_sa.exe> <content dir> <fixture> [--upstream DIR]

Builds on tools/prepare_ped_jump_oracle.py (the same world, clump, clips and frame order) and adds
what the fall needs: a real CPedIntelligence (constructor 0x607140) whose Process runs the in-air
part of CEventScanner::ScanForEvents (0x607ECE..0x607F5A: CPedGeometryAnalyser::IsInAir, CEventInAir,
CEventGroup::Add with CEventInAir::AffectsPed), the real CEventHandler::HandleEvents (0x4C3F10:
CEventGroup, CEventHandlerHistory, MakeAbortable of the active task, ComputeEventResponseTask,
SetEventResponseTask) and CTaskManager::ManageTasks, so CTaskComplexInAirAndLand(false, false) is
started by the event as in the game. CTaskSimpleFall and CTaskSimpleGetUp run unmodified. The landing
damage events of CPed::ProcessEntityCollision (0x5E2D06..0x5E3094) are recorded where the
CEventDamage is built (0x5E2F23 and 0x5E2FF0); CEventDamage::AffectsPed stays a stub returning false,
so no damage reaches the event group (the damage response is not ported).

Scenes: walking off a ledge 0.8-25 m onto a floor, a ramp or steep ground; jumping off it; starting
in the air above floors and slopes; jumps on flat floors and ledges; the player's own collision
models. After every frame the fixture holds the landing damage events, the ped's physics state, its
rotations, IK slope flag and animation shift, the event group and handler history, both task slots
the fall uses (event response temp and primary) with every field of every task, and the clump's
associations, for tests/ped_fall_comparison.cpp. The fixture is derived data and stays in the build
directory.
"""
import argparse
import json
import math
from pathlib import Path
import random
import struct

import prepare_ped_jump_oracle as pj
import prepare_ped_physics_oracle as ppo
from prepare_anim_manager_oracle import GROUPS, NUM_DEFINITIONS, setup_blocks
from prepare_anim_oracle import skin
from prepare_collision_oracle import load_models
from anim_oracle import FAKE_CLUMP, f32, hexf
from surfaces_handling_oracle import identity
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EBX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

SOURCES = dict(pj.SOURCES)
SOURCES.update({
    'Tasks/TaskTypes/TaskSimpleFall.cpp': 'fd67ef3ca3ef3bf636e220ce230df3d07350e7e91c27087385ad616d512ae91f',
    'Tasks/TaskTypes/TaskSimpleGetUp.cpp': '87bbfdebfb7910521d9daca58136138a638b40a85aeaec8e8baedfbe40d838e4',
    'Events/EventInAir.cpp': '772709df2cc2c6ec35c4568fb7eb7c1e4cc7117a7536115a2ac70b85123f8efb',
    'Events/EventHandler.cpp': 'cab04dcbe31807fcecc4817d6278030faffc5baf8e76f9abb6394b3df6b13f8b',
    'Events/EventGroup.cpp': 'ee73f2218f8d14b45d2748ef69c5fc83de9076ad1e26b0361369bd8f513fe767',
    'Events/EventHandlerHistory.cpp': 'd40f8852759df3ec43b0ad24439c42b1dfef60a4328507ae5cf705afbf09d405',
    'Events/EventScanner.cpp': '5e73ef9864cb794d46283d0a0c98015c265c47ce681528ae2f669e621b008007',
    'PedGeometryAnalyser.cpp': 'fd0f19c9f090953745611816a97da83bebb557e8ca1b793a71b5e5df77872efb',
    'PedIntelligence.cpp': 'b83117fac85d16343cb9472068204a669c5c597c2fb892036cfa6982b38984bb',
    'Entity/Ped/Ped.cpp': '516dbaf4023c127357d708aad0caaf19c1c85cb6a7c8bd9e1a202f8a3e7ec604',
})
INTELLIGENCE_CTOR = 0x607140
HANDLE_EVENTS = 0x4C3F10
SCAN_IN_AIR, SCAN_IN_AIR_END = 0x607ECE, 0x607F5A
EVENT_NEW, EVENT_DELETE, EVENT_POOL_NEW = 0x4B5620, 0x4B5630, 0x4B5570
EVENT_GROUP_ADD = 0x4AB420
CRT_RAND = 0x821B1E
TRAMPOLINE = 0x1F000000
# CPools::ms_pEventPool (0xB744AC): a pool header with room for EVENT_SLOTS events of 0x44 bytes, so
# the inline frees of the events' deleting destructors run; New hands the slots out in turn.
EVENT_POOL, EVENT_POOL_PTR, EVENT_SIZE, EVENT_SLOTS = 0x18000000, 0xB744AC, 0x44, 0x40000
DAMAGE_IMPACT, DAMAGE_FALL_ANIM = 0x5E2F23, 0x5E2FF0
VTABLES = dict(pj.VTABLES)
VTABLES.update({0x870430: 0xCF, 0x8703E0: 0xCD})
# The association lines of the jump oracle name the fall's and get-up's callbacks too.
pj.CALLBACKS.update({0x6786B0: 'fall', 0x678110: 'getup'})
# The jump set plus KO_SKID_BACK's neighbours, GETUP, GETUP_FRONT, FALL_BACK and FALL_FRONT.
PAIRS = pj.PAIRS + [(0, 112), (0, 115), (0, 124), (0, 125)]


class FallOracle(pj.JumpOracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.damage = []
        self.trampoline = TRAMPOLINE
        self.uc.mem_map(TRAMPOLINE, 0x1000)
        resume = self.trampoline + 32
        code = bytes([0x55, 0x57, 0x56, 0x53, 0x8B, 0xF9, 0x8B, 0x37, 0x81, 0xEC, 0xA0, 0, 0, 0])
        code += b'\xE9' + struct.pack('<i', SCAN_IN_AIR - (self.trampoline + len(code) + 5))
        code = code.ljust(32, b'\x90')
        tail = bytes([0x81, 0xC4, 0xA0, 0, 0, 0, 0x8D, 0x4F, 0x34])
        tail += b'\xE8' + struct.pack('<i', HANDLE_EVENTS - (resume + len(tail) + 5))
        tail += bytes([0x8D, 0x4F, 0x04])
        tail += b'\xE8' + struct.pack('<i', pj.MANAGE_TASKS - (resume + len(tail) + 5))
        tail += bytes([0x5B, 0x5E, 0x5F, 0x5D, 0xC3])
        self.uc.mem_write(self.trampoline, code + tail)
        flags = EVENT_POOL + 0x100
        objects = (flags + EVENT_SLOTS + 0xFFF) & ~0xFFF
        self.uc.mem_map(EVENT_POOL, (objects - EVENT_POOL + EVENT_SIZE * EVENT_SLOTS + 0xFFF) & ~0xFFF)
        self.write(EVENT_POOL, '<IIiiB', objects, flags, EVENT_SLOTS, -1, 1)
        self.write(EVENT_POOL_PTR, '<I', EVENT_POOL)
        self.event_objects = objects
        self.next_event = 0
        self.resume = resume
        for address in (SCAN_IN_AIR_END, EVENT_NEW, EVENT_DELETE, EVENT_GROUP_ADD, DAMAGE_IMPACT, DAMAGE_FALL_ANIM, CRT_RAND,
                        EVENT_POOL_NEW):
            self.uc.hook_add(UC_HOOK_CODE, self.fall_hook, begin=address, end=address)

    def skip(self, uc, address, size, _):
        if address == EVENT_GROUP_ADD:
            return  # handled by fall_hook
        super().skip(uc, address, size, _)

    def service_hook(self, uc, address, size, _):
        if address == ppo.INTELLIGENCE_PROCESS:
            # CPedIntelligence::Process: the in-air scan, HandleEvents and ManageTasks.
            uc.reg_write(UC_X86_REG_EIP, self.trampoline)
            return
        super().service_hook(uc, address, size, _)

    def fall_hook(self, uc, address, size, _):
        sp = uc.reg_read(UC_X86_REG_ESP)
        if address == SCAN_IN_AIR_END:
            uc.reg_write(UC_X86_REG_EIP, self.resume)
        elif address == CRT_RAND:
            self.ret(uc, 0)  # CEventScanner's first scan time; the scan here always runs
        elif address in (EVENT_NEW, EVENT_POOL_NEW):
            self.ret(uc, self.event_objects + EVENT_SIZE * self.next_event)
            self.next_event = (self.next_event + 1) % EVENT_SLOTS
        elif address == EVENT_DELETE:
            self.ret(uc, 0)
        elif address == EVENT_GROUP_ADD:
            if uc.reg_read(UC_X86_REG_ECX) == pj.EVENT_GROUP:
                self.ret(uc, 0, 8)  # the global group (CEventSoundQuiet): not run
        elif address == DAMAGE_IMPACT:
            damage, = self.read(sp + 0x14, '<I')
            direction, = self.read(sp + 0x18, '<B')
            self.damage.append(('impact', self.entity_index(uc.reg_read(UC_X86_REG_EBX)), damage, direction))
        elif address == DAMAGE_FALL_ANIM:
            self.damage.append(('fallanim', self.entity_index(uc.reg_read(UC_X86_REG_EBX)), pj.bits(15.0), 2))

    def task_type(self, task):
        vtable, = self.read(task, '<I')
        return VTABLES.get(vtable) or self.call(self.read(vtable + 0x10, '<I')[0], this=task)

    def ped_line(self, ped):
        state, = self.read(ped + 0x530, '<i')
        return f'{super().ped_line(ped)} {state}'

    def make_intelligence(self, ped):
        self.intelligence, = self.read(ped + 0x47C, '<I')
        self.uc.mem_write(self.intelligence, bytes(0x400))
        self.call(INTELLIGENCE_CTOR, ped, this=self.intelligence)

    # --- the fixture lines ------------------------------------------------------------------

    def tree_line(self, slot, listed):
        root, = self.read(self.intelligence + 4 + 4 * slot, '<I')
        ref = lambda a: listed.index(a) if a in listed else (-1 if a == 0 else -2)
        parts = []
        task = root
        while task:
            kind = self.task_type(task)
            if kind == 0xD3:
                fields = f"{self.read(task + 0xC, '<i')[0]} {self.read(task + 0x10, '<B')[0]}"
            elif kind == 0xD2:
                fields = ' '.join(map(str, self.read(task + 0x20, '<6B'))) + f" {ref(self.read(task + 0x28, '<I')[0])}"
            elif kind == 0x1F4:
                fields = f"{self.read(task + 8, '<B')[0]} {ref(self.read(task + 0xC, '<I')[0])}"
            elif kind == 0xF0:
                fields = ' '.join(map(str, self.read(task + 0xC, '<3B')))
            elif kind == 0xF1:
                anim, minz, flags, counter, start, interval, started, stopped = self.read(task + 0x1C, '<IIBxxxiIIBB')
                fields = f'{flags & 7} {ref(anim)} {minz:08x} {counter} {start} {interval} {started} {stopped}'
            elif kind == 0xF2:
                anim, anim_id, flags = self.read(task + 8, '<IiB')
                fields = f'{anim_id} {flags & 1} {(flags >> 1) & 1} {(flags >> 2) & 1} {ref(anim)}'
            elif kind == 0xCF:
                finished, anim_id, group, anim, total, current = self.read(task + 8, '<BxxxiiIiI')
                fields = f'{finished} {anim_id} {group} {ref(anim)} {total} {current}'
            elif kind == 0xCD:
                got_up, finished, anim = self.read(task + 8, '<BBxxI')
                fields = f'{got_up} {finished} {ref(anim)}'
            else:
                fields = '?'
            parts.append(f'{kind:x}: {fields}')
            task = self.read(task + 8, '<I')[0] if kind in (0xD3, 0xF0) else 0
        return f'tree {slot} ' + (' / '.join(parts) if parts else 'none')

    def events_line(self):
        group = self.intelligence + 0x68
        count, = self.read(group + 8, '<I')
        events = []
        for i in range(count):
            event, = self.read(group + 0xC + 4 * i, '<I')
            if not event:
                events.append('x')
                continue
            vtable, time_active, valid = self.read(event, '<IiB')
            events.append(f'{time_active}:{valid}' if vtable == 0x85B3C0 else f'other{vtable:x}')
        history = self.intelligence + 0x38
        aborted, nontemp, temp, stored = self.read(history, '<4I')
        slots = self.read(self.intelligence + 4, '<5I')
        kind = lambda e: (0x21 if self.read(e, '<I')[0] == 0x85B3C0 else 'other') if e else -1
        which = 'none' if not aborted else (f'slot{slots.index(aborted)}' if aborted in slots else 'other')
        return f"events {count} {' '.join(events)} | {kind(temp)} {kind(nontemp)} {kind(stored)} {which}"

    def damage_lines(self):
        lines = [f'damage {k} {e} {d:08x} {r}' for k, e, d, r in self.damage]
        self.damage = []
        return lines


# --- scenes ---------------------------------------------------------------------------------

def ledge_scene(rng, low_kind):
    """A floor at z = 0 for y < edge, a drop to -drop, and below it a floor, a ramp or steep ground."""
    s = pj.Shape()
    material = rng.choice([0, 0, 1, 4, 9, 12])
    drop = rng.choice([0.8, 1.6, 2.6, 3.0, 4.0, 5.5, 7.5, 10.0, 14.0, 19.0, 25.0])
    edge = rng.uniform(0.3, 1.8)
    s.floor(-14, -14, 14, edge, 0.0, material)
    s.wall_facing_minus_y(-14, 14, edge, -drop - 4.0, 0.0, material)
    # Any surface below, a third of the time: soft landings (SurfaceInfos bit 11), sand, steep ones.
    low = rng.choice([0, 0, 1, 4, 9, 12]) if rng.random() < 0.67 else rng.randrange(0, 179)
    if low_kind == 'floor':
        s.quad((-14, edge, -drop), (14, edge, -drop), (14, edge + 30, -drop), (-14, edge + 30, -drop), low)
    elif low_kind == 'ramp':
        rise = rng.uniform(0.5, 6.0) * rng.choice([1, -1])
        s.quad((-14, edge, -drop), (14, edge, -drop), (14, edge + 12, -drop + rise), (-14, edge + 12, -drop + rise), low)
        s.quad((-14, edge + 12, -drop + rise), (14, edge + 12, -drop + rise), (14, edge + 30, -drop + rise),
               (-14, edge + 30, -drop + rise), low)
    else:  # steep: STEEP_SLIDYGRASS / STEEP_CLIFF, sloping away from the wall
        fall = rng.uniform(2.0, 8.0)
        steep = rng.choice([17, 18])
        s.quad((-14, edge, -drop), (14, edge, -drop), (14, edge + 8, -drop - fall), (-14, edge + 8, -drop - fall), steep)
        s.quad((-14, edge + 8, -drop - fall), (14, edge + 8, -drop - fall), (14, edge + 30, -drop - fall),
               (-14, edge + 30, -drop - fall), low)
    return s.model(), edge, drop


def drop_scene(rng):
    s = pj.Shape()
    material = rng.choice([0, 0, 1, 4, 9, 12, 17, 18])
    if rng.random() < 0.5:
        s.floor(-14, -14, 14, 14, 0.0, material)
    else:
        rise = rng.uniform(1.0, 9.0)
        s.quad((-14, -14, -rise), (14, -14, -rise), (14, 14, rise), (-14, 14, rise), material)
    return s.model()


def run_scene(oracle, args, number, rng, real_models, emit, stats):
    oracle.heap = oracle.scene_mark
    oracle.buildings = []
    oracle.damage = []
    oracle.clear_sectors()
    emit('world')
    centre = (f32(50 * rng.randrange(-40, 40) + rng.uniform(-3, 3)),
              f32(50 * rng.randrange(-40, 40) + rng.uniform(-3, 3)))
    base_z = f32(rng.uniform(0, 40))
    heading = f32(rng.uniform(-math.pi, math.pi))
    kinds = ['walkoff', 'walkoff', 'walkoff', 'jumpoff', 'jumpoff', 'drop', 'drop', 'flatjump']
    kind = 'real' if real_models and number % 8 == 7 else rng.choice(kinds)
    jump_frame = None
    move = rng.choice(['walk', 'run', 'sprint', 'runsprint', 'defaultrun'])
    if kind == 'real':
        chosen = rng.sample(real_models, 3)
        placed = []
        for index, entry in enumerate(chosen):
            m = entry['model']
            spread = 0 if index == 0 else rng.uniform(2, 10)
            angle = rng.uniform(-math.pi, math.pi)
            where = (centre[0] + spread * math.cos(angle), centre[1] + spread * math.sin(angle))
            matrix = ppo.placement(rng, m, where, rng.uniform(-math.pi, math.pi), base_z)
            oracle.add_building(m, matrix)
            placed.append(matrix)
            emit('building', entry['file'], entry['name'], *('%08x' % pj.bits(v) for row in matrix for v in row))
        top = ppo.transform(placed[0], (0.0, 0.0, chosen[0]['model']['boxMax'][2]))[2]
        start = (f32(centre[0] + rng.uniform(-3, 3)), f32(centre[1] + rng.uniform(-3, 3)),
                 f32(max(top, base_z) + rng.uniform(1.0, 12.0)))
        if rng.random() < 0.4:
            jump_frame = rng.choice([30, 60, 120])
    else:
        if kind == 'drop':
            model = drop_scene(rng)
            lift = f32(rng.uniform(1.6, 26.0))
            offset = (rng.uniform(-3, 3), rng.uniform(-3, 3))
            move = rng.choice(['idle', 'walk', 'run', 'none'])
        elif kind == 'flatjump':
            s = pj.Shape()
            s.floor(-14, -14, 14, 14, 0.0, rng.choice([0, 1, 4, 9]))
            model = s.model()
            lift = 1.0
            offset = (rng.uniform(-0.5, 0.5), 0.0)
            jump_frame = rng.choice([0, 1, 3, 6])
            move = rng.choice(['idle', 'walk', 'run', 'sprint'])
        else:
            model, edge, drop = ledge_scene(rng, rng.choice(['floor', 'floor', 'ramp', 'steep']))
            lift = 1.0
            offset = (rng.uniform(-0.5, 0.5), f32(edge - rng.uniform(0.2, 1.4)))
            if kind == 'jumpoff':
                jump_frame = rng.choice([0, 1, 3, 6, 10])
                offset = (offset[0], f32(edge - rng.uniform(0.4, 1.6)))
        matrix = pj.rotation_matrix(heading, (centre[0], centre[1], base_z))
        oracle.add_building(model, matrix)
        emit(pj.synth_line(model))
        emit('place', *('%08x' % pj.bits(v) for row in matrix for v in row))
        start = tuple(f32(v) for v in ppo.transform(matrix, (offset[0], offset[1], lift)))
    ped_type = 0 if rng.random() < 0.8 else 7
    oracle.clump(oracle.bones, 8, True)
    ped = oracle.create_ped(ped_type, start, heading)
    oracle.make_intelligence(ped)
    oracle.write(ped + 0x18, '<I', FAKE_CLUMP)
    oracle.write(oracle.data + 0xC, '<I', ped + 0x4D8)
    ped_state = 1 if rng.random() < 0.65 else 0  # PEDSTATE_IDLE doubles the landing damage thresholds
    oracle.write(ped + 0x530, '<i', ped_state)
    move_state = {'idle': 1, 'walk': 4, 'run': 6, 'sprint': 7, 'runsprint': 7, 'defaultrun': 6, 'none': 1}[move]
    oracle.write(ped + 0x534, '<i', move_state)
    if ped_type == 0 and kind in ('drop', 'walkoff') and rng.random() < 0.2:
        # bKnockedUpIntoAir: CTaskSimpleFall::ProcessFall's landing branch.
        flags, = oracle.read(ped + 0x470, '<I')
        oracle.write(ped + 0x470, '<I', flags | 0x10)
    if kind == 'drop' and rng.random() < 0.6:
        # Thrown: horizontal speeds past the landing damage thresholds (0.25 .. 0.66 per step).
        reach = rng.choice([0.15, 0.5, 0.8])
        oracle.write(ped + 0x44, '<3f', f32(rng.uniform(-reach, reach)), f32(rng.uniform(-reach, reach)),
                     f32(rng.uniform(-0.3, 0.2)))
    mbr = f32(rng.choice([0.0, 1.0, 1.6, 2.0, rng.uniform(0, 2.2)]))
    if ped_type == 0:
        oracle.write(oracle.read(ped + 0x480, '<I')[0] + 0x14, '<f', mbr)
    stick = rng.choice([(0, 0), (0, -128), (0, -128), (128, 0)])
    sprint = rng.choice([0, 0, 255])
    disable = int(rng.random() < 0.1)
    pad = [0] * 24
    pad[0], pad[1], pad[16] = stick[0], stick[1], sprint
    oracle.write(pj.PADS, '<24h', *pad)
    oracle.write(pj.PADS + 0x30, '<24h', *pad)
    oracle.write(pj.PADS + 0x10E, '<h', disable)
    fat = f32(rng.choice([200.0, 200.0, rng.uniform(0, 1000)]))
    muscle = f32(rng.choice([50.0, 50.0, rng.uniform(0, 1000)]))
    oracle.write(pj.STAT_FAT, '<f', fat)
    oracle.write(pj.STAT_MUSCLE, '<f', muscle)
    oracle.uc.mem_write(pj.CHEAT_MEGAJUMP, b'\0')
    oracle.write(pj.CURR_AREA, '<I', 0)
    oracle.players_group = 0
    base_step = rng.choice([1.0, 1.0, 1.0, 0.5, 1.6666666, 2.0, 0.3333333])
    modifier = oracle.floating(pj.GET_FAT_AND_MUSCLE_MODIFIER, 2)
    emit('scene', number, kind, ped_type, move_state, hexf(heading), hexf(mbr), stick[0], stick[1], sprint, hexf(fat),
         hexf(muscle), '%08x' % modifier, 0, 0, 0, ped_state, disable)
    emit(oracle.ped_line(ped))
    ops = [] if move == 'none' else pj.anim_ops(rng, {'idle': 'idle', 'walk': 'walk', 'run': 'run', 'sprint': 'sprint',
                                                     'runsprint': 'runsprint', 'defaultrun': 'defaultrun'}[move])
    pj.apply_ops(oracle, ops, emit)
    _, lines = oracle.assoc_lines()
    for line in lines:
        emit(line)
    time_ms = rng.randrange(0, 1 << 30)
    idle_frames = 0
    busy = False
    jumps = 0
    for frame in range(args.frames):
        slots = oracle.read(oracle.intelligence + 4, '<5I')
        if jump_frame is not None and frame >= jump_frame and jumps < 2 and not slots[1] and not slots[3] and \
                (frame == jump_frame or (jumps == 1 and idle_frames > 3 and rng.random() < 0.2)):
            oracle.start_jump(0)
            emit('jump')
            jumps += 1
        time_step = f32(base_step * (rng.uniform(0.8, 1.2) if frame % 7 == 3 else 1.0))
        time_ms = (time_ms + int(time_step * 20)) & 0xFFFFFFFF
        oracle.frame(ped, time_step, time_ms, frame)
        listed, assoc = oracle.assoc_lines()
        emit('step', '%08x' % pj.bits(time_step), time_ms)
        for line in oracle.damage_lines():
            emit(line)
            stats['damage'] += 1
        emit(oracle.ped_line(ped))
        emit(oracle.events_line())
        trees = [oracle.tree_line(1, listed), oracle.tree_line(3, listed)]
        for line in trees:
            emit(line)
        for line in assoc:
            emit(line)
        emit('end')
        stats['frames'] += 1
        for line in trees:
            for kind_name, code in (('fall', 'cf:'), ('getup', 'cd:'), ('inair', 'f1:'), ('land', 'f2:'),
                                    ('response', 'tree 1 f0')):
                if code in line:
                    stats[kind_name] = stats.get(kind_name, 0) + 1
        slots = oracle.read(oracle.intelligence + 4, '<5I')
        if slots[1] or slots[3]:
            busy = True
            idle_frames = 0
        else:
            idle_frames += 1
            if busy and idle_frames > 8 and not (jump_frame is not None and jumps < 2 and frame < 200):
                break


def prepare(args):
    oracle = FallOracle(args.exe)
    text = (args.content / 'data' / 'animgrp.dat').read_bytes().decode('latin1')
    args.output.parent.mkdir(parents=True, exist_ok=True)
    rng = random.Random(0x46414C4C)
    stats = {'frames': 0, 'damage': 0}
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
        models = []
        if args.real:
            models = [m for m in load_models(args.content / 'collision', None)
                      if 40 <= len(m['model']['triangles']) <= 2500 and not m['model']['spheres']]
            models = [m for m in models
                      if 6 <= max(m['model']['boxMax'][i] - m['model']['boxMin'][i] for i in range(2)) <= 80]
        oracle.scene_mark = oracle.heap
        for number in range(args.scenes):
            run_scene(oracle, args, number, rng, models, emit, stats)
    data = [args.content / 'data' / n for n in ('animgrp.dat', 'surface.dat', 'surfinfo.dat')]
    data += [args.content / 'peds' / 'fam1.glb'] + block_files
    identity(args.exe, data, args.output, SOURCES, args.upstream)
    manifest = json.loads(args.output.with_suffix('.identity.json').read_text())
    manifest.update({'scenes': args.scenes, 'stats': stats, 'unicorn_version': UNICORN_VERSION,
                     'method': 'Unicorn x86, x87 PC=24; original in-air event scan, CEventHandler::HandleEvents, '
                               'task manager, fall/get-up/jump tasks, CAnimManager, CAnimBlend* and ped physics; '
                               'services as listed in the script'})
    args.output.with_suffix('.identity.json').write_text(json.dumps(manifest, indent=2) + '\n', encoding='utf-8')
    print(f'{args.scenes} scenes, {stats}')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--scenes', type=int, default=160)
    parser.add_argument('--frames', type=int, default=420)
    parser.add_argument('--real', type=int, default=1, help='1: every eighth scene on real collision models')
    parser.add_argument('--upstream', type=Path, help='gta-reversed checkout to verify the consulted sources')
    prepare(parser.parse_args())


if __name__ == '__main__':
    main()
