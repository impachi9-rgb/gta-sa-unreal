"""Run the CWorld line, vertical-line and sphere queries of the player's gta_sa.exe 1.0 US
in Unicorn over the player's own map, plus CCollision::TestLineSphere/TestLineOfSight.

Usage: prepare_world_lines_oracle.py <exe> <content> <fixture>
The world: every non-LOD IPL placement of maps/gta.dat, maps/default.dat and the streamed
IPLs whose model has a COL2/COL3 record. Models named in data/object.dat become
CDummyObjects (some CObjects instead), the rest CBuildings. Sector lists are filled by the
original CEntity::Add / CPhysical::Add; surfinfo.dat is read by the original loader.
Only generated fixture lines are written; no executable bytes or game data.
Needs unicorn and capstone; the portable C++ build does not depend on either package.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import struct

from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import (UC_X86_REG_EAX, UC_X86_REG_EBP, UC_X86_REG_EBX, UC_X86_REG_ECX,
                              UC_X86_REG_EDI, UC_X86_REG_EIP, UC_X86_REG_ESI, UC_X86_REG_ESP,
                              UC_X86_REG_FPCW, UC_X86_REG_GDTR, UC_X86_REG_SS)

from exe_disasm import Image
import prepare_collision_oracle as collision
import surfaces_handling_oracle as surfaces_oracle
from world_coordinates import ipl_game_rotation, rotate
from world_ipl import ContentPaths, definitions, placements

EXE_HASH = collision.EXE_HASH
RETURN = 0x3000000
FSTP_OUT = RETURN + 0x40
PLANE_STUB = RETURN + 0x100
ATOMIC_STUB = RETURN + 0x200
ATOMIC_VTABLE = RETURN + 0x300
OBJECT_VTABLE = RETURN + 0x400
GDT = RETURN + 0x500
STACK = 0x20F0000
HEAP = 0x5000000
HEAP_SIZE = 0x18000000

CALCULATE_TRIANGLE_PLANES = 0x416330
TRIANGLE_PLANE_SET = 0x411660
GET_BOUND_RECT = 0x534120
ENTITY_ADD_RECT = 0x5347D0
PHYSICAL_ADD = 0x544A30
TEST_LINE_SPHERE = 0x417470
TEST_LINE_OF_SIGHT = 0x417730
TEST_LINE_TRIANGLE = 0x413AC0
WORLD_PROCESS_LINE_OF_SIGHT = 0x56BA00
WORLD_GET_IS_LINE_OF_SIGHT_CLEAR = 0x56A490
GET_IS_LINE_OF_SIGHT_SECTOR_CLEAR = 0x568AD0
WORLD_PROCESS_VERTICAL_LINE = 0x5674E0
WORLD_FILL_GLOBE = 0x567620
FIND_GROUND_Z_FOR_COORD = 0x569660
FIND_GROUND_Z_FOR_3D_COORD = 0x5696C0
FIND_ROOF_Z_FOR_3D_COORD = 0x569750
TEST_SPHERE_AGAINST_WORLD = 0x569E20
IS_SEE_THROUGH = 0x55E6B0
IS_SHOOT_THROUGH = 0x55E6D0

SURFACE_INFOS = 0xB79538
SURFACE_BYTES = 0x90 + 179 * 12
MODEL_INFO_PTRS = 0xA9B0C8
SECTORS = 0xB7D0B8
REPEAT_SECTORS = 0xB992B8
GLOBE_POINTS = 0xB9B250
GLOBE_COUNT = 0xB7CD7C
SCAN_CODE = 0xB7CD78
WEAPON_SPREAD = 0xB7CD64
IGNORE_ENTITY = 0xB7CD68
INCLUDE_DEAD_PEDS = 0xB7CD6F
INCLUDE_CAR_TYRES = 0xB7CD70
INCLUDE_BIKERS = 0xB7CD71
CUR_CAM_COL_VARS = 0x8CCB80
POOLS = {0xB74484: (8, 600000), 0xB74488: (12, 300000), 0xB7448C: (0x14, 200000)}
TYPE = {'B': 1, 'O': 4, 'D': 5}
ENTITY_SIZE = 0x180


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


def hexes(values):
    return ' '.join(f'{bits(v):08x}' for v in values)


class Emulator:
    def __init__(self, executable):
        if hashlib.sha256(executable.read_bytes()).hexdigest() != EXE_HASH:
            raise ValueError('Executable bytes differ from the reviewed 1.0 US image')
        image = Image(executable)
        self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        # fs:[0] (SEH frames) reads and writes page zero.
        self.uc.mem_map(0, 0x1000)
        self.uc.mem_map(0x400000, 0x1200000)
        self.uc.mem_map(0x2000000, 0x100000)
        self.uc.mem_map(RETURN, 0x100000)
        self.uc.mem_map(HEAP, HEAP_SIZE)
        for va, size, raw in image.sections:
            self.uc.mem_write(va, image.data[raw:raw + size])
        # The Hoodlum section's single-step checks run push ss / pop ss / pushfd: give SS a
        # flat ring-0 data descriptor so pop ss loads it (TF reads 0, the untraced path).
        flat = lambda access: struct.pack('<HHBBBB', 0xFFFF, 0, 0, access, 0xCF, 0)
        self.uc.mem_write(GDT, bytes(8) + flat(0x9B) + flat(0x93))
        self.uc.reg_write(UC_X86_REG_GDTR, (0, GDT, 24 - 1, 0))
        self.uc.reg_write(UC_X86_REG_SS, 0x10)
        self.top = HEAP
        # fstp dword [FSTP_OUT], run after a call that returns a float.
        self.uc.mem_write(RETURN, b'\xd9\x1d' + struct.pack('<I', FSTP_OUT))
        # Loop over CColTrianglePlane::Set: esi triangles, edi planes, ebx count, ebp vertices.
        call = TRIANGLE_PLANE_SET - (PLANE_STUB + 9)
        self.uc.mem_write(PLANE_STUB, b'\x56\x55\x89\xf9\xe8' + struct.pack('<i', call) +
                          b'\x83\xc6\x08\x83\xc7\x0a\x4b\x75\xee\xc3')
        # CBaseModelInfo::AsAtomicModelInfoPtr of an atomic model: mov eax, ecx; ret.
        self.uc.mem_write(ATOMIC_STUB, b'\x89\xc8\xc3')
        self.uc.mem_write(ATOMIC_VTABLE, struct.pack('<16I', *([ATOMIC_STUB] * 16)))
        # CPhysical::Add calls GetBoundRect through the vtable (slot 0x24).
        self.uc.mem_write(OBJECT_VTABLE + 0x24, struct.pack('<I', GET_BOUND_RECT))

        # The plane LRU cache is replaced: every model's planes are set before use.
        def skip(uc, address, size, _):
            sp = uc.reg_read(UC_X86_REG_ESP)
            uc.reg_write(UC_X86_REG_ESP, sp + 4)
            uc.reg_write(UC_X86_REG_EIP, struct.unpack('<I', uc.mem_read(sp, 4))[0])
        self.uc.hook_add(UC_HOOK_CODE, skip, begin=CALCULATE_TRIANGLE_PLANES, end=CALCULATE_TRIANGLE_PLANES)
        # 0x9659A8: the CMatrix static of CCollision::TestLineOfSight (0x417730).
        for guard, mask in ((0x9659F8, 1), (0x965A28, 1), (0x9689D0, 0x1F), (0x9659A8, 1)):
            value, = self.read(guard, '<I')
            self.write(guard, '<I', value | mask)
        # Node pools for CPtrNodeSingleLink, CPtrNodeDoubleLink and CEntryInfoNode.
        for address, (size, count) in POOLS.items():
            objects = self.alloc(bytes(size * count))
            flags = self.alloc(b'\x80' * count)
            self.write(address, '<I', self.alloc(struct.pack('<IIiiBB2x', objects, flags, count, -1, 1, 0)))
        for address in (INCLUDE_DEAD_PEDS, INCLUDE_CAR_TYRES, INCLUDE_BIKERS):
            self.write(address, '<B', 0)
        self.write(SCAN_CODE, '<H', 1)

    def alloc(self, data):
        address = self.top
        self.uc.mem_write(address, bytes(data))
        self.top += (len(data) + 15) & ~15
        if self.top >= HEAP + HEAP_SIZE:
            raise RuntimeError('Oracle heap exhausted')
        return address

    def read(self, address, fmt):
        return struct.unpack(fmt, self.uc.mem_read(address, struct.calcsize(fmt)))

    def write(self, address, fmt, *values):
        self.uc.mem_write(address, struct.pack(fmt, *values))

    def run(self, address, args=(), ecx=None, registers=None, count=400_000_000):
        self.uc.mem_write(STACK, struct.pack('<' + 'I' * (len(args) + 1), RETURN, *args))
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        # x87 single precision, all exceptions masked, as RenderWare sets it.
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        if ecx is not None:
            self.uc.reg_write(UC_X86_REG_ECX, ecx)
        for register, value in (registers or {}).items():
            self.uc.reg_write(register, value)
        self.uc.emu_start(address, RETURN, count=count)
        if self.uc.reg_read(UC_X86_REG_EIP) != RETURN:
            raise RuntimeError(f'{address:x} did not return')
        return self.uc.reg_read(UC_X86_REG_EAX)

    def call(self, address, *args, ecx=None):
        return self.run(address, args, ecx)

    def floating(self, address, *args):
        self.run(address, args)
        self.uc.emu_start(RETURN, RETURN + 6)
        return self.read(FSTP_OUT, '<f')[0]

    def model(self, m):
        """CColModel and CCollisionData (face groups before the triangles, flag 2), with planes
        from the original CColTrianglePlane::Set."""
        spheres = b''.join(struct.pack('<4f4B', *s['centre'], s['radius'], *s['surface']) for s in m['spheres'])
        boxes = b''.join(struct.pack('<6f4B', *b['min'], *b['max'], *b['surface']) for b in m['boxes'])
        vertices = b''.join(struct.pack('<3h', *v) for v in m['vertices'])
        groups = m['groups']
        faces = b''.join(struct.pack('<3H2B', *t) for t in m['triangles'])
        sp = self.alloc(spheres) if spheres else 0
        bp = self.alloc(boxes) if boxes else 0
        vp = self.alloc(vertices) if vertices else 0
        tp = planes = 0
        if faces:
            prefix = b''.join(struct.pack('<6f2H', *g['min'], *g['max'], g['first'], g['last']) for g in groups)
            if groups:
                prefix += struct.pack('<I', len(groups))
            tp = self.alloc(prefix + faces) + len(prefix)
            planes = self.alloc(bytes(10 * len(m['triangles'])))
            self.run(PLANE_STUB, registers={UC_X86_REG_ESI: tp, UC_X86_REG_EDI: planes,
                                            UC_X86_REG_EBX: len(m['triangles']), UC_X86_REG_EBP: vp})
        data = struct.pack('<3hBB6I', len(m['spheres']), len(m['boxes']), len(m['triangles']), 0,
                           2 if groups else 0, sp, bp, 0, vp, tp, planes) + bytes(16)
        cd = self.alloc(data)
        colmodel = struct.pack('<6f4f', *m['boxMin'], *m['boxMax'], *m['sphereCentre'], m['sphereRadius'])
        colmodel += bytes(4) + struct.pack('<I', cd) + bytes(16)
        return self.alloc(colmodel)

    def surfaces(self, executable, data):
        """Loads surface.dat, surfinfo.dat and surfaud.dat with the original loaders (in the
        surfaces oracle's emulator) and copies the 179 SurfaceInfo_c records here."""
        loader = surfaces_oracle.Oracle(executable)
        files = [data / name for name in ('surface.dat', 'surfinfo.dat', 'surfaud.dat')]
        for address, path in zip((0x55D0E0, 0x55EB90, 0x55F2B0), files):
            loader.load(address, path.read_text(), 0x3040000)
        self.uc.mem_write(SURFACE_INFOS, bytes(loader.uc.mem_read(0x3040000, SURFACE_BYTES)))
        see = shoot = 0
        for material in range(256):
            see |= (self.call(IS_SEE_THROUGH, material, ecx=SURFACE_INFOS) & 1) << material
            shoot |= (self.call(IS_SHOOT_THROUGH, material, ecx=SURFACE_INFOS) & 1) << material
        return see, shoot, files


def matrix_rows(rotation, position):
    axes = [tuple(f32(v) for v in rotate(rotation, axis)) for axis in ((1, 0, 0), (0, 1, 0), (0, 0, 1))]
    return axes + [tuple(f32(v) for v in position)]


def load_world(content, rng):
    paths = ContentPaths(content)
    models, main_ipls, inputs = definitions(paths, ['maps/default.dat', 'maps/gta.dat'])
    stream_path = paths.resolve('maps/streaming.json')
    stream = json.loads(stream_path.read_text(encoding='utf-8'))
    streamed = [name for name in stream['resources'] if name.lower().endswith('.ipl')]
    rows, lod_targets, ipl_inputs = placements(paths, main_ipls, streamed)
    object_path = paths.resolve('data/object.dat')
    avoid = {}
    for line in object_path.read_text(encoding='cp1252').splitlines():
        columns = line.split(';', 1)[0].replace(',', ' ').split()
        if len(columns) >= 11:
            avoid[columns[0].lower()] = int(columns[10]) if columns[10].isdigit() else 0
    cols = {entry['name'].lower(): entry for entry in collision.load_models(paths.resolve('collision'), None)}
    entities = []
    # Door models (CGarages::IsModelIndexADoor reads the model info, so it is per model).
    doors = {identifier for identifier in sorted(models) if models[identifier]['name'].lower() in avoid
             and rng.random() < 0.05}
    for row in rows:
        definition = models.get(row['model_id'])
        if row['key'] in lod_targets or not definition:
            continue
        col = cols.get(definition['name'].lower())
        if not col:
            continue
        name = definition['name'].lower()
        if name in avoid:
            kind = 'O' if rng.random() < 0.15 else 'D'
        else:
            kind = 'B'
        uses = bool(col['model']['flags'] & 2) and rng.random() > 0.02
        door = row['model_id'] in doors
        camera = 0
        if kind == 'O':
            camera = avoid[name] if rng.random() < 0.5 else rng.randrange(5)
        matrix = matrix_rows(ipl_game_rotation(row['ipl_rotation'], row['flags']), row['position'])
        entities.append({'kind': kind, 'col': col, 'id': row['model_id'], 'uses': uses, 'door': door,
                         'camera': camera, 'matrix': matrix})
    return entities, inputs + [stream_path, object_path] + ipl_inputs


class World:
    def __init__(self, emulator, entities, out):
        self.e = emulator
        self.entities = entities
        self.colmodels = {}
        self.address = {}
        model_info = {}
        for index, entity in enumerate(entities):
            key = (entity['col']['file'], entity['col']['name'])
            if key not in self.colmodels:
                self.colmodels[key] = emulator.model(entity['col']['model'])
            if entity['id'] not in model_info:
                info = emulator.alloc(struct.pack('<I14xHI40x', ATOMIC_VTABLE, 0x3800 if entity['door'] else 0,
                                                  self.colmodels[key]))
                model_info[entity['id']] = info
                emulator.write(MODEL_INFO_PTRS + 4 * entity['id'], '<I', info)
            m = entity['matrix']
            matrix = emulator.alloc(struct.pack('<16f', *m[0], 0, *m[1], 0, *m[2], 0, *m[3], 0) + bytes(0x18))
            info_block = emulator.alloc(bytes(0x1E) + struct.pack('<B', entity['camera']) + bytes(0x21))
            body = bytearray(ENTITY_SIZE)
            struct.pack_into('<I3ffI', body, 0, OBJECT_VTABLE if entity['kind'] == 'O' else 0, *m[3], 0, matrix)
            struct.pack_into('<I', body, 0x1C, 1 if entity['uses'] else 0)
            struct.pack_into('<h', body, 0x22, entity['id'])
            body[0x36] = TYPE[entity['kind']]
            struct.pack_into('<I', body, 0x160, info_block)
            address = emulator.alloc(bytes(body))
            self.address[address] = index
            entity['address'] = address
            out.write(f"e {entity['kind']} {entity['col']['file']} {entity['col']['name']} {int(entity['uses'])} "
                      f"{int(entity['door'])} {entity['camera']} {hexes([v for row in m for v in row])}\n")
        # Insert into the sector lists in the same order with the original code.
        rect = emulator.alloc(bytes(16))
        for entity in entities:
            if entity['kind'] == 'O':
                emulator.call(PHYSICAL_ADD, ecx=entity['address'])
            else:
                emulator.call(GET_BOUND_RECT, rect, ecx=entity['address'])
                emulator.call(ENTITY_ADD_RECT, rect, ecx=entity['address'])
        self.scratch = emulator.top

    def entity_index(self, address):
        return self.address.get(address, -1) if address else -1

    def walk(self, head):
        items = []
        while head:
            item, head = self.e.read(head, '<II')
            items.append(self.entity_index(item))
        return items

    def dump_sectors(self, out):
        for index in range(120 * 120):
            for tag, offset in (('sb', 0), ('sd', 4)):
                items = self.walk(self.e.read(SECTORS + 8 * index + offset, '<I')[0])
                if items:
                    out.write(f"{tag} {index} = {' '.join(map(str, items))}\n")
        for index in range(256):
            for tag, offset in (('rv', 0), ('rp', 4), ('ro', 8)):
                items = self.walk(self.e.read(REPEAT_SECTORS + 12 * index + offset, '<I')[0])
                if items:
                    out.write(f"{tag} {index} = {' '.join(map(str, items))}\n")


def point_text(e, address):
    x, y, z, nx, ny, nz = e.read(address, '<3f4x3f')
    surfaces = e.read(address + 0x20, '<6B')
    return f"{hexes([x, y, z, nx, ny, nz])} {' '.join(map(str, surfaces))}"


def flag_text(flags):
    return ''.join('1' if f else '0' for f in flags)


def random_flags(rng):
    # buildings, vehicles, peds, objects, dummies, seeThrough, cameraIgnore, shootThrough
    flags = [rng.random() < 0.85, rng.random() < 0.3, rng.random() < 0.3, rng.random() < 0.6,
             rng.random() < 0.6, rng.random() < 0.4, rng.random() < 0.4, rng.random() < 0.3]
    return flags


class Queries:
    def __init__(self, world, rng, out, filtered):
        self.w, self.e, self.rng, self.out = world, world.e, rng, out
        self.solid = [entity for entity in world.entities
                      if entity['col']['model']['triangles'] or entity['col']['model']['spheres']
                      or entity['col']['model']['boxes']]

        def filtered_surface(m):
            return (any(filtered >> v['surface'][0] & 1 for v in m['spheres'] + m['boxes']) or
                    any(filtered >> t[3] & 1 for t in m['triangles']))
        # Objects (camera check) and models with see- or shoot-through surfaces are aimed at
        # often, so the filters change results.
        self.special = [entity for entity in self.solid
                        if entity['kind'] == 'O' or filtered_surface(entity['col']['model'])]

    def near(self, margin=2.0, entity=None):
        entity = entity or self.rng.choice(self.solid)
        m = entity['col']['model']
        local = [self.rng.uniform(m['boxMin'][i] - margin, m['boxMax'][i] + margin) for i in range(3)]
        r = entity['matrix']
        return tuple(f32(r[0][i] * local[0] + r[1][i] * local[1] + r[2][i] * local[2] + r[3][i]) for i in range(3))

    def anywhere(self):
        rng = self.rng
        return (f32(rng.uniform(-3100, 3100)), f32(rng.uniform(-3100, 3100)), f32(rng.uniform(-30, 250)))

    def origin(self):
        chance = self.rng.random()
        if chance < 0.08:
            return self.anywhere()
        if chance < 0.4:
            return self.near(entity=self.rng.choice(self.special))
        return self.near()

    def segment(self):
        rng = self.rng
        if rng.random() < 0.35:
            # Through one object or filtered model, between two points around its box.
            entity = rng.choice(self.special)
            return self.near(entity=entity), self.near(entity=entity)
        start = self.origin()
        length = rng.choice((1.5, 6, 25, 80, 250)) * rng.uniform(0.2, 1.0)
        theta, phi = rng.uniform(-math.pi, math.pi), rng.uniform(-1.2, 1.2)
        direction = (math.cos(phi) * math.cos(theta), math.cos(phi) * math.sin(theta), math.sin(phi))
        end = tuple(f32(start[i] + direction[i] * length) for i in range(3))
        if rng.random() < 0.15:
            end = self.near()
            if abs(end[0] - start[0]) + abs(end[1] - start[1]) > 400:
                end = tuple(f32(start[i] + (end[i] - start[i]) * 0.1) for i in range(3))
        return start, end

    def state(self, camera=True):
        """Random pIgnoreEntity and gCurCamColVars, written to the emulator."""
        rng = self.rng
        ignore = rng.choice(self.w.entities)['address'] if rng.random() < 0.2 else 0
        cam = rng.randrange(20) if camera else 0
        self.e.write(IGNORE_ENTITY, '<I', ignore)
        self.e.write(CUR_CAM_COL_VARS, '<B', cam)
        return self.w.entity_index(ignore), cam

    def alloc_vec(self, v):
        return self.e.alloc(struct.pack('<3f', *v))

    def los(self, count):
        e, rng = self.e, self.rng
        for _ in range(count):
            start, end = self.segment()
            flags = random_flags(rng)
            ignore, cam = self.state()
            spread = 0.0 if rng.random() < 0.7 else f32(rng.choice((rng.uniform(0.001, 0.08), -0.01)))
            e.write(WEAPON_SPREAD, '<f', spread)
            o, t = self.alloc_vec(start), self.alloc_vec(end)
            point = e.alloc(bytes(0x2C))
            entity = e.alloc(struct.pack('<I', 0xCDCDCDCD))
            hit = e.call(WORLD_PROCESS_LINE_OF_SIGHT, o, t, point, entity, *map(int, flags)) & 0xFF
            hit_entity = self.w.entity_index(e.read(entity, '<I')[0])
            after = e.read(WEAPON_SPREAD, '<f')[0]
            self.out.write(f'los {flag_text(flags)} {ignore} {cam} {hexes([spread])} {hexes(start + end)} = '
                           f'{hit} {hit_entity} {point_text(e, point)} {hexes([after])}\n')
            e.top = self.w.scratch
        e.write(WEAPON_SPREAD, '<f', 0.0)

    def clear(self, count):
        e, rng = self.e, self.rng
        for _ in range(count):
            start, end = self.segment()
            flags = random_flags(rng)
            ignore, cam = self.state()
            o, t = self.alloc_vec(start), self.alloc_vec(end)
            clear = e.call(WORLD_GET_IS_LINE_OF_SIGHT_CLEAR, o, t, *map(int, flags[:7])) & 0xFF
            self.out.write(f'clear {flag_text(flags[:7])} {ignore} {cam} {hexes(start + end)} = {clear}\n')
            e.top = self.w.scratch

    def clear_walks(self, count):
        """The sectors GetIsLineOfSightClear hands to GetIsLineOfSightSectorClear."""
        e, rng = self.e, self.rng
        visited = []

        def record(uc, address, size, _):
            sp = uc.reg_read(UC_X86_REG_ESP)
            sector, repeat = struct.unpack('<II', uc.mem_read(sp + 4, 8))
            visited.append(f'{(sector - SECTORS) // 8}/{(repeat - REPEAT_SECTORS) // 12}')
            uc.reg_write(UC_X86_REG_EAX, 1)
            uc.reg_write(UC_X86_REG_ESP, sp + 4)
            uc.reg_write(UC_X86_REG_EIP, struct.unpack('<I', uc.mem_read(sp, 4))[0])

        hook = e.uc.hook_add(UC_HOOK_CODE, record, begin=GET_IS_LINE_OF_SIGHT_SECTOR_CLEAR,
                             end=GET_IS_LINE_OF_SIGHT_SECTOR_CLEAR)
        for index in range(count):
            span = (5, 60, 400, 2500)[index % 4]
            origin = (f32(rng.uniform(-3100, 3100)), f32(rng.uniform(-3100, 3100)), f32(rng.uniform(0, 100)))
            if index % 7 == 0:
                target = (origin[0], f32(origin[1] + rng.uniform(-span, span)), origin[2])
            elif index % 7 == 1:
                target = (f32(origin[0] + rng.uniform(-span, span)), origin[1], origin[2])
            else:
                target = (f32(origin[0] + rng.uniform(-span, span)), f32(origin[1] + rng.uniform(-span, span)),
                          f32(rng.uniform(0, 100)))
            visited.clear()
            o, t = self.alloc_vec(origin), self.alloc_vec(target)
            e.call(WORLD_GET_IS_LINE_OF_SIGHT_CLEAR, o, t, 1, 0, 0, 0, 0, 0, 0)
            self.out.write(f"walk {hexes(origin + target)} = {' '.join(visited)}\n")
            e.top = self.w.scratch
        e.uc.hook_del(hook)

    def vertical_line(self):
        rng = self.rng
        start = self.origin()
        start = (start[0], start[1], f32(start[2] + rng.uniform(0, 40)))
        if rng.random() < 0.25:
            distance = f32(start[2] + rng.uniform(1, 150))
        else:
            distance = f32(start[2] - rng.uniform(1, 150))
        return start, distance

    def vertical(self, count):
        e, rng = self.e, self.rng
        for _ in range(count):
            start, distance = self.vertical_line()
            flags = random_flags(rng)
            ignore, _ = self.state(camera=False)
            o = self.alloc_vec(start)
            point = e.alloc(bytes(0x2C))
            entity = e.alloc(struct.pack('<I', 0xCDCDCDCD))
            poly = e.alloc(bytes(0x30))
            use_poly = rng.random() < 0.5
            args = (*map(int, flags[:6]), poly if use_poly else 0)
            hit = e.call(WORLD_PROCESS_VERTICAL_LINE, o, bits(distance), point, entity, *args) & 0xFF
            hit_entity = self.w.entity_index(e.read(entity, '<I')[0])
            # CStoredCollPoly: three vertices, m_bIsActual at 0x24, the lighting at 0x28
            # (0x414D2D stores the triangle's light byte there as a dword).
            poly_values = e.read(poly, '<9fB3xB')
            self.out.write(f'vert {flag_text(flags[:6])} {ignore} {int(use_poly)} {hexes(start + (distance,))} = '
                           f'{hit} {hit_entity} {point_text(e, point)} {hexes(poly_values[:9])} '
                           f'{poly_values[9]} {poly_values[10]}\n')
            e.top = self.w.scratch

    def globe(self, count):
        e, rng = self.e, self.rng
        for _ in range(count):
            start, distance = self.vertical_line()
            flags = random_flags(rng)
            o = self.alloc_vec(start)
            entity = e.alloc(struct.pack('<I', 0xCDCDCDCD))
            # The original's CColPoint is an uninitialised stack slot: start it at zero.
            e.uc.mem_write(STACK - 0x1000, bytes(0x1000))
            e.write(GLOBE_COUNT, '<i', 0x7FFF)
            hit = e.call(WORLD_FILL_GLOBE, o, bits(distance), entity, *map(int, flags[:6]), 0) & 0xFF
            filled, = e.read(GLOBE_COUNT, '<i')
            untouched = e.read(entity, '<I')[0] == 0xCDCDCDCD
            points = ' '.join(point_text(e, GLOBE_POINTS + 0x2C * i) for i in range(filled))
            self.out.write(f'globe {flag_text(flags[:6])} {hexes(start + (distance,))} = {hit} {int(untouched)} '
                           f'{filled} {points}\n'.replace('  ', ' '))
            e.top = self.w.scratch

    def ground(self, count):
        e, rng = self.e, self.rng
        self.e.write(IGNORE_ENTITY, '<I', 0)
        for _ in range(count):
            p = self.origin()
            z = e.floating(FIND_GROUND_Z_FOR_COORD, bits(p[0]), bits(p[1]))
            self.out.write(f'ground {hexes(p[:2])} = {hexes([z])}\n')
            p = self.origin()
            p = (p[0], p[1], f32(p[2] + rng.uniform(-5, 20)))
            found = e.alloc(b'\xcc')
            z = e.floating(FIND_ROOF_Z_FOR_3D_COORD, bits(p[0]), bits(p[1]), bits(p[2]), found)
            self.out.write(f'roof {hexes(p)} = {e.read(found, "<B")[0]} {hexes([z])}\n')
            p = self.origin()
            p = (p[0], p[1], f32(p[2] + rng.uniform(-5, 20)))
            entity = e.alloc(struct.pack('<I', 0xCDCDCDCD))
            z = e.floating(FIND_GROUND_Z_FOR_3D_COORD, *map(bits, p), found, entity)
            self.out.write(f'ground3d {hexes(p)} = {e.read(found, "<B")[0]} '
                           f'{self.w.entity_index(e.read(entity, "<I")[0])} {hexes([z])}\n')
            e.top = self.w.scratch

    def sphere(self, count):
        e, rng = self.e, self.rng
        for _ in range(count):
            centre = self.origin()
            radius = f32(rng.choice((0.3, 1.5, 6, 20)) * rng.uniform(0.2, 1.0))
            flags = random_flags(rng)
            ignore = rng.choice(self.w.entities)['address'] if rng.random() < 0.2 else 0
            cam = rng.randrange(20)
            e.write(CUR_CAM_COL_VARS, '<B', cam)
            args = [*map(bits, centre), bits(radius), ignore, *map(int, flags[:5]), int(flags[6])]
            hit = self.w.entity_index(e.call(TEST_SPHERE_AGAINST_WORLD, *args))
            self.out.write(f'sphere {flag_text(flags[:5] + [flags[6]])} {self.w.entity_index(ignore)} {cam} '
                           f'{hexes(centre + (radius,))} = {hit}\n')
            e.top = self.w.scratch


def primitive_tests(e, models, rng, out):
    """CCollision::TestLineSphere and TestLineOfSight on single models (surface filters on)."""
    mark = e.top
    for index in range(20000):
        start = [f32(rng.uniform(-6, 6)) for _ in range(3)]
        end = list(start) if index % 10 == 0 else [f32(v + rng.uniform(-8, 8)) for v in start]
        sphere = [f32(rng.uniform(-4, 4)) for _ in range(3)] + [f32(rng.uniform(0.05, 4))]
        line = e.alloc(struct.pack('<8f', *start, 0, *end, 0))
        sp = e.alloc(struct.pack('<4f4B', *sphere, 0, 0, 0, 0))
        hit = e.call(TEST_LINE_SPHERE, line, sp) & 0xFF
        out.write(f'tls {hexes(start + end + sphere)} = {hit}\n')
        e.top = mark
    for entry in models:
        colmodel = e.model(entry['model'])
        heap = e.top
        m = entry['model']
        out.write(f"model {entry['file']} {entry['name']}\n")
        for query in range(40):
            right, forward, up = collision.rotation(rng.uniform(-math.pi, math.pi), rng.uniform(-0.3, 0.3))
            position = tuple(f32(rng.uniform(-3000, 3000)) for _ in range(2)) + (f32(rng.uniform(-50, 200)),)
            matrix = (right, forward, up, position)
            lo, hi = m['boxMin'], m['boxMax']

            def world(p):
                return tuple(f32(right[i] * p[0] + forward[i] * p[1] + up[i] * p[2] + position[i]) for i in range(3))
            a = world([rng.uniform(lo[i] - 2, hi[i] + 2) for i in range(3)])
            b = world([rng.uniform(lo[i] - 2, hi[i] + 2) for i in range(3)])
            see, shoot = int(rng.random() < 0.4), int(rng.random() < 0.4)
            line = e.alloc(struct.pack('<8f', *a, 0, *b, 0))
            mat = e.alloc(struct.pack('<16f', *right, 0, *forward, 0, *up, 0, *position, 0) + bytes(8))
            hit = e.call(TEST_LINE_OF_SIGHT, line, mat, colmodel, see, shoot) & 0xFF
            out.write(f'tlos {see}{shoot} {hexes([v for row in matrix for v in row] + list(a + b))} = {hit}\n')
            e.top = heap
        # CCollision::TestLineTriangle in model space, through or beside one triangle.
        *_, vertices, triangles, planes = e.read(e.read(colmodel + 0x2C, '<I')[0], '<3hBB6I')
        for query in range(40 if m['triangles'] else 0):
            index = rng.randrange(len(m['triangles']))
            corners = [m['vertices'][k] for k in m['triangles'][index][:3]]
            centre = [sum(c[i] for c in corners) / 384 for i in range(3)]
            spread = rng.choice((0.05, 0.5, 3))
            a = [f32(centre[i] + rng.uniform(-spread, spread) + (2 if i == 2 else 0)) for i in range(3)]
            b = [f32(centre[i] + rng.uniform(-spread, spread) - (2 if i == 2 else 0)) for i in range(3)]
            if query % 3 == 0:
                a, b = b, a
            line = e.alloc(struct.pack('<8f', *a, 0, *b, 0))
            hit = e.call(TEST_LINE_TRIANGLE, line, vertices, triangles + 8 * index, planes + 10 * index) & 0xFF
            out.write(f'tlt {index} {hexes(a + b)} = {hit}\n')
            e.top = heap


def prepare(args):
    rng = random.Random(0x574C4E53)
    e = Emulator(args.exe)
    see, shoot, surface_files = e.surfaces(args.exe, args.content / 'data')
    entities, inputs = load_world(args.content, rng)
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        out.write(f'surfaces {see:064x} {shoot:064x}\n')
        world = World(e, entities, out)
        world.dump_sectors(out)
        queries = Queries(world, rng, out, see | shoot)
        queries.los(args.los)
        queries.clear(args.clear)
        queries.clear_walks(args.walks)
        queries.vertical(args.vertical)
        queries.globe(args.globe)
        queries.ground(args.ground)
        queries.sphere(args.spheres)
        singles = [m for m in collision.load_models(args.content / 'collision', None)
                   if len(m['model']['triangles']) <= 2500 and
                   (m['model']['triangles'] or m['model']['spheres'] or m['model']['boxes'])]
        rng.shuffle(singles)
        primitive_tests(e, singles[:args.models], rng, out)
    files = inputs + surface_files
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION,
                'entities': len(entities), 'kinds': {k: sum(1 for x in entities if x['kind'] == k) for k in 'BDO'},
                'queries': {'los': args.los, 'clear': args.clear, 'walks': args.walks, 'vertical': args.vertical,
                            'globe': args.globe, 'ground': args.ground, 'spheres': args.spheres},
                'input_sha256': {str(p): hashlib.sha256(p.read_bytes()).hexdigest() for p in files},
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original CWorld queries and every routine they call; '
                          'sector lists filled by the original CEntity::Add/CPhysical::Add; surfinfo.dat read '
                          'by the original loader; triangle planes from the original CColTrianglePlane::Set '
                          'with the CalculateTrianglePlanes LRU cache bypassed'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f"{len(entities)} entities {identity['kinds']}")


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--los', type=int, default=8000)
    parser.add_argument('--clear', type=int, default=6000)
    parser.add_argument('--walks', type=int, default=3000)
    parser.add_argument('--vertical', type=int, default=6000)
    parser.add_argument('--globe', type=int, default=2000)
    parser.add_argument('--ground', type=int, default=2000)
    parser.add_argument('--spheres', type=int, default=4000)
    parser.add_argument('--models', type=int, default=200)
    prepare(parser.parse_args())
