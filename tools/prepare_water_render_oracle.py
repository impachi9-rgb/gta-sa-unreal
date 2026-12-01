"""Run CWaterLevel's drawing from the 1.0 US executable in Unicorn and record what it draws.

CWorldScan::ScanWorld (0x72CAE0), BlockHit (0x6E6CA0), RenderWater (0x6EF650),
RenderWaterFog (0x6E7760) and the flow step of PreRenderWater (0x6EB710) run on the
executable's own instructions. RenderWare's immediate-mode calls are replaced by recorders,
CCamera::IsSphereVisible by a fixed rule on its arguments (tests/water_render_comparison.cpp
applies the same rule) and _rand by listed values. Only generated data is written.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import struct

from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EIP, UC_X86_REG_EAX, UC_X86_REG_ECX

from prepare_waterlevel_oracle import Oracle, EXE_HASH, bits, f32

CALLBACK = 0x3000100       # ScanWorld visitor recorder
RENDER_STATE = 0x3000200   # RwRenderStateSet stub
FAKE_DEVICE = 0x3040000    # RwEngineInstance->dOpenDevice table with fpRenderStateSet at +0x20


COVERED = {
    0x6e6870: 'seabed quad', 0x6e6a10: 'seabed grid', 0x6ee240: 'RenderWaterTriangle',
    0x6ec5d0: 'RenderWaterRectangle', 0x6e73a0: 'SplitWaterRectangleAlongXLine',
    0x6ecf00: 'SplitWaterTriangleAlongXLine', 0x6ee5a0: 'SplitWaterTriangleAlongYLine',
    0x6ebec0: 'RenderFlatWaterRectangle', 0x6ee080: 'RenderFlatWaterTriangle',
    0x6eb810: 'RenderHighDetailWaterRectangle', 0x6e91d0: 'high-detail rectangle layer',
    0x6eddc0: 'RenderHighDetailWaterTriangle', 0x6e8780: 'high-detail triangle layer',
    0x6ea9f0: 'SetUpWaterFog', 0x6e7680: 'buffer flush',
}


def visible_rule(cx, cy, r):
    """The stand-in for CCamera::IsSphereVisible; tests/water_render_comparison.cpp mirrors it."""
    return ((bits(cx) ^ (bits(cy) >> 3) ^ (bits(r) >> 7)) % 7) != 0


class RenderOracle:
    def __init__(self, oracle):
        self.o = oracle
        self.uc = oracle.uc
        self.calls = []
        self.batches = []
        self.pending_vertices = None
        self.rand_values = []
        self.player = (0.0, 0.0, 0.0)
        self.quads = []
        self.o.write(FAKE_DEVICE + 0x20, '<I', RENDER_STATE)
        self.o.write(0xc97b24, '<I', FAKE_DEVICE)
        stubs = {
            CALLBACK: self.visit, RENDER_STATE: self.ret0, 0x734650: self.ret0, 0x541330: self.ret0,
            0x7ef450: self.transform, 0x7ef550: self.indexed, 0x7ef520: self.ret0, 0x7ef6b0: self.primitive,
            0x6ed9a0: self.ret0, 0x821b1e: self.rand, 0x56e010: self.find_player, 0x420c40: self.sphere,
            0x700cc0: self.ret0, 0x700d70: self.ret0, 0x700e00: self.ret0, 0x700ec0: self.draw_quad,
        }
        self.stubs = stubs

        def hook(uc, address, size, _):
            handler = stubs.get(address)
            if handler:
                handler()
        for address in stubs:
            self.uc.hook_add(UC_HOOK_CODE, hook, begin=address, end=address)
        # Which drawing routines the cases reach, written to the identity file.
        self.coverage = {address: 0 for address in COVERED}

        def count(uc, address, size, _):
            self.coverage[address] += 1
        for address in COVERED:
            self.uc.hook_add(UC_HOOK_CODE, count, begin=address, end=address)

    def arg(self, i):
        sp = self.uc.reg_read(UC_X86_REG_ESP)
        return self.o.read(sp + 4 + 4 * i, '<I')[0]

    def ret(self, value=0, pop=0):
        sp = self.uc.reg_read(UC_X86_REG_ESP)
        address, = self.o.read(sp, '<I')
        self.uc.reg_write(UC_X86_REG_EAX, value & 0xffffffff)
        self.uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
        self.uc.reg_write(UC_X86_REG_EIP, address)

    def ret0(self):
        self.ret(0)

    def visit(self):
        x, y = self.arg(0), self.arg(1)
        self.calls.append((struct.unpack('<i', struct.pack('<I', x))[0], struct.unpack('<i', struct.pack('<I', y))[0]))
        self.ret(0)

    def transform(self):
        pointer, count = self.arg(0), self.arg(1)
        self.pending_vertices = [self.o.read(pointer + 36 * i, '<3I12xIII') for i in range(count)]
        self.ret(1)

    def indexed(self):
        pointer, count = self.arg(1), self.arg(2)
        indices = list(self.o.read(pointer, '<' + 'H' * count)) if count else []
        self.batches.append((self.pending_vertices, indices))
        self.ret(0)

    def primitive(self):
        self.batches.append((self.pending_vertices, None))
        self.ret(0)

    def rand(self):
        self.ret(self.rand_values.pop(0))

    def find_player(self):
        out = self.arg(0)
        self.o.write(out, '<3f', *self.player)
        self.ret(out)

    def sphere(self):
        centre = self.arg(0)
        cx, cy, cz = self.o.read(centre, '<3f')
        r, = struct.unpack('<f', struct.pack('<I', self.arg(1)))
        self.ret(1 if visible_rule(cx, cy, r) else 0, pop=12)

    def draw_quad(self):
        self.quads.append((self.arg(4) & 0xff,) + tuple(self.arg(i) for i in range(5, 9)))
        self.ret(0)

    def scan(self, points):
        self.calls = []
        self.o.write(0xc815b8, '<I', 0)
        self.o.write(0x3020100, '<' + 'f' * (2 * len(points)), *[c for p in points for c in p])
        self.o.call(0x72cae0, 0x3020100, len(points), CALLBACK, count=10000000)
        return list(self.calls)


def frustum(rng, camera):
    yaw = rng.uniform(0, 2 * math.pi)
    near_far = rng.uniform(30, 1500)
    spread = rng.uniform(0.3, 1.4)
    tilt = rng.uniform(0.2, 1.0)
    fx, fy = math.cos(yaw), math.sin(yaw)
    rx, ry = fy, -fx
    corners = []
    for side, depth in [(-1, 1), (1, 1), (1, tilt), (-1, tilt)]:
        d = near_far * depth
        corners.append((f32(camera[0] + fx * d + rx * side * d * spread), f32(camera[1] + fy * d + ry * side * d * spread)))
    return corners + [(f32(camera[0]), f32(camera[1]))]


def scan_cases(r, emit, rng):
    cases = []
    # Five points at most: ScanWorld clears only the first five of its eight 'used' flags
    # (0x72CB.., the rest is stack garbage); both CWaterLevel and CRenderer pass five.
    for i in range(400):
        n = rng.randint(3, 4 if i % 5 == 0 else 5)
        if i % 3 == 0:
            pts = [(f32(rng.uniform(-3, 15)), f32(rng.uniform(-3, 15))) for _ in range(n)]
        elif i % 3 == 1:
            pts = [(float(rng.randint(-2, 14)), float(rng.randint(-2, 14))) for _ in range(n)]
        else:
            cx, cy = rng.uniform(0, 12), rng.uniform(0, 12)
            pts = [(f32(cx + rng.uniform(-0.6, 0.6)), f32(cy + rng.uniform(-0.6, 0.6))) for _ in range(n)]
        if i % 5 == 0:
            pts.append(pts[0])
        cases.append(pts)
    emit(len(cases))
    for pts in cases:
        calls = r.scan(pts)
        emit(len(pts), *[bits(c) for p in pts for c in p])
        emit(len(calls), *[c for call in calls for c in call])


SPOTS = [(370, -1950), (480, -2100), (2400, -1700), (2490, -1650), (-2900, 600), (-2700, 1500),
         (2950, -2000), (3050, 2950), (-3100, -3100), (0, 0), (1200, -2600), (-1500, -800), (2300, 500),
         (-1600, 2400), (500, 2950), (-2950, -2950),
         # The six triangles of water.dat (San Fierro bay and Ocean Flats).
         (-850, 150), (-1580, 140), (-1650, -120), (-1680, 120), (-1480, 100), (-1640, 0)]


def render_cases(r, emit, rng, spots, count):
    o = r.o
    emit(count)
    for case in range(count):
        spot = spots[case % len(spots)]
        if case % 4 == 1:
            # Whole even metres: grid vertices then lie exactly 36 m away (the 0.75 fade edge).
            camera = (float(spot[0] + 2 * rng.randint(-30, 30)), float(spot[1] + 2 * rng.randint(-30, 30)),
                      f32(rng.uniform(1, 80)))
        else:
            camera = (f32(spot[0] + rng.uniform(-60, 60)), f32(spot[1] + rng.uniform(-60, 60)), f32(rng.uniform(1, 80)))
        world = frustum(rng, camera)
        area = 5 if case % 11 == 3 else 0
        time = rng.getrandbits(32)
        offset = rng.getrandbits(32) if case % 4 == 0 else 0
        wave = f32(rng.random() * 1.5)
        glare = f32(rng.random())
        step = f32(rng.uniform(0.2, 3))
        flow = (f32(rng.uniform(-0.6, 0.6)), f32(rng.uniform(-0.6, 0.6))) if case % 3 else (0.0, 0.0)
        shifts = [rng.choice([f32(rng.uniform(0, 1.2)), 1.0, 0.0]) for _ in range(4)]
        colours = [f32(rng.uniform(0, 255)) for _ in range(3)] + [f32(rng.uniform(0, 255))]
        player = (f32(camera[0] + rng.uniform(-40, 40)), f32(camera[1] + rng.uniform(-40, 40)), f32(rng.uniform(-5, 20)))
        rands = [rng.randint(0, 0x7fff), rng.randint(0, 0x7fff)]
        inside = case % 7 == 0
        # ScanThroughBlocks' frustum in block units (0x6E6D10), then ScanWorld with BlockHit.
        o.write(0xb72914, '<i', area)
        o.write(0xc215ec, '<I', 0)
        blocks = [(f32(f32(x * f32(0.002)) + 6.0), f32(f32(y * f32(0.002)) + 6.0)) for x, y in world]
        o.write(0x3020100, '<10f', *[c for p in blocks for c in p])
        o.write(0xc815b8, '<I', 0)
        o.call(0x72cae0, 0x3020100, 5, 0x6e6ca0, count=10000000)
        # TheCamera without a matrix: its placement position.
        o.write(0xb6f03c, '<I', 0)
        o.write(0xb6f02c, '<3f', *camera)
        o.write(0xb6f998, '<B', 0)
        o.write(0xb7cb84, '<I', time)
        o.write(0xc228a4, '<I', offset)
        o.write(0xc812e8, '<f', wave)
        o.write(0xc812e0, '<f', glare)
        o.write(0xb7cb5c, '<f', step)
        o.write(0xc22890, '<2f', *flow)
        o.write(0x8d3824, '<4f', *shifts)
        o.write(0xb7c508, '<4f', *colours)
        o.write(0xc228e8, '<B', int(inside))
        o.write(0xc228e4, '<I', 0)
        r.player = player
        r.rand_values = list(rands)
        r.batches = []
        o.call(0x6ef650, count=200000000)
        emit('C', area, *map(bits, camera), *[bits(c) for p in world for c in p], time, offset, bits(wave),
             bits(glare), bits(step), *map(bits, flow), *map(bits, shifts), *map(bits, colours),
             *map(bits, player), *rands, int(inside))
        emit(len(r.batches))
        for vertices, indices in r.batches:
            emit(len(vertices), len(indices))
            emit(*[v for vertex in vertices for v in vertex])
            emit(*indices)
        boxes, = o.read(0xc228e4, '<I')
        emit(boxes, o.read(0xc228e8, '<B')[0], *map(bits, o.read(0x8d3824, '<4f')))
        for i in range(boxes):
            minx, = o.read(0xc21188 + 2 * i, '<h')
            miny, = o.read(0xc21214 + 2 * i, '<h')
            maxx, = o.read(0xc212a0 + 2 * i, '<h')
            maxy, = o.read(0xc2132c + 2 * i, '<h')
            z, = o.read(0xc213b8 + 4 * i, '<f')
            emit(minx, miny, maxx, maxy, bits(z))
        # RenderWaterFog with the boxes just set up.
        under = f32(rng.uniform(0, 0.7))
        control = f32(rng.choice([0.0, rng.random(), 1.0]))
        fog_inside = f32(rng.choice([0.0, 1.0, rng.random()]))
        fog_timer = f32(rng.choice([0.0, rng.uniform(0, 40)]))
        o.write(0xc8132c, '<f', under)
        o.write(0xc81338, '<f', control)
        o.write(0xc228ec, '<2f', fog_inside, fog_timer)
        o.write(0xc17044, '<2i', 1920, 1080)
        r.batches = []
        r.quads = []
        o.call(0x6e7760, count=50000000)
        emit('F', bits(under), bits(control), bits(fog_inside), bits(fog_timer))
        emit(len(r.quads), *[q for quad in r.quads for q in quad])
        emit(len(r.batches))
        for vertices, _ in r.batches:
            emit(len(vertices), *[v for vertex in vertices for v in vertex])
        emit(*map(bits, o.read(0xc228ec, '<2f')), o.read(0xc228e8, '<B')[0])
    return count


def flow_cases(o, emit, rng):
    # PreRenderWater with its block scan, flow search and beach toys stubbed: the flow step.
    count = 300
    emit(count)
    stops = []
    for address in (0x6e6d10, 0x6e9d70, 0x6eab50):
        def stop(uc, a, size, _):
            sp = uc.reg_read(UC_X86_REG_ESP)
            ret, = struct.unpack('<I', uc.mem_read(sp, 4))
            uc.reg_write(UC_X86_REG_ESP, sp + 4)
            uc.reg_write(UC_X86_REG_EIP, ret)
        stops.append(o.uc.hook_add(UC_HOOK_CODE, stop, begin=address, end=address))
    o.write(0xb72914, '<i', 0)
    for i in range(count):
        current = (f32(rng.uniform(-1, 1)), f32(rng.uniform(-1, 1)))
        desired = (f32(rng.uniform(-1, 1)), f32(rng.uniform(-1, 1)))
        if i % 5 == 0:
            desired = (f32(current[0] + rng.uniform(-0.001, 0.001)), desired[1])
        step = f32(rng.uniform(0, 4))
        o.write(0xc22890, '<4f', *current, *desired)
        o.write(0xb7cb5c, '<f', step)
        o.write(0xb7cb4c, '<I', 0)
        o.call(0x6eb710, count=100000)
        emit(*map(bits, current), *map(bits, desired), bits(step), *map(bits, o.read(0xc22890, '<2f')))
    for h in stops:
        o.uc.hook_del(h)


def synthetic_water(rng):
    """A generated water.dat with varied heights and waves and every triangle orientation."""
    lines = ['processed']

    def vertex(x, y, interior=False):
        z = rng.uniform(950.5, 960) if interior else rng.uniform(-3, 12)
        return f'{x}.0 {y}.0 {z:.5f} 0.00000 0.00000 {rng.uniform(0, 1.2):.5f} {rng.uniform(0, 1.2):.5f}'
    for i in range(120):
        x, y = rng.randrange(-700, 600, 2), rng.randrange(-700, 600, 2)
        w = rng.choice([rng.randrange(2, 60, 2), rng.randrange(60, 420, 2), rng.randrange(4, 100, 2)])
        h = rng.choice([rng.randrange(2, 60, 2), rng.randrange(60, 420, 2), rng.randrange(4, 100, 2)])
        interior = i % 13 == 0
        corners = [vertex(x, y, interior), vertex(x + w, y, interior), vertex(x, y + h, interior),
                   vertex(x + w, y + h, interior)]
        lines.append('    '.join(corners) + f'  {rng.choice([1, 1, 1, 0, 3])}')
    # The executable has room for six triangles (WaterTriangles, 0xC22854): every orientation.
    for i in range(6):
        x, y = rng.randrange(-500, 400, 2), rng.randrange(-500, 400, 2)
        w = [rng.randrange(80, 240, 2), rng.randrange(4, 60, 2), rng.randrange(30, 100, 2), rng.randrange(180, 400, 2),
             rng.randrange(40, 120, 2), rng.randrange(60, 200, 2)][i]
        # Diagonals at 45 degrees, as in the shipped data: other slopes make splits narrower
        # than 2 m, and the grid divides by zero (in the executable too).
        h = w * (1 if i in (0, 2, 4) else -1)
        third = x if i in (0, 1, 4) else x + w
        interior = i == 5
        lines.append('    '.join([vertex(x, y, interior), vertex(x + w, y, interior), vertex(third, y + h, interior)])
                     + f'  {rng.choice([1, 1, 1, 3])}')
    return ''.join(line + chr(10) for line in lines)


def prepare(args):
    o = Oracle(args.exe)
    if args.synthetic:
        args.data.parent.mkdir(parents=True, exist_ok=True)
        args.data.write_bytes(synthetic_water(random.Random(0x53594E54)).encode('ascii'))
    data = args.data.read_bytes()
    o.init(data.decode('ascii'))
    r = RenderOracle(o)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    rng = random.Random(0x57524E44)
    with args.output.open('w', encoding='ascii', newline='\n') as stream:
        def emit(*values):
            stream.write(' '.join(map(str, values)) + '\n')
        scan_cases(r, emit, rng)
        if args.synthetic:
            spots = [(rng.randrange(-650, 550, 2), rng.randrange(-650, 550, 2)) for _ in range(30)]
            renders = render_cases(r, emit, rng, spots, 240)
        else:
            renders = render_cases(r, emit, rng, SPOTS, 220)
        flow_cases(o, emit, rng)
    identity = {'executable_sha256': EXE_HASH, 'data_sha256': hashlib.sha256(data).hexdigest(),
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'unicorn_version': UNICORN_VERSION,
                'operations': {'scans': 400, 'renders': renders, 'flows': 300},
                'coverage': {COVERED[a]: n for a, n in r.coverage.items()},
                'method': 'Unicorn x86, x87 PC=24; CWorldScan::ScanWorld, BlockHit, RenderWater, '
                          'RenderWaterFog and PreRenderWater flow step on the original instructions; '
                          'RenderWare immediate mode recorded, IsSphereVisible by visible_rule, _rand listed',
                'limits': 'No RenderWare camera: the frustum points are given in world space; '
                          'no textures; FindNearestWaterAndItsFlow and boat wakes not run'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('data', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--synthetic', action='store_true',
                        help='write a generated water.dat to the data path first and use it')
    prepare(parser.parse_args())
