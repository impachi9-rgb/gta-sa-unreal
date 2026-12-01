"""Run the 1.0 US walking-ped physics in Unicorn among the objects of the player's own map.

Each scene takes a piece of the real world around an object placement: every non-LOD
placement of maps/gta.dat, maps/default.dat and the streamed IPLs within reach, with its
COL2/COL3 model. Models with a data/object.dat row become CObjects (as CPopulation::ManageDummy
turns the dummies near the player into objects), the rest CBuildings. The object state comes
from the original CObjectData::SetObjectData (0x5A2D00). A ped then walks, runs, falls on and
stands on them frame by frame the way CWorld::Process steps it (prepare_ped_physics_oracle.py),
and the fixture records the whole ped state, every object the ped changed and the
CObject::ObjectDamage calls after each frame for tests/ped_objects_behavior.cpp.

Objects the ped uproots keep the speed it gave them: the objects' own ProcessControl,
ProcessCollision and ProcessShift do not run (they are not ported either). Only generated
fixture data is written; no executable bytes or game data.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import re
import struct

import collision_models_oracle
import prepare_collision_oracle
import prepare_ped_physics_oracle as base
from prepare_ped_physics_oracle import PedOracle, bits, f32, transform
from prepare_collision_oracle import RETURN, STACK, load_models
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import (UC_X86_REG_EAX, UC_X86_REG_EBP, UC_X86_REG_EBX, UC_X86_REG_ECX, UC_X86_REG_EDI,
                               UC_X86_REG_EIP, UC_X86_REG_ESI, UC_X86_REG_ESP, UC_X86_REG_FPCW, UC_X86_REG_GDTR,
                               UC_X86_REG_SS)
from world_coordinates import ipl_game_rotation, rotate
from world_ipl import ContentPaths, definitions, placements

OBJECT_VTABLE = 0x866F60
OBJECT_INFOS = 0xBB4A90
SET_OBJECT_DATA = 0x5A2D00
OBJECT_DAMAGE = 0x5A0D90
ADD_TO_MOVING_LIST = 0x542800
FORCE_PROCESS_CONTROL = 0xB7CD6E
REPEAT_SECTORS = 0xB992B8
TRIANGLE_PLANE_SET = 0x411660
PLANE_STUB = RETURN + 0x300
MODEL_VTABLE = RETURN + 0x380
GDT = RETURN + 0x500
MODEL_BASE = 1000
OBJECT_SIZE = 0x180

# More services the object branches reach (address: bytes popped by ret, value in EAX).
OBJECT_SKIPS = {
    0x55C180: (0, 0),   # CStats::IncrementStat (cdecl)
    0x821B1E: (0, 0),   # rand, for the stat
    0x71BC40: (0, 0),   # CGlass::WindowRespondsToCollision (cdecl; no glass objects here)
}


def parse_object_data(text):
    """data/object.dat as CObjectData::Initialise (0x5B5360) reads it: CFileLoader::LoadLine
    turns commas into spaces, sscanf takes 13 or more fields, and a row equal to the
    default data (mass 99999, multiplier 1, no damage effect, no or fence-part response)
    uses the default record instead of its own values."""
    rows = {}
    for raw in text.splitlines():
        line = ''.join(' ' if c == ',' or ord(c) < 32 else c for c in raw).strip()
        if not line or line[0] == ';':
            continue
        if line[0] == '*':
            break
        if line[0] == '#':
            continue
        fields = line.split()
        if len(fields) < 13:
            continue
        name = fields[0]
        try:
            numbers = [f32(float(v)) for v in fields[1:8]]
            ints = [int(v) for v in fields[8:13]]
        except ValueError:
            continue
        mass, turn, air, elast, submerged, uproot, mult = numbers
        effect, special, camera, explosion, _fx = ints
        buoyancy = f32(f32(f32(100.0) / submerged) * f32(mass / f32(125.0)))
        info = {'mass': mass, 'turn': turn, 'air': air, 'elast': elast, 'buoy': buoyancy, 'uproot': uproot,
                'mult': mult, 'effect': effect & 0xFF, 'special': special & 0xFF, 'camera': camera & 0xFF,
                'explosion': explosion & 0xFF}
        if mass == f32(99999.0) and mult == 1.0 and effect == 0 and special in (0, 4):
            info = {'mass': f32(99999.0), 'turn': f32(99999.0), 'air': f32(0.99), 'elast': f32(0.1),
                    'buoy': f32(1599.9841), 'uproot': 0.0, 'mult': 1.0, 'effect': 0, 'special': special,
                    'camera': 1 if camera else 0, 'explosion': 0}
        rows.setdefault(name.lower(), info)
    return rows


def info_bytes(info):
    return struct.pack('<7f4B', info['mass'], info['turn'], info['air'], info['elast'], info['buoy'],
                       info['uproot'], info['mult'], info['effect'], info['special'], info['camera'],
                       info['explosion']) + bytes(0x50 - 32)


def info_text(info):
    return (' '.join(f'{bits(info[k]):08x}' for k in ('mass', 'turn', 'air', 'elast', 'buoy', 'uproot', 'mult')) +
            f" {info['effect']} {info['special']} {info['camera']} {info['explosion']}")


def matrix_rows(rotation, position):
    axes = [tuple(f32(v) for v in rotate(rotation, axis)) for axis in ((1, 0, 0), (0, 1, 0), (0, 0, 1))]
    return axes + [tuple(f32(v) for v in position)]


def load_world(content):
    paths = ContentPaths(content)
    models, main_ipls, inputs = definitions(paths, ['maps/default.dat', 'maps/gta.dat'])
    stream_path = paths.resolve('maps/streaming.json')
    stream = json.loads(stream_path.read_text(encoding='utf-8'))
    streamed = [name for name in stream['resources'] if name.lower().endswith('.ipl')]
    rows, lod_targets, ipl_inputs = placements(paths, main_ipls, streamed)
    object_path = paths.resolve('data/object.dat')
    infos = parse_object_data(object_path.read_text(encoding='cp1252'))
    cols = {entry['name'].lower(): entry for entry in load_models(paths.resolve('collision'), None)}
    entities = []
    for row in rows:
        definition = models.get(row['model_id'])
        if row['key'] in lod_targets or not definition:
            continue
        col = cols.get(definition['name'].lower())
        if not col:
            continue
        m = col['model']
        if not (m['triangles'] or m['boxes'] or m['spheres']):
            continue
        matrix = matrix_rows(ipl_game_rotation(row['ipl_rotation'], row['flags']), row['position'])
        info = infos.get(definition['name'].lower())
        centre = transform(matrix, m['sphereCentre'])
        entities.append({'col': col, 'id': row['model_id'], 'info': info, 'matrix': matrix, 'centre': centre,
                         'uses': bool(m['flags'] & 2)})
    return entities, inputs + [stream_path, object_path] + ipl_inputs


class ObjectsOracle(PedOracle):
    def __init__(self, executable):
        super().__init__(executable)
        flat = lambda access: struct.pack('<HHBBBB', 0xFFFF, 0, 0, access, 0xCF, 0)
        self.uc.mem_write(GDT, bytes(8) + flat(0x9B) + flat(0x93))
        self.uc.reg_write(UC_X86_REG_GDTR, (0, GDT, 24 - 1, 0))
        self.uc.reg_write(UC_X86_REG_SS, 0x10)
        # Loop over CColTrianglePlane::Set: esi triangles, edi planes, ebx count, ebp vertices.
        call = TRIANGLE_PLANE_SET - (PLANE_STUB + 9)
        self.uc.mem_write(PLANE_STUB, b'\x56\x55\x89\xf9\xe8' + struct.pack('<i', call) +
                          b'\x83\xc6\x08\x83\xc7\x0a\x4b\x75\xee\xc3')
        # A model info vtable whose AsAtomicModelInfoPtr (+4) returns null: no glass, no sway.
        self.uc.mem_write(MODEL_VTABLE + 0x40, b'\x31\xc0\xc3')
        self.uc.mem_write(MODEL_VTABLE, struct.pack('<16I', *([MODEL_VTABLE + 0x40] * 16)))
        self.objects = {}
        self.moving = set()
        self.damage = []
        self.colmodels = {}

    def install_physics_hooks(self):
        super().install_physics_hooks()

        def skip(uc, address, size, _):
            pop, value = OBJECT_SKIPS[address]
            sp = uc.reg_read(UC_X86_REG_ESP)
            ret, = struct.unpack('<I', uc.mem_read(sp, 4))
            uc.reg_write(UC_X86_REG_EAX, value)
            uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
            uc.reg_write(UC_X86_REG_EIP, ret)
        for address in OBJECT_SKIPS:
            self.uc.hook_add(UC_HOOK_CODE, skip, begin=address, end=address)

        def damage(uc, address, size, _):
            sp = uc.reg_read(UC_X86_REG_ESP)
            ret, intensity, point, direction, damager, weapon = struct.unpack('<IfIIII', uc.mem_read(sp, 24))
            self.damage.append((self.entity_index(uc.reg_read(UC_X86_REG_ECX)), intensity, self.read(point, '<3f'),
                                self.read(direction, '<3f'), weapon & 0xFF))
            uc.reg_write(UC_X86_REG_ESP, sp + 4 + 0x14)
            uc.reg_write(UC_X86_REG_EIP, ret)
        self.uc.hook_add(UC_HOOK_CODE, damage, begin=OBJECT_DAMAGE, end=OBJECT_DAMAGE)

        def moving(uc, address, size, _):
            self.moving.add(uc.reg_read(UC_X86_REG_ECX))
            sp = uc.reg_read(UC_X86_REG_ESP)
            uc.reg_write(UC_X86_REG_ESP, sp + 4)
            uc.reg_write(UC_X86_REG_EIP, struct.unpack('<I', uc.mem_read(sp, 4))[0])
        self.uc.hook_add(UC_HOOK_CODE, moving, begin=ADD_TO_MOVING_LIST, end=ADD_TO_MOVING_LIST)

    def run_stub(self, address, registers):
        self.uc.mem_write(STACK, struct.pack('<I', RETURN))
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        for register, value in registers.items():
            self.uc.reg_write(register, value)
        self.uc.emu_start(address, RETURN, count=100_000_000)

    def build_model(self, m):
        """collision_models_oracle.build with the planes set in one emulator run."""
        spheres = b''.join(struct.pack('<4f4B', *s['centre'], s['radius'], *s['surface']) for s in m['spheres'])
        boxes = b''.join(struct.pack('<6f4B', *b['min'], *b['max'], *b['surface']) for b in m['boxes'])
        vertices = b''.join(struct.pack('<3h', *v) for v in m['vertices'])
        groups = m.get('groups', [])
        faces = b''.join(struct.pack('<3H2B', *t) for t in m['triangles'])
        sp = self.alloc(spheres) if spheres else 0
        bp = self.alloc(boxes) if boxes else 0
        vp = self.alloc(vertices) if vertices else 0
        tp = planes = 0
        if faces:
            prefix = b''.join(struct.pack('<6f2H', *g['min'], *g['max'], g['first'], g['last']) for g in groups)
            if groups:
                prefix += struct.pack('<I', len(groups))
            block = self.alloc(prefix + faces)
            tp = block + len(prefix)
            planes = self.alloc(bytes(10 * len(m['triangles'])))
            self.run_stub(PLANE_STUB, {UC_X86_REG_ESI: tp, UC_X86_REG_EDI: planes,
                                       UC_X86_REG_EBX: len(m['triangles']), UC_X86_REG_EBP: vp})
        data = struct.pack('<3hBB6I', len(m['spheres']), len(m['boxes']), len(m['triangles']), 0,
                           2 if groups else 0, sp, bp, 0, vp, tp, planes) + bytes(16)
        cd = self.alloc(data)
        colmodel = struct.pack('<6f4f', *m['boxMin'], *m['boxMax'], *m['sphereCentre'], m['sphereRadius'])
        colmodel += bytes(4) + struct.pack('<I', cd) + bytes(16)
        return self.alloc(colmodel)

    def scene_model(self, entity, info_slot):
        """The model info of an entity: one per collision model and object data row."""
        key = (entity['col']['file'], entity['col']['name'], info_slot)
        if key not in self.colmodels:
            ckey = (entity['col']['file'], entity['col']['name'])
            colmodel = next((v[1] for k, v in self.colmodels.items() if k[:2] == ckey), None)
            if colmodel is None:
                colmodel = self.build_model(entity['col']['model'])
            model_id = MODEL_BASE + len(self.colmodels)
            info = self.alloc(struct.pack('<I12xhxxI40x', MODEL_VTABLE, info_slot, colmodel))
            self.write(base.MODEL_INFO_PTRS + 4 * model_id, '<I', info)
            self.colmodels[key] = (model_id, colmodel)
        return self.colmodels[key][0]

    def clear_scene(self):
        self.clear_sectors()
        self.uc.mem_write(REPEAT_SECTORS, bytes(256 * 12))
        self.buildings = []
        self.objects = {}
        self.moving = set()
        self.damage = []
        self.colmodels = {}

    def add_entity(self, entity, info_slot):
        model_id = self.scene_model(entity, info_slot if entity['info'] else -1)
        model = entity['col']['model']
        matrix = entity['matrix']
        mat = self.alloc(collision_models_oracle.matrix_bytes(matrix))
        if entity['info'] is None:
            address = self.alloc(bytes(0x38))
            self.write(address + 0x14, '<I', mat)
            self.write(address + 0x1C, '<I', 1 if entity['uses'] else 0)
            self.write(address + 0x22, '<h', model_id)
            self.uc.mem_write(address + 0x36, b'\x01')
            for x, y in base.building_sectors(matrix, model):
                head_address = base.SECTORS + (y * 120 + x) * 8
                head, = self.read(head_address, '<I')
                self.write(head_address, '<I', self.alloc(struct.pack('<2I', address, head)))
        else:
            address = self.alloc(bytes(OBJECT_SIZE))
            self.write(address, '<I', OBJECT_VTABLE)
            self.write(address + 0x14, '<I', mat)
            # CPhysical::CPhysical and CObject::Init: uses collision, static.
            self.write(address + 0x1C, '<I', (1 if entity['uses'] else 0) | 4)
            self.write(address + 0x22, '<h', model_id)
            self.uc.mem_write(address + 0x36, bytes([4 | (4 << 3)]))
            self.write(address + 0x40, '<I', 2)
            self.write(address + 0x8C, '<4f', 1.0, 1.0, 1.0, f32(0.1))
            self.write(address + 0x140, '<I', 0x40000)
            self.write(address + 0x158, '<f', -1001.0)
            self.write(address + 0x160, '<I', OBJECT_INFOS)
            self.call(SET_OBJECT_DATA, model_id, address)
            # CPhysical::Add (0x544A30): repeat sectors over the unclamped bound rectangle.
            left, right, bottom, top = 1000000.0, -1000000.0, 1000000.0, -1000000.0
            lo, hi = list(model['boxMin']), list(model['boxMax'])
            for _ in range(2):
                for corner in (lo, hi):
                    p = transform(matrix, corner)
                    left, right = min(left, p[0]), max(right, p[0])
                    bottom, top = min(bottom, p[1]), max(top, p[1])
                lo[0], hi[0] = hi[0], lo[0]
            for y in range(base.sector(bottom), base.sector(top) + 1):
                for x in range(base.sector(left), base.sector(right) + 1):
                    head_address = REPEAT_SECTORS + ((y & 15) * 16 + (x & 15)) * 12 + 8
                    head, = self.read(head_address, '<I')
                    node = self.alloc(struct.pack('<3I', address, head, 0))
                    if head:
                        self.write(head + 8, '<I', node)
                    self.write(head_address, '<I', node)
            self.objects[address] = len(self.buildings)
        self.buildings.append(address)
        return address, model_id

    def entity_index(self, pointer):
        if pointer and pointer == getattr(self, 'ped', None):
            return -2
        return super().entity_index(pointer)

    def ped_state(self, ped):
        rotation, aiming = self.read(ped + 0x558, '<2f')
        standing = self.entity_index(self.read(ped + 0x568, '<I')[0])
        offset = self.read(ped + 0x56C, '<3f')
        return (self.state(ped) + f' {standing} ' + ' '.join(f'{bits(v):08x}' for v in offset + (rotation, aiming)))

    def object_state(self, address):
        eflags, = self.read(address + 0x1C, '<I')
        pflags, = self.read(address + 0x40, '<I')
        oflags, = self.read(address + 0x140, '<I')
        status = self.read(address + 0x36, '<B')[0] >> 3
        floats = self.read(address + 0x44, '<12f') + self.read(address + 0x8C, '<2f') + \
            (self.read(address + 0x98, '<f')[0], self.read(address + 0x9C, '<f')[0]) + self.read(address + 0xA4, '<3f')
        ctime, = self.read(address + 0x3C, '<I')
        ncollided, = self.read(address + 0xB9, '<B')
        collided = [self.entity_index(p) for p in self.read(address + 0xBC, '<6I')]
        damage, = self.read(address + 0xD8, '<f')
        dentity = self.entity_index(self.read(address + 0xDC, '<I')[0])
        piece, = self.read(address + 0xF8, '<H')
        record = self.read(address + 0xE0, '<6f')
        door, = self.read(address + 0x158, '<f')
        effect, = self.read(address + 0x144, '<B')
        hexes = lambda values: ' '.join(f'{bits(v):08x}' for v in values)
        return ' '.join([f'{eflags:08x} {pflags:08x} {oflags:08x} {status} {effect}', hexes(floats), str(ctime),
                         str(ncollided), ' '.join(map(str, collided)), hexes((damage,)), str(dentity), str(piece),
                         hexes(record + (door,)), str(int(address in self.moving))])

    def objects_frame(self, ped, time_step, time_ms, root, rotation, task_flags, frame_number):
        """PedOracle.frame with CWorld::Process's second ProcessControl for postponed peds."""
        self.write(base.TIME_STEP, '<f', time_step)
        self.write(base.TIME_MS, '<I', time_ms)
        self.write(base.FRAME_COUNTER, '<I', frame_number)
        self.uc.mem_write(base.SLOW_MOTION, b'\0')
        self.write(ped + 0x558, '<f', rotation)
        self.root_shift = root
        self.task_flags = task_flags
        self.call(base.PED_PROCESS_CONTROL, ecx=ped)
        if self.read(ped + 0x1C, '<I')[0] & 0x40:
            self.uc.mem_write(FORCE_PROCESS_CONTROL, b'\1')
            self.call(base.PED_PROCESS_CONTROL, ecx=ped)
            self.uc.mem_write(FORCE_PROCESS_CONTROL, b'\0')
        self.trace(ped, 'control')
        self.uc.mem_write(base.NO_MORE_TORQUE, b'\0')
        if not self.safe(ped):
            self.call(base.PROCESS_COLLISION, ecx=ped)
            self.trace(ped, 'collision')
        self.uc.mem_write(base.NO_MORE_TORQUE, b'\1')
        for _ in range(4):
            if not self.safe(ped):
                self.call(base.PROCESS_COLLISION, ecx=ped)
                self.trace(ped, 'collision')
        if not self.safe(ped):
            self.set_stuck(ped)
            self.call(base.PROCESS_COLLISION, ecx=ped)
            self.trace(ped, 'stuck collision')
            if not self.safe(ped):
                self.set_stuck(ped)
        self.uc.mem_write(base.SECOND_SHIFT, b'\0')
        if not self.safe(ped):
            self.call(base.PROCESS_SHIFT, ecx=ped)
            self.trace(ped, 'shift')
            if not self.safe(ped):
                self.set_stuck(ped)
        self.uc.mem_write(base.SECOND_SHIFT, b'\1')
        if not self.safe(ped):
            self.call(base.PROCESS_SHIFT, ecx=ped)
            self.trace(ped, 'second shift')
            if not self.safe(ped):
                self.set_stuck(ped)
                if (self.read(ped + 0x36, '<B')[0] & 0xF8) == 0:
                    self.uc.mem_write(STACK, struct.pack('<I', RETURN))
                    self.uc.reg_write(UC_X86_REG_ESP, STACK + 4)
                    self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
                    self.uc.reg_write(UC_X86_REG_ESI, ped)
                    self.uc.emu_start(base.WORLD_STUCK_DAMP[0], base.WORLD_STUCK_DAMP[1], count=1_000_000)


GROVE = (2495.0, -1687.0)


def category(info):
    if info['special'] in (6, 7):
        return 'door'
    if not info['mass'] < 99998.0:
        return 'fixed'
    if info['uproot'] > 0.0:
        return 'uproot'
    return 'movable'


def prepare(args):
    entities, inputs = load_world(args.content)
    grid = {}
    for index, entity in enumerate(entities):
        cell = (int(entity['centre'][0] // 50), int(entity['centre'][1] // 50))
        grid.setdefault(cell, []).append(index)
    objects = [i for i, e in enumerate(entities) if e['info'] and e['uses']
               and e['col']['model']['sphereRadius'] < 12]
    by_kind = {}
    for i in objects:
        by_kind.setdefault(category(entities[i]['info']), []).append(i)
    def low_and_wide(i):
        m = entities[i]['col']['model']
        return (min(m['boxMax'][0] - m['boxMin'][0], m['boxMax'][1] - m['boxMin'][1]) >= 0.8 and
                m['boxMax'][2] - m['boxMin'][2] < 2.5)
    platforms = [i for i in objects if low_and_wide(i)]
    grove = [i for i in objects if math.hypot(entities[i]['centre'][0] - GROVE[0],
                                              entities[i]['centre'][1] - GROVE[1]) < 120]
    oracle = ObjectsOracle(args.exe)
    oracle.load_surfaces(args.content / 'data')
    oracle.install_physics_hooks()
    oracle.ped_col_model()
    rng = random.Random(0x4F424A53)
    mark = oracle.top
    frames = standing_on = changed_frames = damage_calls = moving_frames = 0
    uprooted = 0
    kinds_used = {}
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        for scene in range(args.scenes):
            oracle.top = mark
            oracle.clear_scene()
            pick = scene % 8
            on_top = scene % 3 == 1
            if on_top and platforms:
                target = rng.choice(platforms)
            elif pick in (0, 1) and grove:
                target = rng.choice(grove)
            elif pick == 2 and by_kind.get('movable'):
                target = rng.choice(by_kind['movable'])
            elif pick == 3 and by_kind.get('door'):
                target = rng.choice(by_kind['door'])
            elif pick in (4, 5) and by_kind.get('uproot'):
                target = rng.choice(by_kind['uproot'])
            else:
                target = rng.choice(by_kind.get('fixed') or objects)
            centre = entities[target]['centre']
            kinds_used[category(entities[target]['info'])] = kinds_used.get(category(entities[target]['info']), 0) + 1
            cx, cy = int(centre[0] // 50), int(centre[1] // 50)
            chosen = []
            for gx in range(cx - 2, cx + 3):
                for gy in range(cy - 2, cy + 3):
                    for i in grid.get((gx, gy), []):
                        e = entities[i]
                        d = math.hypot(e['centre'][0] - centre[0], e['centre'][1] - centre[1])
                        if d - e['col']['model']['sphereRadius'] < args.radius:
                            chosen.append(i)
            chosen.sort()
            if len(chosen) > args.max_entities:
                near = sorted(chosen, key=lambda i: math.hypot(entities[i]['centre'][0] - centre[0],
                                                               entities[i]['centre'][1] - centre[1]))
                chosen = sorted(near[:args.max_entities])
            slots = {}
            lines = []
            for i in chosen:
                e = entities[i]
                slot = -1
                if e['info']:
                    key = info_text(e['info'])
                    if key not in slots:
                        slots[key] = len(slots)
                        oracle.uc.mem_write(OBJECT_INFOS + 0x50 * slots[key], info_bytes(e['info']))
                    slot = slots[key]
                address, model_id = oracle.add_entity(e, slot)
                if i == target:
                    target_address = address
                m =' '.join(f'{bits(v):08x}' for row in e['matrix'] for v in row)
                if e['info']:
                    lines.append(f"object {e['col']['file']} {e['col']['name']} {model_id} {int(e['uses'])} {m} "
                                 f"info {info_text(e['info'])} state {oracle.object_state(address)}")
                else:
                    lines.append(f"building {e['col']['file']} {e['col']['name']} {int(e['uses'])} {m}")
            target_entity = entities[target]
            tm = target_entity['col']['model']
            top = max(transform(target_entity['matrix'], (x, y, tm['boxMax'][2]))[2]
                      for x in (tm['boxMin'][0], tm['boxMax'][0]) for y in (tm['boxMin'][1], tm['boxMax'][1]))
            # Settling scenes: the target object still moves a little (static or not), as an
            # object knocked earlier would; this reaches the speed tests of
            # SpecialEntityPreCollisionStuff and the uproot limit of ApplyCollision.
            dyn = []
            if scene % 10 in (7, 8):
                still = int(rng.random() < 0.5)
                move = tuple(f32(rng.uniform(-0.006, 0.006)) for _ in range(3))
                turn_speed = tuple(f32(rng.uniform(-0.004, 0.004)) for _ in range(3))
                flags, = oracle.read(target_address + 0x1C, '<I')
                oracle.write(target_address + 0x1C, '<I', (flags & ~4) | (4 * still))
                oracle.write(target_address + 0x44, '<3f', *move)
                oracle.write(target_address + 0x50, '<3f', *turn_speed)
                dyn.append(f"dyn {oracle.objects[target_address]} {still} " +
                           ' '.join(f'{bits(v):08x}' for v in move + turn_speed))
            # Under-object scenes: the line above the head meets the object's underside.
            under = scene % 10 == 9 and not on_top
            bottom = min(transform(target_entity['matrix'], (x, y, tm['boxMin'][2]))[2]
                         for x in (tm['boxMin'][0], tm['boxMax'][0]) for y in (tm['boxMin'][1], tm['boxMax'][1]))
            if under:
                start = (f32(centre[0] + rng.uniform(-0.5, 0.5)), f32(centre[1] + rng.uniform(-0.5, 0.5)),
                         f32(bottom + rng.uniform(0.9, 1.3)))
            elif on_top:
                start = (f32(centre[0] + rng.uniform(-0.3, 0.3)), f32(centre[1] + rng.uniform(-0.3, 0.3)),
                         f32(top + (rng.uniform(12.0, 20.0) if scene % 6 == 4 else rng.uniform(1.05, 2.0))))
            else:
                angle = rng.uniform(-math.pi, math.pi)
                distance = rng.uniform(0.8, 3.5) + tm['sphereRadius'] * 0.5
                start = (f32(centre[0] + distance * math.cos(angle)), f32(centre[1] + distance * math.sin(angle)),
                         f32(top + rng.uniform(0.6, 2.0)))
            heading = f32(math.atan2(-(centre[0] - start[0]), centre[1] - start[1]) + rng.uniform(-0.4, 0.4))
            ped_type = rng.choice([0, 0, 0, 7])
            ped = oracle.create_ped(ped_type, start, heading)
            if ped_type not in (0, 1):
                oracle.write(ped + 0x534, '<i', rng.choice([0, 1, 4, 4]))
            move_state, = oracle.read(ped + 0x534, '<i')
            initial = {a: oracle.object_state(a) for a in oracle.objects}
            statics = [a for a in oracle.objects if oracle.read(a + 0x1C, '<I')[0] & 4]
            out.write(f'scene {scene} {len(lines)} {ped_type} {move_state}\n')
            for line in lines + dyn:
                out.write(line + '\n')
            out.write('ped ' + oracle.ped_state(ped) + '\n')
            base_step = rng.choice([1.0, 1.0, 1.0, 0.5, 1.6666666, 2.5])
            time_ms = rng.randrange(0, 1 << 30)
            speed = 0.0
            turn = 0.0
            for frame in range(args.frames):
                if frame % 30 == 0:
                    speed = rng.choice([0.0, 0.035, 0.09, 0.09, 0.14, 0.25, 0.4]) if frame else rng.choice([0.09, 0.14, 0.4])
                    turn = rng.uniform(-0.05, 0.05)
                time_step = f32(base_step * (rng.uniform(0.8, 1.2) if frame % 7 == 3 else 1.0))
                heading = f32(heading + turn * time_step)
                if heading > math.pi:
                    heading = f32(heading - 2 * math.pi)
                elif heading < -math.pi:
                    heading = f32(heading + 2 * math.pi)
                distance = f32(speed * time_step)
                root = (f32(-math.sin(heading) * distance), f32(math.cos(heading) * distance))
                task_flags = (int((scene % 6 == 4 and frame % 3 != 0) or under), 0)
                time_ms = (time_ms + int(time_step * 20)) & 0xFFFFFFFF
                oracle.damage = []
                oracle.tracing = args.trace == f'{scene}:{frame}'
                oracle.objects_frame(ped, time_step, time_ms, root, heading, task_flags, frame)
                state = oracle.ped_state(ped)
                changed = []
                for address, index in oracle.objects.items():
                    now = oracle.object_state(address)
                    if now != initial[address]:
                        changed.append(f'{index} {now}')
                events = [f'{e} {bits(i):08x} ' + ' '.join(f'{bits(v):08x}' for v in p + d) + f' {w}'
                          for e, i, p, d, w in oracle.damage]
                frames += 1
                uprooted_now = sum(1 for a in statics if not oracle.read(a + 0x1C, '<I')[0] & 4)
                standing_on += oracle.read(ped + 0x568, '<I')[0] != 0
                changed_frames += bool(changed)
                if frame == args.frames - 1:
                    uprooted += uprooted_now
                moving_frames += any(not oracle.read(a + 0x1C, '<I')[0] & 4 for a in oracle.objects)
                damage_calls += len(events)
                out.write(f'step {bits(time_step):08x} {time_ms} {bits(root[0]):08x} {bits(root[1]):08x} '
                          f'{bits(heading):08x} {task_flags[0]} {task_flags[1]} = {state} ; {len(changed)} ' +
                          ' '.join(f'| {c}' for c in changed) + f' ; {len(events)} ' +
                          ' '.join(f'| {e}' for e in events) + '\n')
    identity = {'frames_with_uprooted_objects': moving_frames, 'uprooted_objects': uprooted,'executable_sha256': base.EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'scenes': args.scenes,
                'frames': frames, 'frames_standing_on_objects': standing_on,
                'frames_with_changed_objects': changed_frames, 'object_damage_calls': damage_calls,
                'target_kinds': kinds_used,
                'inputs_sha256': {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in inputs[:4]},
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original CPed::ProcessControl, ProcessCollision, ProcessShift, '
                          'CObjectData::SetObjectData and every routine they reach, with audio, references, events, '
                          'anim queries, tasks, buoyancy, foot steps, ObjectDamage, AddToMovingList and stats skipped'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{args.scenes} scenes, {frames} frames, {standing_on} standing on objects, '
          f'{changed_frames} with changed objects, {uprooted} uprooted, {moving_frames} with uprooted objects, {damage_calls} ObjectDamage calls, targets {kinds_used}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--scenes', type=int, default=80)
    parser.add_argument('--frames', type=int, default=150)
    parser.add_argument('--radius', type=float, default=20.0)
    parser.add_argument('--max-entities', type=int, default=160)
    parser.add_argument('--trace', default='', help='scene:frame whose stages are printed')
    prepare(parser.parse_args())
