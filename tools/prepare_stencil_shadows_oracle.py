"""Stencil shadows x86 oracle (tests/stencil_shadows_behavior.cpp, docs/notes/stencil-shadows.ru.md).

Runs the executable's own instructions:
  L  CGame::Process from 0x53C163 to 0x53C194: the light vector (2 * m_fShadowFrontX,
     2 * m_fShadowFrontY, -1.5) of the stored value through CStencilShadows::RenderBuffer
     (0x710B50, CVector::Normalise), read back from 0x8D5244.
  D  FUN_00711160: the signed squared distance of the camera from the bounding sphere,
     CEntity::TransformFromObjectSpace included.
  O  CStencilShadows::RenderForObject (0x710310) on a CStencilShadowObject of a shadow mesh.
  V  CStencilShadows::RenderForVehicle (0x70FAE0), with the vehicle subtype (+0x594) and for a
     bike (+0x590 == 9) the lean matrix at +0x5CC.
The meshes are the shadow meshes of COL3 records of the content directory (lamp posts, traffic
lights, buildings) and generated ones. Substituted: CEntity::GetColModel (the case's model) and
CBike's lean matrix update (0x6B7150, the case writes the matrix). The scratch buffers CStencil
Shadows::Process allocates (0xC6A170/4/8) and the RwMatrix of FUN_0054EEF0 (0xB72920) point into
mapped memory; RwV3dTransformPoint is the engine's vector module set up by its own open
(0x7EDE90). Everything else is the original code, x87 PC=24.
"""
import argparse
import math
import random
import struct
from pathlib import Path

from surfaces_handling_oracle import Oracle, bits, f32
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import (UC_X86_REG_EAX, UC_X86_REG_EBX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESI,
                               UC_X86_REG_ESP)

ENTITY = 0x3010000
MATRIX = 0x3012000
COLMODEL = 0x3013000
COLDATA = 0x3013800
VERTS = 0x3014000          # up to 0x4000 bytes
TRIS = 0x3018000           # up to 0x8000 bytes
OBJECT = 0x3020000
OUT = 0x3021000            # up to 0x3F000 bytes
EDGES = 0x3060000
LOCAL = 0x3066000
WORLD = 0x306C000
RWMATRIX = 0x3072000
CAMERA = 0x3073000
ENGINE = 0x3080000
VECTOR_MODULE = 0x100
ALLOC_STUB = 0x3000300
HEAP = 0x30C0000
LIGHT = 0x8D5244


class StencilOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        # fs is the null selector with base 0: the SEH prologues read and write ExceptionList at 0.
        self.uc.mem_map(0, 0x1000)
        self.heap = HEAP
        for address in [0x535300, 0x6B7150, ALLOC_STUB]:
            self.uc.hook_add(UC_HOOK_CODE, self.stub, begin=address, end=address)
        self.write(0xC97B24, '<I', ENGINE)
        self.write(0xC97934, '<I', VECTOR_MODULE)
        self.write(ENGINE + 0x134, '<I', ALLOC_STUB)
        self.call(0x7EDE90, 0, VECTOR_MODULE)
        self.write(0xC6A170, '<3I', EDGES, LOCAL, WORLD)
        self.write(0xB72920, '<I', RWMATRIX)
        self.write(ENTITY + 0x14, '<I', MATRIX)
        self.write(COLMODEL + 0x2C, '<I', COLDATA)

    def stub(self, uc, address, size, data):
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda i: self.read(sp + 4 + 4 * i, '<I')[0]
        result = 0
        if address == 0x535300:      # CEntity::GetColModel, thiscall
            result = COLMODEL
        elif address == 0x6B7150:    # CBike::CalculateLeanMatrix, thiscall: the case wrote it
            result = 0
        elif address == ALLOC_STUB:  # RwMalloc(size, hint), cdecl
            result = self.heap
            self.heap += arg(0)
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4)
        uc.reg_write(UC_X86_REG_EIP, self.read(sp, '<I')[0])

    def matrix(self, address, m):
        # CMatrix: right, flags, forward, pad, up, pad, pos, pad, m_pAttachMatrix, owns.
        self.uc.mem_write(address, bytes(0x48))
        for i, row in enumerate(m):
            self.write(address + 0x10 * i, '<3f', *row)

    def mesh(self, vertices, triangles):
        self.uc.mem_write(COLDATA, bytes(0x30))
        self.write(COLDATA + 7, '<B', 4)
        self.write(COLDATA + 0x20, '<2I', len(triangles), len(vertices))
        self.write(COLDATA + 0x28, '<2I', VERTS, TRIS)
        for i, v in enumerate(vertices):
            self.write(VERTS + 6 * i, '<3h', *v)
        for i, t in enumerate(triangles):
            self.write(TRIS + 8 * i, '<3H2B', *t, 0, 0)

    def volume(self, address, kind, triangle_count):
        self.uc.mem_write(OBJECT, bytes(0x20))
        self.write(OBJECT, '<I', ENTITY)
        self.write(OBJECT + 4, '<hBB', triangle_count, kind, 0)
        self.write(OBJECT + 8, '<3I', triangle_count * 15, 0, OUT)
        result = self.call(address, OBJECT, CAMERA)
        count = self.read(OBJECT + 0xC, '<I')[0]
        return result & 0xFF, list(self.read(OUT, '<%dI' % (3 * count))) if count else []


def col_meshes(content):
    """COL3 shadow meshes (vertices as int16 triples, triangles) of the content's .col files."""
    meshes = []
    for path in sorted((content / 'collision').glob('*.col')):
        data = path.read_bytes()
        p = 0
        while p + 8 <= len(data):
            tag = data[p:p + 4]
            if tag not in (b'COLL', b'COL2', b'COL3', b'COL4'):
                break
            size = struct.unpack_from('<I', data, p + 4)[0]
            if tag in (b'COL3', b'COL4'):
                base = p + 4
                h = p + 8 + 24 + 40
                faces, off_verts, off_faces = struct.unpack_from('<3I', data, h + 36)
                if faces and off_verts and off_faces:
                    tris = [struct.unpack_from('<3H', data, base + off_faces + 8 * i) for i in range(faces)]
                    count = max(max(t) for t in tris) + 1
                    verts = [struct.unpack_from('<3h', data, base + off_verts + 6 * i) for i in range(count)]
                    name = data[p + 8:p + 30].split(b'\0')[0].decode('latin1')
                    meshes.append((name, verts, tris))
            p += 8 + size
    return meshes


def box_mesh(rng):
    """A closed box of 12 triangles, outward winding as the shadow meshes have."""
    hx, hy, hz = (rng.randrange(16, 400) for _ in range(3))
    v = [(sx * hx, sy * hy, sz * hz) for sz in (-1, 1) for sy in (-1, 1) for sx in (-1, 1)]
    t = [(0, 2, 1), (1, 2, 3), (4, 5, 6), (5, 7, 6), (0, 1, 4), (1, 5, 4),
         (2, 6, 3), (3, 6, 7), (0, 4, 2), (2, 4, 6), (1, 3, 5), (3, 7, 5)]
    if rng.randrange(2):
        t = [(a, c, b) for a, b, c in t]
    return 'box', v, t


def flat_mesh(rng):
    """Separate triangles in z planes facing down: the light always has z < 0, so every one stays
    in the near cap and adds three edges, 21 vertices a triangle, more than the 15 of the buffer."""
    v, t = [], []
    for i in range(rng.randrange(2, 30)):
        x, y, z = (rng.randrange(-500, 500) for _ in range(3))
        v += [(x, y, z), (x + rng.randrange(8, 90), y, z), (x, y + rng.randrange(8, 90), z)]
        t.append((3 * i, 3 * i + 2, 3 * i + 1))
    return 'flat', v, t


def soup_mesh(rng):
    n = rng.randrange(3, 40)
    v = [tuple(rng.randrange(-600, 600) for _ in range(3)) for _ in range(n)]
    t = [tuple(rng.randrange(n) for _ in range(3)) for _ in range(rng.randrange(1, 60))]
    return 'soup', v, t


def rotation(rng):
    kind = rng.randrange(4)
    if kind == 0:
        return [(1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0)]
    yaw = rng.uniform(-math.pi, math.pi)
    pitch = rng.uniform(-0.3, 0.3) if kind < 3 else rng.uniform(-math.pi, math.pi)
    roll = rng.uniform(-0.3, 0.3) if kind < 3 else rng.uniform(-math.pi, math.pi)
    cy, sy, cp, sp, cr, sr = (math.cos(yaw), math.sin(yaw), math.cos(pitch), math.sin(pitch),
                              math.cos(roll), math.sin(roll))
    right = (cy * cr - sy * sp * sr, sy * cr + cy * sp * sr, -cp * sr)
    forward = (-sy * cp, cy * cp, sp)
    up = (cy * sr + sy * sp * cr, sy * sr - cy * sp * cr, cp * cr)
    return [tuple(f32(c) for c in r) for r in (right, forward, up)]


def light(rng):
    fx, fy = f32(rng.uniform(-2.5, 2.5)), f32(rng.uniform(-2.5, 2.5))
    v = [f32(fx + fx), f32(fy + fy), -1.5]
    n = f32(1.0 / math.sqrt(f32(f32(f32(v[0] * v[0]) + f32(v[1] * v[1])) + f32(v[2] * v[2]))))
    return [f32(n * c) for c in v]


def main():
    p = argparse.ArgumentParser()
    p.add_argument('exe', type=Path)
    p.add_argument('content', type=Path)
    p.add_argument('output', type=Path)
    a = p.parse_args()
    o = StencilOracle(a.exe)
    rng = random.Random(0x57E4C11)
    real = [m for m in col_meshes(a.content) if len(m[2]) <= 1000 and len(m[1]) <= 2000]
    picked = [m for m in real if m[0].lower() in {
        'lamppost3', 'lamppost2', 'mlamppost', 'trafficlight1', 'cj_traffic_light4', 'telgrphpole02',
        'bollardlight', 'chinalamp_sf'}]
    picked += rng.sample(real, min(40, len(real)))
    a.output.parent.mkdir(parents=True, exist_ok=True)
    with a.output.open('w', encoding='ascii') as out:
        for _ in range(2000):
            fx, fy = f32(rng.uniform(-3, 3)), f32(rng.uniform(-3, 3))
            if rng.randrange(20) == 0:
                fx, fy = 0.0, 0.0
            o.write(0xB79FD0, '<I', 3)
            o.write(0xB79F90 + 12, '<f', fx)
            o.write(0xB79F50 + 12, '<f', fy)
            o.uc.reg_write(UC_X86_REG_ESP, 0x20F0000)
            o.uc.emu_start(0x53C163, 0x53C194)
            out.write('L %d %d %s\n' % (bits(fx), bits(fy), ' '.join(map(str, o.read(LIGHT, '<3I')))))
        for case in range(3000):
            m = [*rotation(rng), tuple(f32(rng.uniform(-3000, 3000)) for _ in range(3))]
            centre = tuple(f32(rng.uniform(-5, 5)) for _ in range(3))
            radius = f32(rng.choice([rng.uniform(0, 30), 0.0, rng.uniform(40, 60)]))
            d = rng.choice([rng.uniform(0, 80), rng.uniform(45, 55), rng.uniform(0, 5)])
            heading = rng.uniform(0, 2 * math.pi)
            camera = [f32(m[3][0] + d * math.cos(heading)), f32(m[3][1] + d * math.sin(heading)),
                      f32(m[3][2] + rng.uniform(-10, 10))]
            if case % 50 == 0:
                # The camera exactly on a sphere of radius 0: d == r, the sign of 0 shows the test.
                m = [(1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0), m[3]]
                centre, radius, camera = (0.0, 0.0, 0.0), 0.0, list(m[3])
            o.matrix(MATRIX, m)
            o.write(COLMODEL + 0x18, '<4f', *centre, radius)
            o.write(CAMERA, '<3f', *camera)
            o.uc.reg_write(UC_X86_REG_EBX, ENTITY)
            o.uc.reg_write(UC_X86_REG_ESI, CAMERA)
            o.call(0x711160)
            o.uc.emu_start(0x3000000, 0x3000006)
            result = o.read(0x3020040, '<I')[0]
            out.write('D %s %s %d %s %d\n' % (' '.join(str(bits(c)) for row in m for c in row),
                                             ' '.join(map(str, map(bits, centre))), bits(radius),
                                             ' '.join(map(str, map(bits, camera))), result))
        meshes = picked + [box_mesh(rng) for _ in range(30)] + [soup_mesh(rng) for _ in range(30)] + [flat_mesh(rng) for _ in range(10)]
        for index, (name, verts, tris) in enumerate(meshes):
            out.write('M %d %s %d %d %s %s\n' % (index, name.replace(' ', '_') or '-', len(verts), len(tris),
                                                 ' '.join('%d %d %d' % v for v in verts),
                                                 ' '.join('%d %d %d' % t for t in tris)))
        for case in range(1200):
            index = rng.randrange(len(meshes))
            name, verts, tris = meshes[index]
            vehicle = case % 2 == 1
            subtype = rng.choice([0, 0, 3, 4, 5, 9, 10]) if vehicle else 0
            vtype = rng.choice([0, 9]) if vehicle else 0
            m = [*rotation(rng), tuple(f32(rng.uniform(-3000, 3000)) for _ in range(3))]
            lean = [*rotation(rng), tuple(f32(m[3][i] + rng.uniform(-1, 1)) for i in range(3))]
            sun = light(rng)
            o.mesh(verts, tris)
            o.matrix(MATRIX, m)
            o.uc.mem_write(ENTITY, bytes(0x700))
            o.write(ENTITY + 0x14, '<I', MATRIX)
            o.write(ENTITY + 0x36, '<B', 2 if vehicle else 4)
            o.write(ENTITY + 0x590, '<2I', vtype, subtype)
            o.matrix(ENTITY + 0x5CC, lean)
            o.write(LIGHT, '<3f', *sun)
            stored = len(tris) if rng.randrange(30) else len(tris) + 1
            built, values = o.volume(0x70FAE0 if vehicle else 0x710310, 2 if vehicle else 1, stored)
            used = lean if vehicle and vtype == 9 else m
            out.write('%s %d %d %d %d %s %s %d %d %s\n' % (
                'V' if vehicle else 'O', index, subtype, vtype, stored,
                ' '.join(str(bits(c)) for row in used for c in row), ' '.join(map(str, map(bits, sun))),
                built, len(values) // 3, ' '.join(map(str, values))))


if __name__ == '__main__':
    main()
