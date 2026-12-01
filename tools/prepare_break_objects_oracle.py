"""Run the 1.0 US BreakObject_c (the pieces of a broken object) in Unicorn.

Runs the executable's own BreakObject_c::Init (0x59E750) with SetBreakInfo (0x59D7F0),
SetGroupData (0x59D570) and CalcGroupCenter (0x59D190), then BreakObject_c::Update (0x59E220)
frame after frame with DoCollisionResponse (0x59DE40), RwMatrixRotate (0x7F1FD0, _rwMatrixRotate
0x7F1D00, the plain RwMatrixMultiply 0x7F12F0), RwV3dNormalize, RwV3dLength, rwInvSqrt on the
tables RenderWare's vector module builds (0x7EDE90), CMatrix * CVector (0x59C890), the CRT acos
(0x822394), _ftol and FxPrtMult_c's constructor; x87 PC=24 as RenderWare sets it.

Substituted and recorded: rand (0x821B1E, the MSVC LCG seeded per case), CWorld::ProcessVerticalLine
(the case's ground), RwFrameGetLTM (the case's matrix), CPostEffects::IsVisionFXActive,
operator new / free, RwTextureDestroy, FxSystem_c::AddParticle and the sparks (0x49F040).
The object, its atomic, geometry, breakable data (BreakInfo_t), model info and collision box are
made-up memory with the fields Init reads. The fixture (tests/break_objects_comparison.cpp)
records each case's inputs, the state after Init in full, a hash of the state after every frame,
the full state at some frames, and the effects. Only generated data is written.

Usage: python tools/prepare_break_objects_oracle.py <gta_sa.exe> <fixture.txt> [--cases N]
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import struct

from surfaces_handling_oracle import Oracle, bits, f32
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_FPCW

ENGINE = 0x3080000
RSQRT_MODULE = 0x100
MATRIX_MODULE = 0x200
ALLOC_STUB = 0x3000300
HEAP = 0x4000000
HEAP_SIZE = 0x1000000
INIT, UPDATE = 0x59E750, 0x59E220
PLUGIN_OFFSET = 0xBB4238
MODEL_INFOS = 0xA9B0C8
AMBIENT = 0xC886D4
AMBIENT_SCALED = 0x8D0A04
MODEL = 1226
FULL_FRAMES = {0, 1, 2, 3, 4, 5, 6, 7, 10, 20, 40, 80, 160, 250}

STUBS = {
    0x821B1E: 0,      # rand (cdecl)
    0x5674E0: 0,      # CWorld::ProcessVerticalLine (cdecl)
    0x7F0990: 0,      # RwFrameGetLTM (cdecl)
    0x7034F0: 0,      # CPostEffects::IsVisionFXActive
    0x82119A: 0,      # operator new (cdecl)
    0x8214BD: 0,      # free (cdecl)
    0x7F3820: 0,      # RwTextureDestroy (cdecl)
    0x4AA440: 0x20,   # FxSystem_c::AddParticle (thiscall, 8 arguments)
    0x49F040: 0x28,   # the sparks (thiscall, 10 dwords)
    ALLOC_STUB: 0,    # RwMalloc of the vector module's open
}


class BreakOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.uc.mem_map(HEAP, HEAP_SIZE)
        for address in STUBS:
            self.uc.hook_add(UC_HOOK_CODE, self.stub, begin=address, end=address)
        self.top = HEAP
        self.write(0xC97B24, '<I', ENGINE)
        self.write(0xC97934, '<I', RSQRT_MODULE)
        self.write(0xC979BC, '<I', MATRIX_MODULE)
        self.write(ENGINE + 0x134, '<I', ALLOC_STUB)
        self.write(ENGINE + MATRIX_MODULE + 4, '<I', 0x20000)
        self.write(ENGINE + MATRIX_MODULE + 8, '<I', 0x7F12F0)
        self.write(0x20f0000, '<III', 0x3000000, 0, RSQRT_MODULE)
        self.uc.reg_write(UC_X86_REG_ESP, 0x20f0000)
        # The vector module's tables are built by its plugin constructor in RwEngineStart
        # (0x7F2E70), after the Direct3D device exists (created without FPU_PRESERVE): FPCW 0x7F.
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        self.uc.emu_start(0x7EDE90, 0x3000000, count=2000000)
        self.write(PLUGIN_OFFSET, '<I', 0x40)
        self.case_heap = self.top  # the tables stay; each case allocates after them
        self.state = 1
        self.events = []
        self.ground = None
        self.ltm = 0
        self.vision = 0
        self.rand_calls = 0

    def alloc(self, size):
        address = self.top
        size = (size + 15) & ~15
        if address + size > HEAP + HEAP_SIZE:
            raise RuntimeError('heap exhausted')
        self.uc.mem_write(address, bytes(size))
        self.top += size
        return address

    def rand(self):
        self.state = (self.state * 214013 + 2531011) & 0xFFFFFFFF
        self.rand_calls += 1
        return (self.state >> 16) & 0x7FFF

    def stub(self, uc, address, size, data):
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda i: self.read(sp + 4 + 4 * i, '<I')[0]
        result = 0
        pop = STUBS[address]
        if address == 0x821B1E:
            result = self.rand()
        elif address == 0x5674E0:
            origin = self.read(arg(0), '<3I')
            self.events.append('ground ' + ' '.join(f'{v:08x}' for v in origin) + f' {arg(1):08x} {arg(4) & 0xFF}'
                               f' {arg(5) & 0xFF} {arg(6) & 0xFF} {arg(7) & 0xFF} {arg(8) & 0xFF}')
            if self.ground is not None:
                z, normal = self.ground
                self.write(arg(2), '<3f', 0.0, 0.0, z)
                self.write(arg(2) + 0x10, '<3f', *normal)
                result = 1
        elif address == 0x7F0990:
            result = self.ltm
        elif address == 0x7034F0:
            result = self.vision
        elif address == 0x82119A:
            result = self.alloc(arg(0))
        elif address == ALLOC_STUB:
            result = self.alloc(arg(0))
        elif address == 0x4AA440:
            position = self.read(arg(0), '<3I')
            velocity = self.read(arg(1), '<3I')
            self.events.append('particle ' + ' '.join(f'{v:08x}' for v in position + velocity))
        elif address == 0x49F040:
            position = self.read(arg(0), '<3I')
            self.events.append('sparks ' + ' '.join(f'{v:08x}' for v in position) + f' {arg(3)}')
        ret = self.read(sp, '<I')[0]
        uc.reg_write(UC_X86_REG_EAX, result & 0xFFFFFFFF)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def call_this(self, address, this, *words):
        return self.call(address, *words, this=this)


def rotation(rng):
    """A random rotation as float rows right, up (forward), at."""
    q = [rng.gauss(0, 1) for _ in range(4)]
    n = math.sqrt(sum(v * v for v in q))
    w, x, y, z = (v / n for v in q)
    right = (1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y))
    up = (2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x))
    at = (2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y))
    return [tuple(f32(v) for v in row) for row in (right, up, at)]


def hexes(values):
    return ' '.join(f'{bits(v):08x}' if isinstance(v, float) else f'{v:08x}' for v in values)


def group_words(oracle, base):
    """The hashed state of a group: matrix rows, flags, velocity, rest, spin and timer."""
    right = oracle.read(base, '<3I')
    flags, = oracle.read(base + 0xC, '<I')
    up = oracle.read(base + 0x10, '<3I')
    at = oracle.read(base + 0x20, '<3I')
    pos = oracle.read(base + 0x30, '<3I')
    vel = oracle.read(base + 0x40, '<3I')
    at_rest, = oracle.read(base + 0x4C, '<B')
    axis, = oracle.read(base + 0x58, '<B')
    rest, spin = oracle.read(base + 0x5C, '<2I')
    spin_axis = oracle.read(base + 0x64, '<3I')
    timer, = oracle.read(base + 0x70, '<I')
    return [*right, *up, *at, *pos, flags & 0xFFFF, *vel, at_rest, axis, rest, spin, *spin_axis, timer]


def object_words(oracle, obj):
    smashed, active, sparks, draw_last = oracle.read(obj, '<4B')
    count, groups, age = oracle.read(obj + 4, '<iIi')
    words = [active, age]
    if active:
        for g in range(count):
            words.extend(group_words(oracle, groups + 0x74 * g))
    return words


def fnv(words, h=0x811C9DC5):
    for w in words:
        for k in range(4):
            h ^= (w >> (8 * k)) & 0xFF
            h = (h * 0x01000193) & 0xFFFFFFFF
    return h


def make_case(oracle, rng, index):
    oracle.top = oracle.case_heap
    oracle.events = []
    smashed = int(rng.random() < 0.3)
    materials = rng.choice([1, 1, 2, 3, 3, 4])
    triangles = rng.randint(1, 24 if smashed else 40)
    vertices = rng.randint(3, 48)
    # A box-like piece: some sides much thinner, as lamp posts and panes are.
    extent = [f32(rng.choice([0.02, 0.1, 0.3, 1.0, 3.9])) for _ in range(3)]
    verts = [tuple(f32(rng.uniform(-e, e) + rng.choice([0.0, 0.0, 0.4])) for e in extent) for _ in range(vertices)]
    tris = [tuple(rng.randrange(vertices) for _ in range(3)) for _ in range(triangles)]
    tri_materials = [rng.randrange(materials) for _ in range(triangles)]
    uvs = [(f32(rng.uniform(-1, 2)), f32(rng.uniform(-1, 2))) for _ in range(vertices)]
    colours = [tuple(rng.randrange(256) for _ in range(4)) for _ in range(vertices)]
    props = [tuple(f32(rng.choice([1.0, 1.0, 0.05, 0.5, rng.uniform(0, 2)])) for _ in range(3))
             for _ in range(materials)]
    rule = rng.choice([0, 1, 1])
    rows = rotation(rng) if rng.random() < 0.7 else [(1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0)]
    position = (f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-3000, 3000)), f32(rng.uniform(0, 60)))
    box_min = (f32(rng.uniform(-2, 0)), f32(rng.uniform(-2, 0)), f32(rng.uniform(-4, 0)))
    box_max = (f32(rng.uniform(0, 2)), f32(rng.uniform(0, 2)), f32(rng.uniform(0, 5)))
    velocity_kind = rng.choice(['lamp', 'lamp', 'random', 'zero', 'none'])
    if velocity_kind == 'lamp':
        velocity, spread = (0.0, 0.0, f32(0.1)), f32(0.07)
    elif velocity_kind == 'random':
        velocity, spread = tuple(f32(rng.uniform(-0.3, 0.3)) for _ in range(3)), f32(rng.uniform(0, 0.2))
    elif velocity_kind == 'zero':
        velocity, spread = (0.0, 0.0, 0.0), 0.0
    else:
        velocity, spread = None, f32(rng.uniform(0, 0.2))
    ground_kind = rng.choice(['flat', 'flat', 'slope', 'none', 'zero'])
    if ground_kind == 'none':
        ground = None
    else:
        z = f32(position[2] - rng.uniform(0, 6))
        if ground_kind == 'flat':
            normal = (0.0, 0.0, 1.0)
        elif ground_kind == 'zero':
            normal = (f32(rng.uniform(-0.009, 0.009)), 0.0, f32(rng.uniform(-0.009, 0.009)))
        else:
            n = (rng.uniform(-0.5, 0.5), rng.uniform(-0.5, 0.5), 1.0)
            length = math.sqrt(sum(v * v for v in n))
            normal = tuple(f32(v / length) for v in n)
        ground = (z, normal)
    sparks = rng.choice([0, 1])
    draw_last = rng.choice([0, 0, 1])
    ambient = tuple(f32(rng.uniform(0, 1)) for _ in range(3))
    vision = int(rng.random() < 0.1)
    time_step = f32(rng.choice([1.0, 50.0 / 30.0, 50.0 / 30.0, rng.uniform(0.3, 3.0)]))
    seed = rng.randrange(1 << 32)

    # Memory: BreakInfo_t and its arrays, the geometry, atomic, frame, object, info, model.
    info = oracle.alloc(0x40)
    a_verts = oracle.alloc(12 * vertices)
    a_uvs = oracle.alloc(8 * vertices)
    a_colours = oracle.alloc(4 * vertices)
    a_tris = oracle.alloc(6 * triangles)
    a_tri_mats = oracle.alloc(2 * triangles)
    a_textures = oracle.alloc(4 * materials)
    a_props = oracle.alloc(12 * materials)
    for i, v in enumerate(verts):
        oracle.write(a_verts + 12 * i, '<3f', *v)
        oracle.write(a_uvs + 8 * i, '<2f', *uvs[i])
        oracle.write(a_colours + 4 * i, '<4B', *colours[i])
    for i, t in enumerate(tris):
        oracle.write(a_tris + 6 * i, '<3H', *t)
        oracle.write(a_tri_mats + 2 * i, '<H', tri_materials[i])
    for m in range(materials):
        texture = oracle.alloc(0x60)
        oracle.write(a_textures + 4 * m, '<I', texture)
        oracle.write(a_props + 12 * m, '<3f', *props[m])
    oracle.write(info, '<IHxxIIIHxxIIHxxIIII', rule, vertices, a_verts, a_uvs, a_colours, triangles, a_tris,
                 a_tri_mats, materials, a_textures, 0, 0, a_props)
    geometry = oracle.alloc(0x80)
    oracle.write(geometry + 0x40, '<I', info)
    atomic = oracle.alloc(0x80)
    frame = oracle.alloc(0x100)
    oracle.write(atomic, '<B', 1)
    oracle.write(atomic + 4, '<I', frame)
    oracle.write(atomic + 0x18, '<I', geometry)
    ltm = oracle.alloc(0x40)
    oracle.write(ltm, '<3fI3fI3fI3fI', *rows[0], 3, *rows[1], 0, *rows[2], 0, *position, 0)
    oracle.ltm = ltm
    matrix = oracle.alloc(0x48)
    oracle.write(matrix, '<3fI3fI3fI3fI', *rows[0], 0, *rows[1], 0, *rows[2], 0, *position, 0)
    obj_info = oracle.alloc(0x50)
    oracle.write(obj_info + 0x4C, '<B', sparks)
    obj = oracle.alloc(0x180)
    oracle.write(obj + 0x14, '<I', matrix)
    oracle.write(obj + 0x18, '<I', atomic)
    oracle.write(obj + 0x1C, '<I', draw_last << 14)
    oracle.write(obj + 0x22, '<h', MODEL)
    oracle.write(obj + 0x160, '<I', obj_info)
    col = oracle.alloc(0x30)
    oracle.write(col, '<3f3f', *box_min, *box_max)
    model = oracle.alloc(0x40)
    oracle.write(model + 0x14, '<I', col)
    oracle.write(MODEL_INFOS + 4 * MODEL, '<I', model)
    oracle.write(AMBIENT, '<3f', *ambient)
    oracle.write(AMBIENT_SCALED, '<3f', 32.0, 32.0, 32.0)
    v_address = 0
    if velocity is not None:
        v_address = oracle.alloc(12)
        oracle.write(v_address, '<3f', *velocity)
    oracle.vision = vision
    oracle.ground = ground
    oracle.state = seed
    breaker = oracle.alloc(0x20)

    oracle.call_this(INIT, breaker, obj, v_address, bits(spread), smashed)
    header = (f'case {index} {smashed} {materials} {vertices} {triangles} {rule} '
              f'{hexes([v for r in rows for v in r] + list(position))} {hexes(list(box_min) + list(box_max))} '
              f'{"-" if velocity is None else hexes(list(velocity))} {hexes([spread])} '
              f'{"none" if ground is None else hexes([ground[0], *ground[1]])} {sparks} {draw_last} '
              f'{hexes(list(ambient))} {vision} {hexes([time_step])} {seed:08x}')
    lines = [header,
             'verts ' + ' '.join(hexes(list(v)) for v in verts),
             'uvs ' + ' '.join(hexes(list(v)) for v in uvs),
             'colours ' + ' '.join('%02x%02x%02x%02x' % c for c in colours),
             'tris ' + ' '.join('%d,%d,%d,%d' % (*t, tri_materials[i]) for i, t in enumerate(tris)),
             'props ' + ' '.join(hexes(list(p)) for p in props)]
    lines.extend(oracle.events)
    oracle.events = []
    # The state after Init in full: object, groups and their triangles.
    smashed_after, active, sparks_after, draw_after = oracle.read(breaker, '<4B')
    count, groups, age = oracle.read(breaker + 4, '<iIi')
    ground_words = oracle.read(breaker + 0x10, '<4I')
    lines.append(f'init {active} {smashed_after} {sparks_after} {draw_after} {count} {age} '
                 + ' '.join(f'{w:08x}' for w in ground_words)
                 + ' ' + ' '.join(f'{w:08x}' for w in oracle.read(AMBIENT_SCALED, '<3I')))
    for g in range(count):
        base = groups + 0x74 * g
        words = group_words(oracle, base)
        tri_count, tri_base = oracle.read(base + 0x4E, '<HI')
        tri_text = []
        for t in range(tri_count):
            raw = oracle.read(tri_base + 0x48 * t, '<15I')
            col = oracle.read(tri_base + 0x48 * t + 0x3C, '<12B')
            tri_text.append(' '.join(f'{w:08x}' for w in raw) + ' '
                            + ''.join(f'{c:02x}' for k, c in enumerate(col) if k % 4 != 3))
        lines.append(f'group {g} ' + ' '.join(f'{w:08x}' for w in words) + f' {tri_count} | ' + ' | '.join(tri_text))
    frames = 0
    while frames < 400:
        active, = oracle.read(breaker + 1, '<B')
        if not active:
            break
        oracle.call_this(UPDATE, breaker, bits(time_step))
        words = object_words(oracle, breaker)
        line = f'frame {frames} {fnv(words):08x}'
        if frames in FULL_FRAMES:
            line += ' full ' + ' '.join(f'{w:08x}' for w in words)
        lines.append(line)
        lines.extend(oracle.events)
        oracle.events = []
        frames += 1
    lines.append(f'end {frames} {oracle.state:08x}')
    return '\n'.join(lines) + '\n', frames, count


def prepare(args):
    oracle = BreakOracle(args.exe)
    rng = random.Random(args.seed)
    total_frames = 0
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        for index in range(args.cases):
            text, frames, groups = make_case(oracle, rng, index)
            total_frames += frames
            out.write(text)
    identity = {'executable_sha256': hashlib.sha256(args.exe.read_bytes()).hexdigest(),
                'unicorn_version': UNICORN_VERSION, 'cases': args.cases, 'seed': args.seed,
                'frames': total_frames,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original BreakObject_c::Init and Update'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{args.cases} break objects, {total_frames} frames')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--cases', type=int, default=300)
    parser.add_argument('--seed', type=int, default=0x0B4EA4)
    prepare(parser.parse_args())
