"""Run the 1.0 US on-foot jump in Unicorn: tasks, animations and ped physics together.

Usage: python tools/prepare_ped_jump_oracle.py <gta_sa.exe> <content dir> <fixture> [--upstream DIR]

Each scene builds a small world (synthetic floors, steps, ramps, ceilings, walls and ledges, or
the player's own collision models), a skinned ped clump with the player's own clips
(content/anims/ped.glb, animgrp.dat) and a ped, then steps frames the way CWorld::Process does:
RpAnimBlendClumpUpdateAnimations (CEntity::UpdateAnim), CPed::ProcessControl with
CPedIntelligence::Process running the real CTaskManager::ManageTasks, then the collision and
shift passes. At a chosen frame the jump is set as PlayerControlZelda does it: new
CTaskComplexJump(0) and CTaskManager::SetTask(task, TASK_PRIMARY_PRIMARY). After every frame
the fixture holds the ped's physics state, its rotations, the task tree and the clump's
associations for tests/ped_jump_comparison.cpp.

Gameplay instructions run unmodified (the jump tasks, the task manager, CAnimManager,
CAnimBlend*, CStats::GetFatAndMuscleModifier, CWorld::TestSphereAgainstWorld /
ProcessVerticalLine, CPhysical::TestCollision and the ped physics). Replaced services: those of
prepare_ped_physics_oracle (audio, references, events, buoyancy, foot steps) except the anim
queries, which now run; the task pool (bump allocator, no free); CPed::Say, audio events,
CEventSoundQuiet and the global event group; GetIsWearingBalaclava; CPedGroups::IsInPlayersGroup
(a scene input); CTaskSimpleClimb::TestForClimb (finds no ledge: climbing is not ported); and the
turn and IK slope part of CPed::CalculateNewVelocity (0x5E4C68..0x5E4F3D, 0x5E4F91..0x5E51A5):
the world shift and its division run from 0x5E4F3D as for a ped in the air. The fixture is
derived data and stays in the build directory.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import struct

import collision_models_oracle
import prepare_ped_physics_oracle as ppo
from prepare_anim_manager_oracle import GROUPS, NUM_DEFINITIONS, ManagerOracle, setup_blocks
from prepare_anim_oracle import skin
from prepare_collision_oracle import RETURN, STACK, load_models
from anim_oracle import FAKE_CLUMP, CLUMP_OFFSET, f32, fbits, hexf
from surfaces_handling_oracle import identity
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import (UC_X86_REG_EAX, UC_X86_REG_EBX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESI,
                               UC_X86_REG_ESP, UC_X86_REG_FPCW, UC_X86_REG_MXCSR)

# gta-reversed sources read as the map of names (checked with --upstream).
SOURCES = {
    'Tasks/TaskTypes/TaskComplexJump.cpp': '6715549cfff9508c8eaac4f0caca281f9cb5e3ff6e903c534678d36d62267aa8',
    'Tasks/TaskTypes/TaskSimpleJump.cpp': 'eea24e5622f41055edee2802ad2793f3bfcd6f1507582c8155c281a293169c93',
    'Tasks/TaskTypes/TaskSimpleJump.h': '026eaaed9f12173c59cf6054c2aa52291ef85e1f653a0636fa74fca9116ff582',
    'Tasks/TaskTypes/TaskComplexInAirAndLand.cpp': '173fcb7178d554220ce9d93a2b17177bfeef83fc6d022266d0c8e23c8994db68',
    'Tasks/TaskTypes/TaskSimpleInAir.cpp': '8df466e0a02768c7d6b4fbf8141a9e07a86d2176e225c574983d9c58664c3085',
    'Tasks/TaskTypes/TaskSimpleLand.cpp': '4fd1ba7d5a790c4c5fea8399ead7bd52de4fea2dee9b74efb68f4c446bc185c9',
    'Tasks/TaskTypes/TaskSimpleHitHead.cpp': 'a20d5d32b9c158d450581071e7f5a8ec9d85f9db2113ddf69884ab0a81f3a17d',
    'Tasks/TaskManager.cpp': '3fef1479932581dd620e4162830d0da567c1cecc5ac21d55f4b27ebf8f5e566e',
    'Entity/Physical.cpp': '3ff74ab732209bbb865adc36b4fafc156603fa27c9428aecd04bf968986fb704',
}
BIG_HEAP, BIG_HEAP_SIZE = 0x8000000, 0x8000000
EVENT_GROUP = 0x2000800
PADS = 0xB73458
STAT_FAT, STAT_MUSCLE = 0xB793D4, 0xB793DC
CHEAT_MEGAJUMP = 0x96916C
CURR_AREA = 0xB72914
UPDATE_ANIMATIONS = 0x4D34F0
ADD_ANIMATION, BLEND_ANIMATION = 0x4D3AA0, 0x4D4610
JUMP_CTOR, SET_TASK, MANAGE_TASKS = 0x67A030, 0x681AF0, 0x681C10
GET_FAT_AND_MUSCLE_MODIFIER = 0x559AF0
SHIFT_START, SHIFT_GAP, SHIFT_RESUME = 0x5E4F3D, 0x5E4F91, 0x5E51A5
VTABLES = {0x870570: 0xD3, 0x87054C: 0xD2, 0x8704AC: 0xF0, 0x8704D8: 0xF1, 0x8704FC: 0xF2, 0x86F1D0: 0x1F4}
CALLBACKS = {0: 'none', 0x4D1390: 'none', 0x67A020: 'jump', 0x678E60: 'inair', 0x678FA0: 'land', 0x653150: 'hithead'}
# Group and animation ids the scenes and the tasks play: player and default move anims, the jump set.
PAIRS = [(54, 0), (54, 1), (54, 2), (54, 3), (0, 0), (0, 1), (0, 2), (0, 3), (0, 9), (0, 10), (0, 26), (0, 38),
         (0, 116), (0, 117), (0, 118), (0, 119), (0, 120), (0, 121), (0, 122), (0, 123), (0, 128)]

SKIPS = dict(ppo.SKIPS)
del SKIPS[0x4D68B0]  # RpAnimBlendClumpGetAssociation runs on the real clump
SKIPS.update({
    0x6803A0: (0, 0),            # CTaskSimpleClimb::TestForClimb: no ledge (climbing is not ported)
    0x5E05B0: (0x10, 0),         # CEventSoundQuiet::CEventSoundQuiet
    0x4ABA50: (0, EVENT_GROUP),  # GetEventGlobalGroup
    0x4AB420: (8, 0),            # CEventGroup::Add
    0x5DEA00: (0, 0),            # CEventSoundQuiet::~CEventSoundQuiet
    0x4E2BB0: (0x1C, 0),         # CAEPedAudioEntity::AddAudioEvent
    0x5A7950: (0, 0),            # CPedClothesDesc::GetIsWearingBalaclava
    0x5EFFE0: (0x18, 0),         # CPed::Say
    0x61A5B0: (0, 0),            # CTask::operator delete (pool free)
})


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


class JumpOracle(ManagerOracle):
    model_info = ppo.PedOracle.model_info
    ped_col_model = ppo.PedOracle.ped_col_model
    clear_sectors = ppo.PedOracle.clear_sectors
    add_building = ppo.PedOracle.add_building
    create_ped = ppo.PedOracle.create_ped
    entity_index = ppo.PedOracle.entity_index
    state = ppo.PedOracle.state
    safe = ppo.PedOracle.safe
    set_stuck = ppo.PedOracle.set_stuck

    def __init__(self, exe):
        super().__init__(exe)
        self.uc.mem_map(BIG_HEAP, BIG_HEAP_SIZE)
        self.heap = BIG_HEAP
        self.buildings = []
        self.players_group = 0
        self.ped = 0
        # The collision oracle's plane cache skip and function-static guards.
        self.uc.hook_add(UC_HOOK_CODE, self.skip_return, begin=0x416330, end=0x416330)
        for guard, mask in ((0x9659F8, 1), (0x965A28, 1), (0x9689D0, 0x1F), (0xB73C90, 1)):
            value, = self.read(guard, '<I')
            self.write(guard, '<I', value | mask)
        self.write(ppo.SSE2_AVAILABLE, '<I', 1)
        for address in SKIPS:
            self.uc.hook_add(UC_HOOK_CODE, self.skip, begin=address, end=address)
        for address in (0x5F7F10, 0x61A5A0, ppo.INTELLIGENCE_PROCESS, ppo.CALCULATE_NEW_VELOCITY, SHIFT_GAP,
                        ppo.CLEAR_SCAN_CODES):
            self.uc.hook_add(UC_HOOK_CODE, self.service_hook, begin=address, end=address)

    def alloc(self, data, align=16):
        if isinstance(data, int):
            payload = bytes(max(data, 4))
        else:
            payload = bytes(data) or b'\0'
        self.heap = (self.heap + align - 1) & ~(align - 1)
        address = self.heap
        self.heap += len(payload)
        if self.heap > BIG_HEAP + BIG_HEAP_SIZE:
            raise MemoryError('oracle heap exhausted')
        self.uc.mem_write(address, payload)
        return address

    def call(self, address, *args, this=None, ecx=None, count=300_000_000):
        self.uc.reg_write(UC_X86_REG_MXCSR, 0x1F80)
        self.write(STACK, '<' + 'I' * (len(args) + 1), RETURN, *args)
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        self.uc.reg_write(UC_X86_REG_ECX, this if this is not None else (ecx or 0))
        try:
            self.uc.emu_start(address, RETURN, count=count)
        except Exception as error:
            raise RuntimeError(f'{address:x}: EIP={self.uc.reg_read(UC_X86_REG_EIP):x}') from error
        if self.uc.reg_read(UC_X86_REG_EIP) != RETURN:
            raise RuntimeError(f'{address:x} did not return')
        return self.uc.reg_read(UC_X86_REG_EAX)

    def ret(self, uc, value, pop=0):
        sp = uc.reg_read(UC_X86_REG_ESP)
        address, = struct.unpack('<I', uc.mem_read(sp, 4))
        uc.reg_write(UC_X86_REG_EAX, value)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
        uc.reg_write(UC_X86_REG_EIP, address)

    def skip_return(self, uc, address, size, _):
        self.ret(uc, 0)

    def skip(self, uc, address, size, _):
        pop, value = SKIPS[address]
        self.ret(uc, value, pop)

    def service_hook(self, uc, address, size, _):
        sp = uc.reg_read(UC_X86_REG_ESP)
        if address == 0x5F7F10:
            self.ret(uc, self.players_group)
        elif address == 0x61A5A0:
            self.ret(uc, self.alloc(self.read(sp + 4, '<I')[0]))
        elif address == ppo.INTELLIGENCE_PROCESS:
            # CPedIntelligence::Process -> its CTaskManager's ManageTasks, same return address.
            uc.reg_write(UC_X86_REG_ECX, uc.reg_read(UC_X86_REG_ECX) + 4)
            uc.reg_write(UC_X86_REG_EIP, MANAGE_TASKS)
        elif address == ppo.CALCULATE_NEW_VELOCITY:
            # The prologue (sub esp, 0x18; push ebx; push esi), then the world shift at 0x5E4F3D.
            ped = uc.reg_read(UC_X86_REG_ECX)
            frame = sp - 0x20
            uc.mem_write(frame, struct.pack('<2I', uc.reg_read(UC_X86_REG_ESI), uc.reg_read(UC_X86_REG_EBX)))
            uc.reg_write(UC_X86_REG_ESP, frame)
            uc.reg_write(UC_X86_REG_ESI, ped)
            uc.reg_write(UC_X86_REG_EBX, 0)
            uc.reg_write(UC_X86_REG_EIP, SHIFT_START)
        elif address == SHIFT_GAP:
            uc.reg_write(UC_X86_REG_EIP, SHIFT_RESUME)
        elif address == ppo.CLEAR_SCAN_CODES:
            for entity in self.buildings:
                uc.mem_write(entity + 0x2C, b'\0\0')
            self.ret(uc, 0)

    def load_surfaces(self, data):
        for address, name in ((0x55D0E0, 'surface.dat'), (0x55EB90, 'surfinfo.dat')):
            self.load(address, (data / name).read_text(), ppo.SURFACE_INFOS)

    # --- the scene's clump, ped and task ---------------------------------------------------

    def associations(self):
        out = []
        link, = self.read(self.data, '<I')
        while link:
            out.append(link - 4)
            link, = self.read(link, '<I')
        return out

    def assoc_lines(self):
        listed = self.associations()
        lines = []
        for index, a in enumerate(listed):
            blend, delta, time, speed, step = self.read(a + 0x18, '<5I')
            anim_id, flags = self.read(a + 0x2C, '<hH')
            group, = self.read(a + 0xE, '<h')
            kind, function = self.read(a + 0x30, '<iI')
            lines.append(f'assoc {index} {anim_id} {group} {flags} {blend:08x} {delta:08x} {time:08x} {speed:08x} '
                         f'{step:08x} {kind} {CALLBACKS.get(function, "other")}')
        return listed, lines

    def task_type(self, task):
        vtable, = self.read(task, '<I')
        return VTABLES.get(vtable) or self.call(self.read(vtable + 0x10, '<I')[0], this=task)

    def task_line(self, listed):
        root, = self.read(self.intelligence + 4 + 4 * 3, '<I')
        if not root:
            return 'task none', None
        ref = lambda a: listed.index(a) if a in listed else (-1 if a == 0 else -2)
        v = {'sub': -1, 'leaf': -1, 'force': self.read(root + 0xC, '<i')[0], 'launch': self.read(root + 0x10, '<B')[0],
             'jump': '0 0 0 0 0 0 -1', 'hit': '0 -1', 'ial': '0 0 0', 'air': '0 -1 00000000 0 0 0 0 0', 'land': '-1 0 0 0 -1'}
        task, = self.read(root + 8, '<I')
        if task:
            v['sub'] = self.task_type(task)
        while task:
            kind = self.task_type(task)
            if kind in (0xD2, 0xF1, 0xF2, 0x1F4) or kind not in VTABLES.values():
                v['leaf'] = kind
            if kind == 0xD2:
                flags = self.read(task + 0x20, '<6B')
                v['jump'] = ' '.join(map(str, flags)) + f' {ref(self.read(task + 0x28, "<I")[0])}'
            elif kind == 0x1F4:
                v['hit'] = f'{self.read(task + 8, "<B")[0]} {ref(self.read(task + 0xC, "<I")[0])}'
            elif kind == 0xF0:
                v['ial'] = ' '.join(map(str, self.read(task + 0xC, '<3B')))
            elif kind == 0xF1:
                anim, minz, flags, counter, start, interval, started, stopped = self.read(task + 0x1C, '<IIBxxxiIIBB')
                v['air'] = f'{flags & 7} {ref(anim)} {minz:08x} {counter} {start} {interval} {started} {stopped}'
            elif kind == 0xF2:
                anim, anim_id, flags = self.read(task + 8, '<IiB')
                v['land'] = f'{anim_id} {flags & 1} {(flags >> 1) & 1} {(flags >> 2) & 1} {ref(anim)}'
            if kind in (0xD3, 0xF0):
                task, = self.read(task + 8, '<I')
            else:
                task = 0
        line = (f"task {v['sub']} {v['leaf']} {v['force']} {v['launch']} | {v['jump']} | {v['hit']} | {v['ial']} | "
                f"{v['air']} | {v['land']}")
        return line, v['leaf']

    def ped_line(self, ped):
        rotation, aiming = self.read(ped + 0x558, '<2I')
        ik, = self.read(ped + 0x528, '<I')
        move = self.read(ped + 0x4D8, '<2I')
        return f'ped {self.state(ped)} | {rotation:08x} {aiming:08x} {(ik >> 3) & 1} {move[0]:08x} {move[1]:08x}'

    def start_jump(self, force_climb):
        task = self.alloc(0x14)
        self.call(JUMP_CTOR, force_climb & 0xFFFFFFFF, this=task)
        self.call(SET_TASK, task, 3, 0, this=self.intelligence + 4)

    def frame(self, ped, time_step, time_ms, number):
        self.write(ppo.TIME_STEP, '<f', time_step)
        self.write(ppo.TIME_MS, '<I', time_ms)
        self.write(ppo.FRAME_COUNTER, '<I', number)
        self.uc.mem_write(ppo.SLOW_MOTION, b'\0')
        self.call(UPDATE_ANIMATIONS, FAKE_CLUMP, fbits(f32(time_step * f32(0.02))), 1)
        self.call(ppo.PED_PROCESS_CONTROL, ecx=ped)
        self.uc.mem_write(ppo.NO_MORE_TORQUE, b'\0')
        if not self.safe(ped):
            self.call(ppo.PROCESS_COLLISION, ecx=ped)
        self.uc.mem_write(ppo.NO_MORE_TORQUE, b'\1')
        for _ in range(4):
            if not self.safe(ped):
                self.call(ppo.PROCESS_COLLISION, ecx=ped)
        if not self.safe(ped):
            self.set_stuck(ped)
            self.call(ppo.PROCESS_COLLISION, ecx=ped)
            if not self.safe(ped):
                self.set_stuck(ped)
        self.uc.mem_write(ppo.SECOND_SHIFT, b'\0')
        if not self.safe(ped):
            self.call(ppo.PROCESS_SHIFT, ecx=ped)
            if not self.safe(ped):
                self.set_stuck(ped)
        self.uc.mem_write(ppo.SECOND_SHIFT, b'\1')
        if not self.safe(ped):
            self.call(ppo.PROCESS_SHIFT, ecx=ped)
            if not self.safe(ped):
                self.set_stuck(ped)
                if (self.read(ped + 0x36, '<B')[0] & 0xF8) == 0:
                    self.uc.mem_write(STACK, struct.pack('<I', RETURN))
                    self.uc.reg_write(UC_X86_REG_ESP, STACK + 4)
                    self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
                    self.uc.reg_write(UC_X86_REG_ESI, ped)
                    self.uc.emu_start(ppo.WORLD_STUCK_DAMP[0], ppo.WORLD_STUCK_DAMP[1], count=1_000_000)


# --- synthetic geometry ---------------------------------------------------------------------

class Shape:
    """A collision model in the dict layout of load_models, built from quads and boxes."""

    def __init__(self):
        self.vertices, self.triangles, self.boxes = [], [], []

    def quad(self, a, b, c, d, material=0):
        """Corners counter-clockwise seen from the side the quad faces; the game winds clockwise."""
        base = len(self.vertices)
        for p in (a, d, c, b):
            self.vertices.append(tuple(int(round(v * 128)) for v in p))
        self.triangles.append((base, base + 1, base + 2, material, 0))
        self.triangles.append((base, base + 2, base + 3, material, 0))

    def floor(self, x0, y0, x1, y1, z, material=0):
        self.quad((x0, y0, z), (x1, y0, z), (x1, y1, z), (x0, y1, z), material)

    def ceiling(self, x0, y0, x1, y1, z, material=0):
        self.quad((x0, y0, z), (x0, y1, z), (x1, y1, z), (x1, y0, z), material)

    def wall_facing_minus_y(self, x0, x1, y, z0, z1, material=0):
        self.quad((x0, y, z0), (x0, y, z1), (x1, y, z1), (x1, y, z0), material)

    def box(self, lo, hi, material=0):
        self.boxes.append({'min': tuple(f32(v) for v in lo), 'max': tuple(f32(v) for v in hi),
                           'surface': (material, 0, 0, 0)})

    def model(self):
        points = [tuple(c / 128 for c in v) for v in self.vertices]
        for b in self.boxes:
            points += [b['min'], b['max']]
        lo = [f32(min(p[i] for p in points)) for i in range(3)]
        hi = [f32(max(p[i] for p in points)) for i in range(3)]
        centre = [f32((lo[i] + hi[i]) / 2) for i in range(3)]
        radius = f32(math.sqrt(sum((hi[i] - lo[i]) ** 2 for i in range(3))) / 2 + 0.01)
        return {'boxMin': tuple(lo), 'boxMax': tuple(hi), 'sphereCentre': tuple(centre), 'sphereRadius': radius,
                'spheres': [], 'boxes': self.boxes, 'vertices': self.vertices, 'triangles': self.triangles,
                'groups': []}


def synth_line(model):
    out = ['synth'] + [hexf(v) for v in model['boxMin'] + model['boxMax'] + model['sphereCentre']]
    out += [hexf(model['sphereRadius']), str(len(model['boxes']))]
    for b in model['boxes']:
        out += [hexf(v) for v in b['min'] + b['max']] + [str(s) for s in b['surface']]
    out.append(str(len(model['vertices'])))
    out += [str(c) for v in model['vertices'] for c in v]
    out.append(str(len(model['triangles'])))
    out += [str(c) for t in model['triangles'] for c in t]
    return ' '.join(out)


def synthetic_scene(rng, kind):
    """The model (ped faces +y from the model origin) and the ped's start height above z = 0."""
    s = Shape()
    material = rng.choice([0, 0, 1, 4, 9, 12])
    if kind == 'steep':
        material = rng.choice([17, 18])
    s.floor(-14, -14, 14, 14, 0.0, material)
    if kind == 'step':
        near, height = rng.uniform(0.6, 3.0), rng.choice([0.15, 0.3, 0.45, 0.6, 0.8, 1.0, 1.3])
        if rng.random() < 0.5:
            s.box((-3.0, near, -0.5), (3.0, near + rng.uniform(1.0, 4.0), height), material)
        else:
            far = near + rng.uniform(1.0, 4.0)
            s.floor(-3, near, 3, far, height, material)
            s.wall_facing_minus_y(-3, 3, near, 0.0, height, material)
    elif kind == 'ramp':
        near, length, rise = rng.uniform(0.5, 2.5), rng.uniform(1.5, 5.0), rng.uniform(0.2, 3.0)
        s.quad((-3, near, 0.0), (3, near, 0.0), (3, near + length, rise), (-3, near + length, rise),
               rng.choice([material, 17]))
        s.floor(-3, near + length, 3, near + length + 4, rise, material)
    elif kind == 'ceiling':
        s.ceiling(-4, -4, 4, 6, rng.uniform(1.5, 2.9), material)
    elif kind == 'wall':
        # Near 0.5 m the climb-jump sphere (0.25 m ahead, radius 0.25) just reaches the wall.
        distance = rng.choice([rng.uniform(0.25, 1.4), 0.45, 0.52, 0.53])
        s.wall_facing_minus_y(-3, 3, distance, 0.0, rng.uniform(1.0, 3.0), material)
    elif kind == 'ledge':
        drop = rng.choice([0.8, 1.6, 2.6, 3.6, 5.0, 7.5, 14.0, 25.0])
        edge = rng.uniform(0.3, 2.0)
        s = Shape()
        s.floor(-14, -14, 14, edge, 0.0, material)
        s.wall_facing_minus_y(-14, 14, edge, -drop, 0.0, material)
        s.quad((-14, edge, -drop), (14, edge, -drop), (14, edge + 20, -drop), (-14, edge + 20, -drop), material)
    return s.model()


def rotation_matrix(heading, position):
    c, s = f32(math.cos(heading)), f32(math.sin(heading))
    return [(c, s, 0.0), (f32(-s), c, 0.0), (0.0, 0.0, 1.0), tuple(f32(v) for v in position)]


# --- scenes ---------------------------------------------------------------------------------

MOVES = ['idle', 'walk', 'run', 'sprint', 'walkrun', 'runsprint', 'defaultrun', 'launching', 'none']


def anim_ops(rng, move):
    """CAnimManager calls that set the clump up before the jump, as ('add'|'blend', group, id[, delta])
    and ('set', ordinal, field, value) on the association list (newest first)."""
    group = rng.choice([54, 54, 0])
    ops = [('add', group, 3)]
    if move == 'walk':
        ops.append(('add', group, 0))
    elif move == 'run':
        ops.append(('add', group, 1))
    elif move == 'sprint':
        ops.append(('add', group, 2))
    elif move == 'walkrun':
        w = f32(rng.uniform(0.1, 0.9))
        ops += [('add', group, 0), ('add', group, 1), ('set', 0, 'blend', w), ('set', 1, 'blend', f32(1 - w))]
    elif move == 'runsprint':
        w = f32(rng.uniform(0.1, 0.9))
        ops += [('add', group, 1), ('blend', group, 2, rng.choice([2.0, 4.0, 8.0])), ('set', 0, 'blend', w)]
    elif move == 'defaultrun':
        ops += [('add', 0, 1), ('set', 0, 'time', f32(rng.uniform(0.0, 0.6)))]
    elif move == 'launching':
        ops += [('add', group, 1), ('add', 0, rng.choice([116, 117]))]
    elif move == 'none':
        ops = []
    if rng.random() < 0.3 and ops:
        ops.append(('set', 0, 'time', f32(rng.uniform(0.0, 0.5))))
    return ops


def apply_ops(oracle, ops, emit):
    for op in ops:
        if op[0] == 'add':
            oracle.call(ADD_ANIMATION, FAKE_CLUMP, op[1], op[2])
            emit('anim', 'add', op[1], op[2])
        elif op[0] == 'blend':
            oracle.call(BLEND_ANIMATION, FAKE_CLUMP, op[1], op[2], fbits(op[3]))
            emit('anim', 'blend', op[1], op[2], hexf(op[3]))
        else:
            listed = oracle.associations()
            if op[1] >= len(listed):
                continue
            target = listed[op[1]]
            if op[2] == 'blend':
                oracle.write(target + 0x18, '<f', op[3])
            else:
                oracle.write(target + 0x20, '<f', op[3])
            emit('anim', 'set', op[1], op[2], hexf(op[3]))


def modifier_cases(oracle, emit, rng):
    cases = [(200.0, 50.0), (0.0, 0.0), (1000.0, 1000.0), (600.0, 50.0), (200.0, 1000.0), (1000.0, 0.0),
             (199.99, 50.0), (800.0, 800.0)]
    cases += [(f32(rng.uniform(-50, 1100)), f32(rng.uniform(-50, 1100))) for _ in range(500)]
    for fat, muscle in cases:
        oracle.write(STAT_FAT, '<f', fat)
        oracle.write(STAT_MUSCLE, '<f', muscle)
        value = oracle.floating(GET_FAT_AND_MUSCLE_MODIFIER, 2)
        emit('modifier', hexf(fat), hexf(muscle), '%08x' % value)


def run_scene(oracle, args, number, rng, real_models, emit, stats):
    oracle.heap = oracle.scene_mark
    oracle.buildings = []
    oracle.clear_sectors()
    emit('world')
    centre = (f32(50 * rng.randrange(-40, 40) + rng.uniform(-3, 3)),
              f32(50 * rng.randrange(-40, 40) + rng.uniform(-3, 3)))
    base_z = f32(rng.uniform(0, 40))
    heading = f32(rng.uniform(-math.pi, math.pi))
    kinds = ['flat', 'flat', 'step', 'step', 'step', 'ramp', 'ramp', 'ceiling', 'wall', 'ledge', 'ledge', 'steep']
    kind = 'real' if real_models and number % 8 == 7 else rng.choice(kinds)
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
            emit('building', entry['file'], entry['name'], *('%08x' % bits(v) for row in matrix for v in row))
        top = ppo.transform(placed[0], (0.0, 0.0, chosen[0]['model']['boxMax'][2]))[2]
        start = (f32(centre[0] + rng.uniform(-2, 2)), f32(centre[1] + rng.uniform(-2, 2)),
                 f32(max(top, base_z) + rng.uniform(1.0, 2.0)))
    else:
        model = synthetic_scene(rng, kind)
        matrix = rotation_matrix(heading, (centre[0], centre[1], base_z))
        oracle.add_building(model, matrix)
        emit(synth_line(model))
        emit('place', *('%08x' % bits(v) for row in matrix for v in row))
        lift = 1.0 if rng.random() < 0.85 else f32(rng.uniform(1.1, 1.8))
        offset = rng.uniform(-0.5, 0.5)
        start = tuple(f32(v) for v in ppo.transform(matrix, (offset, 0.0, lift)))
    ped_type = 0 if rng.random() < 0.85 else 7
    oracle.clump(oracle.bones, 8, True)
    ped = oracle.create_ped(ped_type, start, heading)
    oracle.intelligence, = oracle.read(ped + 0x47C, '<I')
    oracle.write(oracle.intelligence + 0x30, '<I', ped)  # CTaskManager::m_pPed
    oracle.write(ped + 0x18, '<I', FAKE_CLUMP)
    oracle.write(oracle.data + 0xC, '<I', ped + 0x4D8)   # m_PedPosition -> m_vecAnimMovingShiftLocal
    move = rng.choice(MOVES)
    move_state = {'idle': 1, 'walk': 4, 'run': 6, 'sprint': 7, 'walkrun': 4, 'runsprint': 7,
                  'defaultrun': 6, 'launching': 6, 'none': 1}[move]
    oracle.write(ped + 0x534, '<i', move_state)
    mbr = f32(rng.choice([0.0, 1.0, 1.4, 1.6, 2.0, 2.1333334, rng.uniform(0, 2.2)]))
    if ped_type == 0:
        oracle.write(oracle.read(ped + 0x480, '<I')[0] + 0x14, '<f', mbr)
    stick = rng.choice([(0, 0), (0, -128), (0, -128), (128, 0), (-128, 64), (0, 128)])
    sprint = rng.choice([0, 0, 255])
    pad = [0] * 24
    pad[0], pad[1], pad[16] = stick[0], stick[1], sprint
    oracle.write(PADS, '<24h', *pad)
    oracle.write(PADS + 0x30, '<24h', *pad)
    fat = f32(rng.choice([200.0, 200.0, rng.uniform(0, 1000)]))
    muscle = f32(rng.choice([50.0, 50.0, rng.uniform(0, 1000)]))
    oracle.write(STAT_FAT, '<f', fat)
    oracle.write(STAT_MUSCLE, '<f', muscle)
    mega = int(rng.random() < 0.05)
    oracle.uc.mem_write(CHEAT_MEGAJUMP, bytes([mega]))
    oracle.write(CURR_AREA, '<I', 0)
    oracle.players_group = int(ped_type != 0 and rng.random() < 0.5)
    force_climb = rng.choice([0, 0, 0, -1, 1])
    base_step = rng.choice([1.0, 1.0, 1.0, 0.5, 1.6666666, 2.0, 0.3333333, 2.5])
    jump_frame = rng.choice([0, 1, 3, 6, 10, 18])
    second_jump = rng.random() < 0.1
    modifier = oracle.floating(GET_FAT_AND_MUSCLE_MODIFIER, 2)
    emit('scene', number, kind, ped_type, move_state, hexf(heading), hexf(mbr), stick[0], stick[1], sprint, hexf(fat),
         hexf(muscle), '%08x' % modifier, mega, oracle.players_group, force_climb)
    emit(oracle.ped_line(ped))
    apply_ops(oracle, anim_ops(rng, move), emit)
    _, lines = oracle.assoc_lines()
    for line in lines:
        emit(line)
    time_ms = rng.randrange(0, 1 << 30)
    finished_frames = 0
    jumped = False
    for frame in range(args.frames):
        if frame == jump_frame or (second_jump and jumped and frame == jump_frame + 40):
            line, _ = oracle.task_line([])
            if line == 'task none':
                oracle.start_jump(force_climb)
                emit('jump')
                jumped = True
        time_step = f32(base_step * (rng.uniform(0.8, 1.2) if frame % 7 == 3 else 1.0))
        time_ms = (time_ms + int(time_step * 20)) & 0xFFFFFFFF
        oracle.frame(ped, time_step, time_ms, frame)
        listed, assoc = oracle.assoc_lines()
        task, leaf = oracle.task_line(listed)
        emit('step', '%08x' % bits(time_step), time_ms)
        if leaf is not None and leaf not in (0xD2, 0xF1, 0xF2, 0x1F4, -1):
            emit('fall', leaf)
            stats['fall'] += 1
            break
        emit(oracle.ped_line(ped))
        emit(task)
        for line in assoc:
            emit(line)
        emit('end')
        stats['frames'] += 1
        stats['leaf'][leaf] = stats['leaf'].get(leaf, 0) + 1
        if jumped and task == 'task none':
            finished_frames += 1
            if finished_frames > 6 and not (second_jump and frame < jump_frame + 40):
                break


def prepare(args):
    oracle = JumpOracle(args.exe)
    text = (args.content / 'data' / 'animgrp.dat').read_bytes().decode('latin1')
    args.output.parent.mkdir(parents=True, exist_ok=True)
    rng = random.Random(0x4A554D50)
    stats = {'frames': 0, 'fall': 0, 'leaf': {}}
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
        modifier_cases(oracle, emit, random.Random(0x4D4F44))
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
    manifest.update({'scenes': args.scenes, 'frames': stats['frames'], 'falls': stats['fall'],
                     'leaf_frames': {str(k): v for k, v in stats['leaf'].items()}, 'unicorn_version': UNICORN_VERSION,
                     'method': 'Unicorn x86, x87 PC=24; original tasks, task manager, CAnimManager, CAnimBlend* and '
                               'ped physics; services and climbing as listed in the script'})
    args.output.with_suffix('.identity.json').write_text(json.dumps(manifest, indent=2) + '\n', encoding='utf-8')
    print(f"{args.scenes} scenes, {stats['frames']} frames, {stats['fall']} falls, leaves {stats['leaf']}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--scenes', type=int, default=200)
    parser.add_argument('--frames', type=int, default=160)
    parser.add_argument('--real', type=int, default=1, help='1: every eighth scene on real collision models')
    parser.add_argument('--upstream', type=Path, help='gta-reversed checkout to verify the consulted sources')
    prepare(parser.parse_args())


if __name__ == '__main__':
    main()
