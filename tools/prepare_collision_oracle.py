"""Run the 1.0 US CCollision line routines in Unicorn on the player's own collision files.

Writes a text fixture of inputs and outputs for tests/collision_upstream_comparison.cpp.
Only generated oracle data is written; no executable bytes or game data are stored.
Needs unicorn and capstone; the portable C++ build does not depend on either package.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import struct

import collision_models_oracle
import collision_primitives_oracle
from exe_disasm import Image
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EIP, UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_FPCW

EXE_HASH = '237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059'
PROCESS_LINE_OF_SIGHT = 0x417950
PROCESS_VERTICAL_LINE = 0x417BF0
CALCULATE_TRIANGLE_PLANES = 0x416330
TRIANGLE_PLANE_SET = 0x411660
RETURN = 0x3000000
STACK = 0x20F0000
HEAP = 0x5000000
HEAP_SIZE = 0x2000000


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


class Oracle:
    def __init__(self, executable):
        if hashlib.sha256(executable.read_bytes()).hexdigest() != EXE_HASH:
            raise ValueError('Executable bytes differ from the reviewed 1.0 US image')
        image = Image(executable)
        self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        # fs:[0] (SEH frames in CMatrix::operator*=) reads and writes page zero.
        self.uc.mem_map(0, 0x1000)
        self.uc.mem_map(0x400000, 0x1200000)
        self.uc.mem_map(0x2000000, 0x100000)
        self.uc.mem_map(RETURN, 0x100000)
        self.uc.mem_map(HEAP, HEAP_SIZE)
        for va, size, raw in image.sections:
            self.uc.mem_write(va, image.data[raw:raw + size])
        # The plane LRU cache is replaced: planes are set before each model is used.
        def skip(uc, address, size, _):
            sp = uc.reg_read(UC_X86_REG_ESP)
            uc.reg_write(UC_X86_REG_ESP, sp + 4)
            uc.reg_write(UC_X86_REG_EIP, struct.unpack('<I', uc.mem_read(sp, 4))[0])
        self.uc.hook_add(UC_HOOK_CODE, skip, begin=CALCULATE_TRIANGLE_PLANES, end=CALCULATE_TRIANGLE_PLANES)
        self.top = HEAP
        # Function-static guards: mark the CMatrix statics as constructed so no atexit call runs.
        for guard, mask in ((0x9659F8, 1), (0x965A28, 1), (0x9689D0, 0x1F)):
            value, = self.read(guard, '<I')
            self.uc.mem_write(guard, struct.pack('<I', value | mask))

    def alloc(self, data):
        address = self.top
        self.uc.mem_write(address, bytes(data))
        self.top += (len(data) + 15) & ~15
        if self.top >= HEAP + HEAP_SIZE:
            raise RuntimeError('Oracle heap exhausted')
        return address

    def read(self, address, fmt):
        return struct.unpack(fmt, self.uc.mem_read(address, struct.calcsize(fmt)))

    def call(self, address, *args, ecx=None, count=50_000_000):
        self.uc.mem_write(STACK, struct.pack('<' + 'I' * (len(args) + 1), RETURN, *args))
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        # x87 single precision, all exceptions masked, as RenderWare sets it.
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        if ecx is not None:
            self.uc.reg_write(UC_X86_REG_ECX, ecx)
        self.uc.emu_start(address, RETURN, count=count)
        if self.uc.reg_read(UC_X86_REG_EIP) != RETURN:
            raise RuntimeError(f'{address:x} did not return')
        return self.uc.reg_read(UC_X86_REG_EAX)

    def model(self, entry):
        """Builds CColModel and CCollisionData (with planes from the original Set)."""
        m = entry['model']
        spheres = b''.join(struct.pack('<4f4B', *s['centre'], s['radius'], *s['surface']) for s in m['spheres'])
        boxes = b''.join(struct.pack('<6f4B', *b['min'], *b['max'], *b['surface']) for b in m['boxes'])
        vertices = b''.join(struct.pack('<3h', *v) for v in m['vertices'])
        triangles = b''.join(struct.pack('<3H2B', *t) for t in m['triangles'])
        sp = self.alloc(spheres or b'\0') if spheres else 0
        bp = self.alloc(boxes or b'\0') if boxes else 0
        vp = self.alloc(vertices) if vertices else 0
        tp = self.alloc(triangles) if triangles else 0
        planes = 0
        if m['triangles']:
            planes = self.alloc(b'\0' * (10 * len(m['triangles'])))
            for index in range(len(m['triangles'])):
                self.call(TRIANGLE_PLANE_SET, vp, tp + 8 * index, ecx=planes + 10 * index)
        data = struct.pack('<3hBB6I', len(m['spheres']), len(m['boxes']), len(m['triangles']), 0, 0,
                           sp, bp, 0, vp, tp, planes) + b'\0' * 16
        cd = self.alloc(data)
        colmodel = struct.pack('<6f4f', *m['boxMin'], *m['boxMax'], *m['sphereCentre'], m['sphereRadius'])
        colmodel += b'\0' * 4 + struct.pack('<I', cd) + b'\0' * 16
        return self.alloc(colmodel)

    def line(self, function, colmodel, matrix, start, end, max_touch):
        line = self.alloc(struct.pack('<8f', *start, 0, *end, 0))
        mat = self.alloc(struct.pack('<16f', *matrix[0], 0, *matrix[1], 0, *matrix[2], 0, *matrix[3], 0)
                         + b'\0' * 8)
        point = self.alloc(b'\0' * 0x2C)
        touch = self.alloc(struct.pack('<f', max_touch))
        poly = self.alloc(b'\0' * 0x30)
        if function == 'los':
            hit = self.call(PROCESS_LINE_OF_SIGHT, line, mat, colmodel, point, touch, 0, 0) & 0xFF
        else:
            hit = self.call(PROCESS_VERTICAL_LINE, line, mat, colmodel, point, touch, 0, 0, poly) & 0xFF
        result = self.read(point, '<3f4x3f4x6B')
        touch_value, = self.read(touch, '<f')
        self.top = line  # release the per-query scratch
        return hit, touch_value, result


def load_models(directory, names):
    """Parses COL2/COL3 records with the same layout rules as ColModel.cpp."""
    models = []
    for path in sorted(directory.glob('*.col')):
        if names and path.stem not in names:
            continue
        data = path.read_bytes()
        position = 0
        while len(data) - position >= 8 and data[position:position + 3] == b'COL' and data[position + 3:position + 4] in b'23':
            size = struct.unpack_from('<I', data, position + 4)[0] + 8
            record = data[position:position + size]
            name = record[8:30].split(b'\0')[0].decode('ascii', 'replace')
            h = 32
            box_min = struct.unpack_from('<3f', record, h)
            box_max = struct.unpack_from('<3f', record, h + 12)
            centre = struct.unpack_from('<3f', record, h + 24)
            radius, = struct.unpack_from('<f', record, h + 36)
            ns, nb, nf = struct.unpack_from('<3H', record, h + 40)
            off_s, off_b, _, off_v, off_f = struct.unpack_from('<5I', record, h + 52)
            spheres = [{'centre': struct.unpack_from('<3f', record, off_s + 4 + 20 * i),
                        'radius': struct.unpack_from('<f', record, off_s + 16 + 20 * i)[0],
                        'surface': record[off_s + 20 + 20 * i: off_s + 24 + 20 * i]} for i in range(ns)] if off_s else []
            boxes = [{'min': struct.unpack_from('<3f', record, off_b + 4 + 28 * i),
                      'max': struct.unpack_from('<3f', record, off_b + 16 + 28 * i),
                      'surface': record[off_b + 28 + 28 * i: off_b + 32 + 28 * i]} for i in range(nb)] if off_b else []
            triangles = [struct.unpack_from('<3H2B', record, off_f + 4 + 8 * i) for i in range(nf)] if off_f else []
            count = max((max(t[:3]) + 1 for t in triangles), default=0)
            vertices = [struct.unpack_from('<3h', record, off_v + 4 + 6 * i) for i in range(count)] if off_v else []
            flags, = struct.unpack_from('<I', record, h + 48)
            groups = []
            if off_f and flags & 8:
                group_count, = struct.unpack_from('<I', record, off_f)
                for i in range(group_count):
                    at = off_f - 28 * (group_count - i)
                    groups.append({'min': struct.unpack_from('<3f', record, at),
                                   'max': struct.unpack_from('<3f', record, at + 12),
                                   'first': struct.unpack_from('<H', record, at + 24)[0],
                                   'last': struct.unpack_from('<H', record, at + 26)[0]})
            models.append({'file': path.name, 'name': name,
                           'model': {'boxMin': box_min, 'boxMax': box_max, 'sphereCentre': centre,
                                     'sphereRadius': radius, 'spheres': spheres, 'boxes': boxes,
                                     'vertices': vertices, 'triangles': triangles, 'groups': groups,
                                     'flags': flags}})
            position += size
    return models


def rotation(heading, tilt):
    ch, sh = math.cos(heading), math.sin(heading)
    ct, st = math.cos(tilt), math.sin(tilt)
    right = (f32(ch), f32(sh), 0.0)
    forward = (f32(-sh * ct), f32(ch * ct), f32(st))
    up = (f32(sh * st), f32(-ch * st), f32(ct))
    return right, forward, up


SECTOR_LIST_BASE = 0xB7D0B8
PROCESS_LINE_OF_SIGHT_SECTOR = 0x56B5E0
WORLD_PROCESS_LINE_OF_SIGHT = 0x56BA00


def sector_walks(oracle, out, rng, count):
    """Records the sectors CWorld::ProcessLineOfSight passes to ProcessLineOfSightSector."""
    visited = []

    def record(uc, address, size, _):
        sp = uc.reg_read(UC_X86_REG_ESP)
        sector, = struct.unpack('<I', uc.mem_read(sp + 4, 4))
        visited.append((sector - SECTOR_LIST_BASE) // 8)
        uc.reg_write(UC_X86_REG_EAX, 0)
        uc.reg_write(UC_X86_REG_ESP, sp + 4)
        uc.reg_write(UC_X86_REG_EIP, struct.unpack('<I', uc.mem_read(sp, 4))[0])

    hook = oracle.uc.hook_add(UC_HOOK_CODE, record, begin=PROCESS_LINE_OF_SIGHT_SECTOR,
                              end=PROCESS_LINE_OF_SIGHT_SECTOR)
    mark = oracle.top
    for index in range(count):
        span = (5, 60, 400, 2500)[index % 4]
        origin = tuple(f32(v) for v in (rng.uniform(-3100, 3100), rng.uniform(-3100, 3100), rng.uniform(0, 100)))
        if index % 7 == 0:
            target = (origin[0], f32(origin[1] + rng.uniform(-span, span)), origin[2])
        elif index % 7 == 1:
            target = (f32(origin[0] + rng.uniform(-span, span)), origin[1], origin[2])
        else:
            target = (f32(origin[0] + rng.uniform(-span, span)), f32(origin[1] + rng.uniform(-span, span)),
                      f32(rng.uniform(0, 100)))
        o = oracle.alloc(struct.pack('<3f', *origin))
        tg = oracle.alloc(struct.pack('<3f', *target))
        point = oracle.alloc(b'\0' * 0x2C)
        entity = oracle.alloc(b'\0' * 4)
        visited.clear()
        oracle.call(WORLD_PROCESS_LINE_OF_SIGHT, o, tg, point, entity, 1, 0, 0, 0, 0, 0, 0, 0)
        oracle.top = mark
        out.write('sectors ' + ' '.join(f'{bits(v):08x}' for v in origin + target) + ' = ' +
                  ' '.join(str(v) for v in visited) + '\n')
    oracle.uc.hook_del(hook)


def prepare(args):
    oracle = Oracle(args.exe)
    models = [m for m in load_models(args.collision, set(args.files.split(',')) if args.files else None)
              if m['model']['triangles'] or m['model']['spheres'] or m['model']['boxes']]
    rng = random.Random(0x434F4C4C)
    rng.shuffle(models)
    # Models for the ProcessColModels pairs; very large meshes only slow the emulation.
    all_models = [m for m in models if len(m['model']['triangles']) <= 2500][:args.models]
    models = models[:args.models]
    lines = 0
    hits = 0
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        for entry in models:
            colmodel = oracle.model(entry)
            heap_mark = oracle.top
            m = entry['model']
            out.write(f"model {entry['file']} {entry['name']}\n")
            for query in range(args.queries):
                tilted = query % 4 == 3
                right, forward, up = rotation(rng.uniform(-math.pi, math.pi), rng.uniform(-0.3, 0.3) if tilted else 0.0)
                position = tuple(f32(rng.uniform(-3000, 3000)) for _ in range(2)) + (f32(rng.uniform(-50, 200)),)
                matrix = (right, forward, up, position)
                lo, hi = m['boxMin'], m['boxMax']
                # Points around the model box in model space, then into the world.
                def world(local):
                    return tuple(f32(right[i] * local[0] + forward[i] * local[1] + up[i] * local[2] + position[i])
                                 for i in range(3))
                pick = lambda: tuple(rng.uniform(lo[i] - 2, hi[i] + 2) for i in range(3))
                if query % 2 == 0:
                    start, end = world(pick()), world(pick())
                    function = 'los'
                else:
                    target = world(pick())
                    start = (target[0], target[1], f32(target[2] + rng.uniform(0.5, 60)))
                    end = (target[0], target[1], f32(target[2] - rng.uniform(0.5, 60)))
                    function = 'vertical'
                max_touch = 1.0 if query % 5 else f32(rng.uniform(0.2, 1.0))
                hit, touch, result = oracle.line(function, colmodel, matrix, start, end, max_touch)
                oracle.top = heap_mark
                values = [bits(v) for row in matrix for v in row] + [bits(v) for v in start + end] + [bits(max_touch)]
                outputs = [hit, bits(touch)] + [bits(v) for v in result[:6]] + list(result[6:])
                out.write(function + ' ' + ' '.join(f'{v:08x}' for v in values) + ' = ' +
                          ' '.join(str(v) for v in outputs[:1]) + ' ' +
                          ' '.join(f'{v:08x}' for v in outputs[1:8]) + ' ' +
                          ' '.join(str(v) for v in outputs[8:]) + '\n')
                lines += 1
                hits += hit
        sector_walks(oracle, out, rng, args.walks)
        collision_primitives_oracle.run(oracle, out, rng, args.primitives)
        collision_models_oracle.run(oracle, out, rng, all_models, args.pairs)
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'models': len(models),
                'queries': lines, 'hits': hits, 'sector_walks': args.walks,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original ProcessLineOfSight/ProcessVerticalLine and every '
                          'routine they call; triangle planes from the original CColTrianglePlane::Set; the '
                          'CalculateTrianglePlanes LRU cache bypassed; surface filters off'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{len(models)} models, {lines} lines, {hits} hits')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('collision', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--models', type=int, default=300)
    parser.add_argument('--queries', type=int, default=80)
    parser.add_argument('--files', default='')
    parser.add_argument('--walks', type=int, default=4000)
    parser.add_argument('--primitives', type=int, default=20000)
    parser.add_argument('--pairs', type=int, default=6000)
    prepare(parser.parse_args())
