"""Run the 1.0 US climb in Unicorn: the jump with CTaskSimpleClimb, its ledge search and camera hooks.

Usage: python tools/prepare_ped_climb_oracle.py <gta_sa.exe> <content dir> <fixture> [--upstream DIR]

Built on prepare_ped_jump_oracle.py (the jump, the task manager, CAnimManager and the ped physics
run unmodified), with CTaskSimpleClimb::TestForClimb and CPedIntelligence::GetTaskClimb now run
as well: the ledge search (ScanToGrab over the building and object lists with the sphere models
of CreateColModel), the climb task (grab, pull up, stand up, vault, finish, giving up), the
climb branches of CTaskSimpleJump, CTaskSimpleInAir and CTaskComplexInAirAndLand, the climbing
player's bSkipLineCol in CPhysical::CheckCollision and CPed::SpecialEntityPreCollisionStuff,
CPad::GetJump / JumpJustDown / GetExitVehicle and CTaskSimpleClimb's camera hooks.

Scenes: walls and blocks 0.4-3.5 m high, thin fences with a drop behind, roof edges (from below
and from the roof), failed ledges (too high, unclimbable surfaces, no room to stand, sloped or
turned tops), static CObjects from data/object.dat on a crate model, and real collision models
of the player's map. Objects come in as prepare_ped_objects_oracle builds them (the original
CObjectData::SetObjectData). After every frame the fixture holds the jump oracle's lines, the
climb fields of the task tree and, while the ped climbs, the outputs of
CTaskSimpleClimb::GetCameraTargetPos and GetCameraStickModifier for random camera angles and
stick values, for tests/ped_climb_comparison.cpp. Services replaced: those of the jump oracle
(audio, events, the task pool, ...) and of the objects oracle (stats, glass, ObjectDamage and
AddToMovingList are recorded, not run). The fixture is derived data and stays in the build
directory.
"""
import argparse
import json
import math
from pathlib import Path
import random
import struct

import prepare_ped_jump_oracle as pj
import prepare_ped_objects_oracle as po
import prepare_ped_physics_oracle as ppo
from prepare_anim_manager_oracle import GROUPS, NUM_DEFINITIONS, setup_blocks
from prepare_anim_oracle import skin
from prepare_collision_oracle import RETURN, STACK, load_models
from anim_oracle import FAKE_CLUMP, f32, fbits, hexf
from surfaces_handling_oracle import identity
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import (UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESI, UC_X86_REG_ESP,
                               UC_X86_REG_FPCW, UC_X86_REG_GDTR, UC_X86_REG_SS)

SOURCES = dict(pj.SOURCES)
SOURCES.update({
    'Tasks/TaskTypes/TaskSimpleClimb.cpp': '3e70504b7b9a7a02b47b3038b3621340e4fdd4e242ef2bb62ae58611a60234fb',
    'Tasks/TaskTypes/TaskSimpleClimb.h': '945dc59db432d358c436dcffa3af5a850c50fbfaa59e6d96110d943c79d51d63',
    'Tasks/TaskTypes/TaskSimpleClimb_models.h': '8ea3f37578e8df2e2f15684e3938de5f291a6f99c930beccc040b939c76f9b5f',
})
CLIMB_VTABLE = 0x87059C
CREATE_COL_MODEL = 0x67A890
CLIMB_MODELS = (0xC19518, 0xC19548, 0xC19578, 0xC195A8)
GET_TASK_CLIMB = 0x601180
CAMERA_TARGET, CAMERA_STICK = 0x67A390, 0x67A5D0
GET_FAT_AND_MUSCLE_MODIFIER = 0x559AF0
ANIM_GROUP = 0x4D4

# The climb runs for real: TestForClimb and GetTaskClimb are no longer replaced.
for _address in (0x6803A0, 0x601180):
    pj.SKIPS.pop(_address, None)
pj.VTABLES[CLIMB_VTABLE] = 0xFE
pj.CALLBACKS[0x67A380] = 'climb'
# Object model ids clear of the buildings' (ppo.BUILDING_MODEL_BASE + entity index).
po.MODEL_BASE = 3000
JUMP_LEAVES = (0xD2, 0xF1, 0xF2, 0x1F4, 0xFE)
CLIMB_PAIRS = [(0, 121), (0, 128), (0, 129), (0, 130), (0, 131), (0, 132), (0, 133), (0, 134)]


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


class ClimbOracle(pj.JumpOracle):
    build_model = po.ObjectsOracle.build_model
    run_stub = po.ObjectsOracle.run_stub
    scene_model = po.ObjectsOracle.scene_model
    add_entity = po.ObjectsOracle.add_entity
    object_state = po.ObjectsOracle.object_state

    def __init__(self, exe):
        super().__init__(exe)
        # What ObjectsOracle.__init__ prepares: flat segments, the plane loop, a model vtable.
        flat = lambda access: struct.pack('<HHBBBB', 0xFFFF, 0, 0, access, 0xCF, 0)
        self.uc.mem_write(po.GDT, bytes(8) + flat(0x9B) + flat(0x93))
        self.uc.reg_write(UC_X86_REG_GDTR, (0, po.GDT, 24 - 1, 0))
        self.uc.reg_write(UC_X86_REG_SS, 0x10)
        call = po.TRIANGLE_PLANE_SET - (po.PLANE_STUB + 9)
        self.uc.mem_write(po.PLANE_STUB, b'\x56\x55\x89\xf9\xe8' + struct.pack('<i', call) +
                          b'\x83\xc6\x08\x83\xc7\x0a\x4b\x75\xee\xc3')
        self.uc.mem_write(po.MODEL_VTABLE + 0x40, b'\x31\xc0\xc3')
        self.uc.mem_write(po.MODEL_VTABLE, struct.pack('<16I', *([po.MODEL_VTABLE + 0x40] * 16)))
        self.objects = {}
        self.moving = set()
        self.damage = []
        self.colmodels = {}
        # ScanToGrabSectorList's static CMatrix (0xC195E8): constructed, its atexit not needed.
        guard, = self.read(0xC19630, '<I')
        self.write(0xC19630, '<I', guard | 1)
        for address in po.OBJECT_SKIPS:
            self.uc.hook_add(UC_HOOK_CODE, self.object_skip, begin=address, end=address)
        self.uc.hook_add(UC_HOOK_CODE, self.object_damage, begin=po.OBJECT_DAMAGE, end=po.OBJECT_DAMAGE)
        self.uc.hook_add(UC_HOOK_CODE, self.add_moving, begin=po.ADD_TO_MOVING_LIST, end=po.ADD_TO_MOVING_LIST)

    def object_skip(self, uc, address, size, _):
        pop, value = po.OBJECT_SKIPS[address]
        self.ret(uc, value, pop)

    def object_damage(self, uc, address, size, _):
        sp = uc.reg_read(UC_X86_REG_ESP)
        ret, intensity, point, direction, damager, weapon = struct.unpack('<IfIIII', uc.mem_read(sp, 24))
        self.damage.append(self.entity_index(uc.reg_read(UC_X86_REG_ECX)))
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + 0x14)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def add_moving(self, uc, address, size, _):
        self.moving.add(uc.reg_read(UC_X86_REG_ECX))
        sp = uc.reg_read(UC_X86_REG_ESP)
        uc.reg_write(UC_X86_REG_ESP, sp + 4)
        uc.reg_write(UC_X86_REG_EIP, struct.unpack('<I', uc.mem_read(sp, 4))[0])

    def entity_index(self, pointer):
        if pointer and pointer == getattr(self, 'ped', None):
            return -2
        return self.buildings.index(pointer) if pointer in self.buildings else -1

    def clear_scene(self):
        self.clear_sectors()
        self.uc.mem_write(po.REPEAT_SECTORS, bytes(256 * 12))
        self.buildings = []
        self.objects = {}
        self.moving = set()
        self.damage = []
        self.colmodels = {}

    # --- the climb models and modifiers ---------------------------------------------------

    def climb_models(self, emit):
        self.call(CREATE_COL_MODEL)
        for which, address in enumerate(CLIMB_MODELS):
            box = self.read(address, '<10f')
            data, = self.read(address + 0x2C, '<I')
            count, = self.read(data, '<h')
            spheres, = self.read(data + 8, '<I')
            words = [hexf(v) for v in box]
            for k in range(count):
                cx, cy, cz, radius = self.read(spheres + 0x14 * k, '<4f')
                surface = self.read(spheres + 0x14 * k + 0x10, '<4B')
                words += [hexf(cx), hexf(cy), hexf(cz), hexf(radius)] + [str(s) for s in surface[:3]]
            emit('climbcol', which, count, *words)

    def modifiers(self, emit, rng):
        cases = [(200.0, 50.0), (400.0, 50.0), (400.00003, 0.0), (800.0, 1000.0), (800.0001, 50.0), (0.0, 0.0),
                 (1000.0, 1000.0), (1000.0, 0.0), (600.0, 500.0)]
        cases += [(f32(rng.uniform(-50, 1100)), f32(rng.uniform(-50, 1100))) for _ in range(300)]
        for fat, muscle in cases:
            self.write(pj.STAT_FAT, '<f', f32(fat))
            self.write(pj.STAT_MUSCLE, '<f', f32(muscle))
            zero = self.floating(GET_FAT_AND_MUSCLE_MODIFIER, 0)
            one = self.floating(GET_FAT_AND_MUSCLE_MODIFIER, 1)
            emit('climbmod', hexf(f32(fat)), hexf(f32(muscle)), '%08x' % zero, '%08x' % one)

    # --- the task tree ----------------------------------------------------------------------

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
            if kind in JUMP_LEAVES or kind not in pj.VTABLES.values():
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
            task = self.read(task + 8, '<I')[0] if kind in (0xD3, 0xF0) else 0
        line = (f"task {v['sub']} {v['leaf']} {v['force']} {v['launch']} | {v['jump']} | {v['hit']} | {v['ial']} | "
                f"{v['air']} | {v['land']}")
        return line, v['leaf']

    def climb_line(self, listed):
        """The climb fields: CTaskSimpleJump +0x8..+0x1C, CTaskSimpleInAir +0x8..+0x18 and +0x38,
        all of CTaskSimpleClimb."""
        ref = lambda a: listed.index(a) if a in listed else (-1 if a == 0 else -2)
        found = lambda pos, angle, surface, entity: (f'{self.entity_index(entity)} ' +
                                                     ' '.join('%08x' % bits(x) for x in pos + (angle,)) + f' {surface}')
        jump = air = '-1 00000000 00000000 00000000 00000000 0'
        in_air = 0
        climb = '0'
        root, = self.read(self.intelligence + 4 + 4 * 3, '<I')
        task = self.read(root + 8, '<I')[0] if root else 0
        while task:
            kind = self.task_type(task)
            if kind == 0xD2:
                jump = found(self.read(task + 8, '<3f'), self.read(task + 0x14, '<f')[0],
                             self.read(task + 0x18, '<B')[0], self.read(task + 0x1C, '<I')[0])
            elif kind == 0xF1:
                in_air = 1
                air = found(self.read(task + 8, '<3f'), self.read(task + 0x14, '<f')[0],
                            self.read(task + 0x18, '<B')[0], self.read(task + 0x38, '<I')[0])
            elif kind == 0xFE:
                b = self.read(task + 8, '<5Bbbb')
                fall, = self.read(task + 0x10, '<b')
                heading, = self.read(task + 0x14, '<f')
                pos = self.read(task + 0x18, '<3f')
                entity, counter, anim = self.read(task + 0x24, '<IHxxI')
                climb = (f'1 {b[0]} {b[1]} {b[2]} {b[3]} {b[4]} {b[5]} {b[6]} {b[7] & 0xFF} {fall} '
                         f'{bits(heading):08x} ' + ' '.join('%08x' % bits(x) for x in pos) +
                         f' {self.entity_index(entity)} {counter} {ref(anim)}')
            task = self.read(task + 8, '<I')[0] if kind in (0xD3, 0xF0) else 0
        return f'climb {jump} | {in_air} {air} | {climb}'

    def camera(self, ped, rng):
        """GetCameraTargetPos and GetCameraStickModifier of the active climb, or None."""
        task = self.call(GET_TASK_CLIMB, this=self.intelligence)
        if not task:
            return None
        out = self.alloc(16)
        self.call(CAMERA_TARGET, ped, out, this=task)
        target = self.read(out, '<3I')
        values = [f32(rng.uniform(-1.2, 0.8)), f32(rng.uniform(-math.pi, math.pi) * rng.choice([1, 1, 3])),
                  f32(rng.choice([0.0, rng.uniform(-0.05, 0.05)])), f32(rng.choice([0.0, rng.uniform(-0.05, 0.05)]))]
        cells = self.alloc(struct.pack('<4f', *values))
        self.call(CAMERA_STICK, ped, cells, cells + 4, cells + 8, cells + 12, this=task)
        after = self.read(cells, '<4I')
        return ('cam ' + ' '.join('%08x' % bits(v) for v in values) + ' | ' + ' '.join('%08x' % v for v in target) +
                ' ' + ' '.join('%08x' % v for v in after))

    def frame(self, ped, time_step, time_ms, number):
        self.write(ppo.TIME_STEP, '<f', time_step)
        self.write(ppo.TIME_MS, '<I', time_ms)
        self.write(ppo.FRAME_COUNTER, '<I', number)
        self.uc.mem_write(ppo.SLOW_MOTION, b'\0')
        self.call(pj.UPDATE_ANIMATIONS, FAKE_CLUMP, fbits(f32(time_step * f32(0.02))), 1)
        self.call(ppo.PED_PROCESS_CONTROL, ecx=ped)
        if self.read(ped + 0x1C, '<I')[0] & 0x40:
            # CWorld::Process (0x568667): postponed behind the object it stands on.
            self.uc.mem_write(po.FORCE_PROCESS_CONTROL, b'\1')
            self.call(ppo.PED_PROCESS_CONTROL, ecx=ped)
            self.uc.mem_write(po.FORCE_PROCESS_CONTROL, b'\0')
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


# --- scenes ---------------------------------------------------------------------------------

def unclimbable(oracle):
    """Surfaces whose CanClimb bit is clear (SurfaceInfos_c::CanClimb, 0x55EA10)."""
    out = []
    for surface in range(179):
        if not oracle.call(0x55EA10, surface, this=ppo.SURFACE_INFOS) & 0xFF:
            out.append(surface)
    return out


def ledge_scene(rng, kind, bad_surfaces):
    """The model (the ped faces +y from the model origin, standing at y = 0 on z = 0), the
    ped's start (x, y, z above z = 0) and a short description."""
    s = pj.Shape()
    material = rng.choice([0, 0, 1, 4, 9, 12])
    near = rng.uniform(0.35, 2.2)
    start = (rng.uniform(-0.4, 0.4), 0.0, 1.0)
    if kind == 'low':
        # A low block just out of reach of the near spheres: its flat top meets the far ones.
        near = rng.uniform(0.8, 1.6)
    if kind in ('wall', 'low', 'high', 'noclimb', 'slope', 'turned'):
        s.floor(-14, -14, 14, 14, 0.0, material)
        height = {'wall': rng.choice([0.5, 0.9, 1.2, 1.5, 1.8, 2.1, 2.4, 2.7, 3.0, 3.2, rng.uniform(0.4, 3.3)]),
                  'high': rng.uniform(3.4, 6.0), 'low': rng.uniform(0.9, 1.6)}.get(kind, rng.uniform(0.8, 3.0))
        depth = rng.choice([0.3, 1.0, 3.0, rng.uniform(0.2, 5.0)])
        top = material
        if kind == 'noclimb' and bad_surfaces:
            top = rng.choice(bad_surfaces)
        width = rng.uniform(1.5, 6.0)
        if kind == 'turned':
            # A wall turned 30..80 degrees from the ped's facing.
            angle = math.radians(rng.choice([-1, 1]) * rng.uniform(30, 80))
            c, si = math.cos(angle), math.sin(angle)
            corners = [(-width, near), (width, near)]
            (ax, ay), (bx, by) = [(x * c - (y - near) * si, x * si + (y - near) * c + near) for x, y in corners]
            nx, ny = -si * depth, c * depth
            s.quad((ax, ay, 0.0), (ax, ay, height), (bx, by, height), (bx, by, 0.0), top)
            s.quad((ax, ay, height), (ax + nx, ay + ny, height), (bx + nx, by + ny, height), (bx, by, height), top)
        elif kind == 'slope':
            rise = rng.uniform(0.3, 1.5)
            s.wall_facing_minus_y(-width, width, near, 0.0, height, top)
            s.quad((-width, near, height), (width, near, height), (width, near + depth, height + rise),
                   (-width, near + depth, height + rise), top)
        elif rng.random() < 0.5:
            s.box((-width, near, -0.5), (width, near + depth, height), top)
        else:
            s.wall_facing_minus_y(-width, width, near, 0.0, height, top)
            s.floor(-width, near, width, near + depth, height, top)
        if kind == 'wall' and rng.random() < 0.2:
            # Something above the top: no room to stand.
            s.ceiling(-width, near - 0.3, width, near + depth, height + rng.uniform(0.6, 1.6), material)
        return s.model(), start, f'{kind} {height:.2f} {near:.2f}'
    if kind == 'fence':
        drop = rng.choice([0.0, 0.0, 0.5, 1.5, 3.0, 6.0])
        height = rng.uniform(0.7, 2.3)
        thick = rng.uniform(0.05, 0.3)
        s.floor(-14, -14, 14, near, 0.0, material)
        s.floor(-14, near + thick, 14, 20, -drop, material)
        if drop > 0:
            s.wall_facing_minus_y(-14, 14, near + thick, -drop, 0.0, material)
        s.box((-6.0, near, -0.2), (6.0, near + thick, height), material)
        return s.model(), start, f'fence {height:.2f} {drop:.1f}'
    if kind == 'roof':
        height = rng.uniform(2.3, 3.4)
        lip = rng.choice([0.0, 0.0, 0.25])
        s.floor(-14, -14, 14, 14, 0.0, material)
        s.box((-8.0, near, -0.5), (8.0, near + 8.0, height), material)
        if lip:
            s.box((-8.0, near, height), (8.0, near + 0.2, height + lip), material)
        return s.model(), start, f'roof {height:.2f}'
    # 'rooftop': the ped runs off a roof edge; a lower roof or a parapet may be ahead.
    height = rng.uniform(3.0, 8.0)
    s.floor(-14, -14, 14, near, height, material)
    s.wall_facing_minus_y(-14, 14, near, 0.0, height, material)
    s.floor(-14, near, 14, 20, 0.0, material)
    gap = rng.uniform(0.6, 2.5)
    s.box((-6.0, near + gap, -0.5), (6.0, near + gap + 4.0, height + rng.uniform(-1.5, 1.2)), material)
    return s.model(), (start[0], start[1], height + 1.0), f'rooftop {height:.1f}'


def crate_model(rng):
    s = pj.Shape()
    size = rng.uniform(0.6, 1.6)
    height = rng.uniform(0.5, 2.6)
    s.box((-size / 2, -size / 2, 0.0), (size / 2, size / 2, height), rng.choice([0, 4, 9]))
    return s.model(), height


def object_info(rng, rows):
    """A row of object.dat that leaves a placed object static (fixed or with an uproot limit)."""
    usable = [r for r in rows.values() if r['mass'] >= f32(99998.0) or r['uproot'] > 0]
    return rng.choice(usable)


PAD_PATTERNS = ['hold', 'hold', 'tap', 'none', 'late', 'exit']


def pad_buttons(pattern, frame, rng):
    """Square (jump) now and last frame, triangle (exit), for a scene's pad pattern."""
    if pattern == 'hold':
        return 1, 1, 0
    if pattern == 'tap':
        down = frame % 23 in (0, 1)
        return int(down), int(frame % 23 == 1), 0
    if pattern == 'late':
        return int(frame > 60), int(frame > 61), 0
    if pattern == 'exit':
        return 1, 1, int(frame in (70, 71, 120))
    return 0, 0, 0


def place_entity(oracle, model, matrix, emit, info=None):
    # A name per entity: ObjectsOracle.scene_model shares models by file and name.
    name = f'synth{len(oracle.buildings)}'
    entity = {'col': {'file': '-', 'name': name, 'model': model}, 'matrix': matrix, 'uses': True, 'info': info}
    if not info:
        address = oracle.add_building(model, matrix)
        emit(pj.synth_line(model))
        emit('place', ' '.join('%08x' % bits(v) for row in matrix for v in row))
        return address
    oracle.uc.mem_write(po.OBJECT_INFOS, po.info_bytes(info))
    address, model_id = oracle.add_entity(entity, 0)
    m = ' '.join('%08x' % bits(v) for row in matrix for v in row)
    if info:
        emit(pj.synth_line(model))
        emit('object', model_id, m, 'info', po.info_text(info), 'state', oracle.object_state(address))
    else:
        emit(pj.synth_line(model))
        emit('place', m)
    return address


def run_scene(oracle, args, number, rng, real_models, rows, bad_surfaces, emit, stats):
    oracle.heap = oracle.scene_mark
    oracle.clear_scene()
    emit('world')
    centre = (f32(50 * rng.randrange(-40, 40) + rng.uniform(-3, 3)),
              f32(50 * rng.randrange(-40, 40) + rng.uniform(-3, 3)))
    base_z = f32(rng.uniform(0, 40))
    heading = f32(rng.uniform(-math.pi, math.pi))
    kinds = ['wall', 'wall', 'wall', 'wall', 'low', 'low', 'fence', 'fence', 'roof', 'rooftop', 'high', 'noclimb',
             'slope', 'turned', 'turned', 'object', 'object']
    kind = 'real' if real_models and number % 8 == 7 else rng.choice(kinds)
    matrix = pj.rotation_matrix(heading, (centre[0], centre[1], base_z))
    if kind == 'real':
        floor = pj.Shape()
        floor.floor(-40, -40, 40, 40, 0.0, 0)
        place_entity(oracle, floor.model(), matrix, emit)
        entry = rng.choice(real_models)
        m = entry['model']
        # The building just ahead of the ped, its near face 0.4..1.6 m away, bottom on the floor.
        offset = (rng.uniform(-1, 1) * 0.4 * (m['boxMax'][0] - m['boxMin'][0]) - (m['boxMin'][0] + m['boxMax'][0]) / 2,
                  rng.uniform(0.4, 1.6) - m['boxMin'][1], -m['boxMin'][2] - rng.uniform(0.0, 0.3))
        placed = pj.rotation_matrix(heading, ppo.transform(matrix, offset))
        oracle.add_building(m, placed)
        emit('building', entry['file'], entry['name'], *('%08x' % bits(v) for row in placed for v in row))
        start = tuple(f32(v) for v in ppo.transform(matrix, (0.0, 0.0, 1.0)))
        detail = entry['name']
    elif kind == 'object':
        floor = pj.Shape()
        floor.floor(-14, -14, 14, 14, 0.0, rng.choice([0, 1, 4]))
        place_entity(oracle, floor.model(), matrix, emit)
        crate, height = crate_model(rng)
        near = rng.uniform(0.6, 2.0)
        turn = f32(heading + rng.choice([0.0, 0.0, rng.uniform(-0.6, 0.6)]))
        info = object_info(rng, rows)
        place_entity(oracle, crate, pj.rotation_matrix(turn, ppo.transform(matrix, (rng.uniform(-0.3, 0.3), near, 0.0))),
                     emit, info)
        start = tuple(f32(v) for v in ppo.transform(matrix, (0.0, 0.0, 1.0)))
        detail = f'crate {height:.2f}'
    else:
        model, local, detail = ledge_scene(rng, kind, bad_surfaces)
        place_entity(oracle, model, matrix, emit)
        start = tuple(f32(v) for v in ppo.transform(matrix, local))
    ped_type = 0 if rng.random() < 0.88 else 7
    oracle.clump(oracle.bones, 8, True)
    ped = oracle.create_ped(ped_type, start, heading)
    oracle.intelligence, = oracle.read(ped + 0x47C, '<I')
    oracle.write(oracle.intelligence + 0x30, '<I', ped)
    oracle.write(ped + 0x18, '<I', FAKE_CLUMP)
    oracle.write(oracle.data + 0xC, '<I', ped + 0x4D8)
    group = 54 if ped_type == 0 else 0
    oracle.write(ped + ANIM_GROUP, '<i', group)
    move = rng.choice(['idle', 'walk', 'run', 'run', 'sprint', 'sprint', 'walkrun', 'runsprint'])
    move_state = {'idle': 1, 'walk': 4, 'run': 6, 'sprint': 7, 'walkrun': 4, 'runsprint': 7}[move]
    oracle.write(ped + 0x534, '<i', move_state)
    mbr = f32(rng.choice([0.0, 1.0, 1.6, 2.0, rng.uniform(0, 2.2)]))
    if ped_type == 0:
        oracle.write(oracle.read(ped + 0x480, '<I')[0] + 0x14, '<f', mbr)
    stick = rng.choice([(0, -128), (0, -128), (0, 0), (64, -128)])
    sprint = rng.choice([0, 255])
    pattern = rng.choice(PAD_PATTERNS)
    pad = [0] * 24
    pad[0], pad[1], pad[16] = stick[0], stick[1], sprint
    oracle.write(pj.PADS, '<24h', *pad)
    oracle.write(pj.PADS + 0x30, '<24h', *pad)
    fat = f32(rng.choice([200.0, 200.0, 450.0, 650.0, 900.0, rng.uniform(0, 1000)]))
    muscle = f32(rng.choice([50.0, 50.0, rng.uniform(0, 1000)]))
    oracle.write(pj.STAT_FAT, '<f', fat)
    oracle.write(pj.STAT_MUSCLE, '<f', muscle)
    mega = 0
    oracle.uc.mem_write(pj.CHEAT_MEGAJUMP, b'\0')
    area = 0 if rng.random() < 0.94 else 3
    oracle.write(pj.CURR_AREA, '<I', area)
    oracle.players_group = int(ped_type != 0 and rng.random() < 0.5)
    force_climb = rng.choice([0, 0, 0, 0, 1, -1]) if ped_type == 0 else rng.choice([1, 1, 0])
    base_step = rng.choice([1.0, 1.0, 1.0, 0.5, 1.6666666, 2.0, 0.3333333])
    jump_frame = rng.choice([0, 1, 3, 6, 10])
    modifier = oracle.floating(pj.GET_FAT_AND_MUSCLE_MODIFIER, 2)
    zero = oracle.floating(GET_FAT_AND_MUSCLE_MODIFIER, 0)
    one = oracle.floating(GET_FAT_AND_MUSCLE_MODIFIER, 1)
    emit('scene', number, kind, ped_type, move_state, hexf(heading), hexf(mbr), stick[0], stick[1], sprint, hexf(fat),
         hexf(muscle), '%08x' % modifier, mega, oracle.players_group, force_climb, area, '%08x' % zero, '%08x' % one,
         group)
    emit('#', detail)
    emit(oracle.ped_line(ped))
    pj.apply_ops(oracle, pj.anim_ops(rng, move if move != 'walkrun' else 'walkrun'), emit)
    _, lines = oracle.assoc_lines()
    for line in lines:
        emit(line)
    time_ms = rng.randrange(0, 1 << 30)
    finished_frames = 0
    jumped = False
    climbed = False
    cam_rng = random.Random(number * 7919 + 17)
    for frame in range(args.frames):
        if frame == jump_frame:
            line, _ = oracle.task_line([])
            if line == 'task none':
                oracle.start_jump(force_climb)
                emit('jump')
                jumped = True
        square, old_square, triangle = pad_buttons(pattern, frame, rng)
        oracle.write(pj.PADS + 0x1C, '<2h', 255 * square, 255 * triangle)
        oracle.write(pj.PADS + 0x30 + 0x1C, '<h', 255 * old_square)
        emit('pad', square, old_square, triangle)
        time_step = f32(base_step * (rng.uniform(0.8, 1.2) if frame % 7 == 3 else 1.0))
        time_ms = (time_ms + int(time_step * 20)) & 0xFFFFFFFF
        oracle.frame(ped, time_step, time_ms, frame)
        listed, assoc = oracle.assoc_lines()
        task, leaf = oracle.task_line(listed)
        emit('step', '%08x' % bits(time_step), time_ms)
        if leaf is not None and leaf not in JUMP_LEAVES and leaf != -1:
            emit('fall', leaf)
            stats['fall'] += 1
            break
        emit(oracle.ped_line(ped))
        emit(task)
        emit(oracle.climb_line(listed))
        for line in assoc:
            emit(line)
        cam = oracle.camera(ped, cam_rng)
        if cam:
            emit(cam)
            stats['camera'] += 1
        emit('end')
        stats['frames'] += 1
        stats['leaf'][leaf] = stats['leaf'].get(leaf, 0) + 1
        if leaf == 0xFE:
            climbed = True
            height, = oracle.read(oracle.call(GET_TASK_CLIMB, this=oracle.intelligence) + 0xE, '<b')
            stats['heights'][height] = stats['heights'].get(height, 0) + 1
        if jumped and task == 'task none':
            finished_frames += 1
            if finished_frames > 8:
                break
    stats['climbs'] += int(climbed)
    stats['kinds'][kind] = stats['kinds'].get(kind, 0) + 1


def prepare(args):
    oracle = ClimbOracle(args.exe)
    text = (args.content / 'data' / 'animgrp.dat').read_bytes().decode('latin1')
    rows = po.parse_object_data((args.content / 'data' / 'object.dat').read_text(encoding='cp1252'))
    args.output.parent.mkdir(parents=True, exist_ok=True)
    rng = random.Random(0x434C494D)
    stats = {'frames': 0, 'fall': 0, 'camera': 0, 'climbs': 0, 'leaf': {}, 'heights': {}, 'kinds': {}}
    with args.output.open('w', encoding='ascii', newline='\n') as output:
        emit = lambda *values: output.write(' '.join(map(str, values)) + '\n')
        emit('animgrp', text.encode('latin1').hex())
        oracle.load(0x5BC910, text, 0)
        count, = oracle.read(NUM_DEFINITIONS, '<I')
        definitions = [oracle.definition(i) for i in range(count)]
        real = set()
        for group, anim in pj.PAIRS + CLIMB_PAIRS:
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
        oracle.climb_models(emit)
        oracle.modifiers(emit, random.Random(0x4D4F4431))
        bad_surfaces = unclimbable(oracle)
        models = []
        if args.real:
            models = [m for m in load_models(args.content / 'collision', None)
                      if 40 <= len(m['model']['triangles']) <= 2500 and not m['model']['spheres']]
            models = [m for m in models
                      if 6 <= max(m['model']['boxMax'][i] - m['model']['boxMin'][i] for i in range(2)) <= 60
                      and 1.0 <= m['model']['boxMax'][2] - m['model']['boxMin'][2] <= 12]
        oracle.scene_mark = oracle.heap
        for number in range(args.scenes):
            run_scene(oracle, args, number, rng, models, rows, bad_surfaces, emit, stats)
    data = [args.content / 'data' / n for n in ('animgrp.dat', 'surface.dat', 'surfinfo.dat', 'object.dat')]
    data += [args.content / 'peds' / 'fam1.glb'] + block_files
    identity(args.exe, data, args.output, SOURCES, args.upstream)
    manifest = json.loads(args.output.with_suffix('.identity.json').read_text())
    manifest.update({'scenes': args.scenes, 'frames': stats['frames'], 'climb_scenes': stats['climbs'],
                     'camera_frames': stats['camera'], 'falls': stats['fall'],
                     'leaf_frames': {str(k): v for k, v in stats['leaf'].items()},
                     'climb_heights': {str(k): v for k, v in stats['heights'].items()},
                     'kinds': stats['kinds'], 'unicorn_version': UNICORN_VERSION,
                     'method': 'Unicorn x86, x87 PC=24; original jump and climb tasks, task manager, CAnimManager, '
                               'CAnimBlend*, ped physics and CObjectData::SetObjectData; services as listed'})
    args.output.with_suffix('.identity.json').write_text(json.dumps(manifest, indent=2) + '\n', encoding='utf-8')
    print(f"{args.scenes} scenes ({stats['climbs']} climbing), {stats['frames']} frames, {stats['camera']} camera "
          f"frames, leaves {stats['leaf']}, heights {stats['heights']}, kinds {stats['kinds']}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--scenes', type=int, default=240)
    parser.add_argument('--frames', type=int, default=300)
    parser.add_argument('--real', type=int, default=1, help='1: every eighth scene on a real collision model')
    parser.add_argument('--upstream', type=Path, help='gta-reversed checkout to verify the consulted sources')
    prepare(parser.parse_args())


if __name__ == '__main__':
    main()
