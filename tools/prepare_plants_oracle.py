"""Run the 1.0 US procedural plants in Unicorn and write a fixture for tests/plants_comparison.cpp.

Executes, as original code (docs/notes/plants.ru.md):
  - CPlantMgr::ReloadConfig (0x5DD780) for the pools (CPlantSurfPropMgr::Initialise is a stub:
    the case writes generated surface properties straight into m_SurfPropTab);
  - CPlantMgr::Update (0x5DCFA0): CalculateWindBending, _ColEntityCache_Update with the world
    sectors, _ProcessEntryCollisionDataSections with CPlantLocTri::Add / Release,
    CPlantColEntEntry::AddEntry / ReleaseEntry and the matrix transforms (RenderWare's vector
    module set up by its own open);
  - CPlantMgr::Render (0x5DBAE0) with CGrassRenderer::AddTriPlant, CPPTriPlantBuffer::Flush and
    DrawTriPlants: every plant's frame matrix when the atomic is rendered.
The world (entities, their collision, the sector lists), rand / srand, CCamera::IsSphereVisible,
GetColModel, the model info type, SurfaceInfos_c::CreatesPlants / CreatesObjects, the
procedural objects (none are made), the memory manager, floor and the RenderWare frame and
material calls are Python stubs that answer from the case and record what is asked. Only
generated data is written; no executable bytes are stored.

Usage: python tools/prepare_plants_oracle.py <gta_sa.exe> <fixture.txt> [--seed N] [--cases N]
"""
import argparse
import math
from pathlib import Path
import random
import struct

import prepare_vehicle_damage_oracle as base
from prepare_vehicle_damage_oracle import f32, fmt_f, RETURN, STACK, HEAP
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_ECX, UC_X86_REG_ESP, UC_X86_REG_FPCW, UC_X86_REG_EIP, UC_X86_REG_EAX

STUBS = RETURN + 0x3000
ENGINE = 0x7000000
VECTOR_MODULE = 0x100
ALLOC_STUB = STUBS + 0x80
DOUBLE_VALUE = STUBS + 0x200
DOUBLE_THUNK = STUBS + 0x210
WORLD = 0x7100000
WORLD_SIZE = 0x1000000

TIME_MS, CURR_AREA, WIND, DN_BALANCE = 0xB7CB84, 0xB72914, 0xC812F0, 0x8D12C0
SCAN_CODE = 0xB7CD78
SECTORS = 0xB7D0B8
MODEL_INFOS = 0xA9B0C8
SURF_PTR, SURF_TAB, SURF_COUNT = 0xC38070, 0xC38338, 0xC39ED4
LOC_TRIS, LOC_TRI_SIZE = 0xC03A48, 0x54
ENTRIES, ENTRY_SIZE = 0xC08E48, 0x14
UNUSED_TRI, CLOSE_TRI, UNUSED_ENTRY, CLOSE_ENTRY = 0xC03984, 0xC03988, 0xC03998, 0xC0399C
WIND_BENDING, GRASS_TEXTURE = 0xC02DB8, 0xC02DC0
GRASS_TEXTURES = 0xC039E0
MIRROR = 0xB6F998

RELOAD, UPDATE, RENDER, SET_MODELS_TAB = 0x5DD780, 0x5DCFA0, 0x5DBAE0, 0x5DACC0


class Oracle(base.Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.uc.mem_map(ENGINE, 0x100000)
        self.uc.mem_map(WORLD, WORLD_SIZE)
        # fld qword [DOUBLE_VALUE]; ret: a stub's double result.
        self.uc.mem_write(DOUBLE_THUNK, bytes([0xDD, 0x05]) + struct.pack('<I', DOUBLE_VALUE) + bytes([0xC3]))
        handlers = {
            0x821B1E: self.rand,
            0x821B11: self.srand,
            0x8219F0: self.floor,
            0x5DD6C0: lambda uc: self.ret(uc, 1, 0),                 # CPlantSurfPropMgr::Initialise
            0x535300: lambda uc: self.ret(uc, self.colmodel_of[uc.reg_read(UC_X86_REG_ECX)], 0),
            0x571B70: lambda uc: self.ret(uc, 0, 4),
            0x571A00: lambda uc: self.ret(uc, 0, 4),
            0x72F420: self.malloc,
            0x72F430: lambda uc: self.ret(uc, 0, 0),
            0x55E9D0: lambda uc: self.ret(uc, int(self.case['plants'][self.arg(uc, 0) & 0xFF]), 4),
            0x55E9F0: lambda uc: self.ret(uc, int(self.case['objects'][self.arg(uc, 0) & 0xFF]), 4),
            0x5A3F20: lambda uc: self.ret(uc, 0, 4),                 # ProcObjectMan_c::ProcessTriangleAdded
            0x5A3F70: lambda uc: self.ret(uc, 0, 4),
            0x563470: lambda uc: self.ret(uc, 0, 0),
            STUBS + 0x10: self.model_type,
            STUBS + 0x40: lambda uc: self.ret(uc, 1, 0),             # RwRenderStateSet / Get
            ALLOC_STUB: self.malloc,
            0x49EA50: lambda uc: self.ret(uc, self.call_case['quality'], 0),
            0x420C40: self.sphere_visible,
            0x74C790: self.for_all_materials,
            0x7F0E30: self.frame_translate,
            0x7F18A0: lambda uc: self.ret(uc, self.arg(uc, 0), 0),
            STUBS + 0x60: self.atomic_render,
        }
        for address, handler in handlers.items():
            if address >= STUBS:
                self.uc.mem_write(address, b'\xC3')
            if address not in self.stubs:
                self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=address, end=address)
            self.stubs[address] = handler
        self.write(0xC97B24, '<I', ENGINE)
        self.write(0xC97934, '<I', VECTOR_MODULE)
        self.write(ENGINE + 0x134, '<I', ALLOC_STUB)
        self.write(ENGINE + 0x20, '<I', STUBS + 0x40)
        self.write(ENGINE + 0x24, '<I', STUBS + 0x40)
        self.world_top = WORLD
        self.call(0x7EDE90, 0, VECTOR_MODULE)
        self.write(0xB72920, '<I', self.walloc(0x48))
        self.vector_top = self.world_top

    # --- plumbing ---
    def walloc(self, size):
        address = self.world_top
        self.uc.mem_write(address, bytes(size))
        self.world_top += (size + 15) & ~15
        if self.world_top >= WORLD + WORLD_SIZE:
            raise RuntimeError('world memory exhausted')
        return address

    def call(self, address, *args, ecx=None):
        self.write(STACK, '<' + 'I' * (len(args) + 1), RETURN, *args)
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        if ecx is not None:
            self.uc.reg_write(UC_X86_REG_ECX, ecx)
        self.uc.emu_start(address, RETURN, count=500_000_000)
        if self.uc.reg_read(UC_X86_REG_EIP) != RETURN:
            raise RuntimeError(f'{address:x} did not return')

    def rand(self, uc):
        self.state = (self.state * 214013 + 2531011) & 0xFFFFFFFF
        self.ret(uc, (self.state >> 16) & 0x7FFF, 0)

    def srand(self, uc):
        self.state = self.arg(uc, 0)
        self.ret(uc, 0, 0)

    def floor(self, uc):
        sp = uc.reg_read(UC_X86_REG_ESP)
        value, = struct.unpack('<d', uc.mem_read(sp + 4, 8))
        self.uc.mem_write(DOUBLE_VALUE, struct.pack('<d', float(math.floor(value))))
        uc.reg_write(UC_X86_REG_EIP, DOUBLE_THUNK)

    def malloc(self, uc):
        size = self.arg(uc, 0)
        self.ret(uc, self.walloc(max(size, 4)), 0)

    def model_type(self, uc):
        mi = uc.reg_read(UC_X86_REG_ECX)
        self.ret(uc, self.mi_type[mi], 0)

    def sphere_visible(self, uc):
        answer = self.visible.pop(0) if self.visible else 1
        self.visible_asked += 1
        self.ret(uc, answer, 0xC)

    def for_all_materials(self, uc):
        colour = self.read(self.arg(uc, 2), '<4B')
        texture, = self.read(GRASS_TEXTURE, '<I')
        self.material = (colour, texture)
        self.ret(uc, self.arg(uc, 0), 0)

    def frame_translate(self, uc):
        frame = self.arg(uc, 0)
        pos = self.read(self.arg(uc, 1), '<3f')
        m = frame + 0x10
        self.write(m, '<3fI', 1.0, 0.0, 0.0, 0)
        self.write(m + 0x10, '<3fI', 0.0, 1.0, 0.0, 0)
        self.write(m + 0x20, '<3fI', 0.0, 0.0, 1.0, 0)
        self.write(m + 0x30, '<3fI', *pos, 0)
        self.ret(uc, frame, 0)

    def atomic_render(self, uc):
        atomic = self.arg(uc, 0)
        model = self.atomics.index(atomic)
        frame, = self.read(atomic + 4, '<I')
        m = frame + 0x10
        right = self.read(m, '<3f')
        up = self.read(m + 0x10, '<3f')
        at = self.read(m + 0x20, '<3f')
        pos = self.read(m + 0x30, '<3f')
        colour, texture = self.material
        self.plants.append((model, texture, pos, right, up, at, colour))
        self.ret(uc, atomic, 0)

    # --- a case ---
    def setup(self, case):
        self.case = case
        self.world_top = self.vector_top
        self.state = case['seed']
        self.uc.mem_write(SECTORS, bytes(120 * 120 * 8))
        self.write(SCAN_CODE, '<h', 1)
        self.write(MIRROR, '<B', 0)
        # Surface properties.
        self.uc.mem_write(SURF_PTR, bytes(0xB2 * 4))
        self.uc.mem_write(SURF_TAB, bytes(57 * 0x7C))
        for k, (surface, prop) in enumerate(case['props']):
            a = SURF_TAB + k * 0x7C
            self.write(SURF_PTR + 4 * surface, '<I', a)
            self.write(a, '<H', prop['slot'])
            for j, p in enumerate(prop['plants']):
                b = a + 4 + 0x28 * j
                self.write(b, '<HH4BBB', p['model'], p['uv'], p['r'], p['g'], p['b'], p['a'], p['i'], p['iv'])
                self.write(b + 0xC, '<7f', p['sxy'], p['sz'], p['svxy'], p['svz'], p['density'], p['ws'], p['wv'])
        self.write(SURF_COUNT, '<i', len(case['props']))
        self.call(RELOAD)
        # Plant models: four atomics with a frame each, all slots on the same tab (0xC039F0).
        self.atomics = []
        stub_render = STUBS + 0x60
        tab = self.walloc(16)
        for m in range(4):
            atomic = self.walloc(0x70)
            frame = self.walloc(0x60)
            self.write(atomic + 4, '<I', frame)
            self.write(atomic + 0x18, '<I', self.walloc(0x60))
            self.write(atomic + 0x48, '<I', stub_render)
            self.atomics.append(atomic)
        self.write(tab, '<4I', *self.atomics)
        for slot in range(4):
            self.call(SET_MODELS_TAB, slot, tab)
        # CPlantMgr::Initialise: CGrassRenderer::SetCloseFarAlphaDist(3.0, 60.0) (0x5DABE0).
        self.call(0x5DABE0, struct.unpack('<I', struct.pack('<f', 3.0))[0], struct.unpack('<I', struct.pack('<f', 60.0))[0])
        textures = self.walloc(0x20)
        self.write(textures, '<8I', *[0x7700 + k for k in range(8)])
        self.write(GRASS_TEXTURES, '<4I', textures, textures + 16, textures, textures + 16)
        self.write(0xC02DE8, '<I', 0)          # gTriPlantBuf count
        # nUpdateEntCache (0xC09171): the full entity scan runs when it reaches a multiple of 32.
        self.write(0xC09171, '<B', case['entCache'])
        self.write(0xC09170, '<B', 0)
        # CalculateWindBending's once-only rand (0xC0916C bit 0, the seed at 0xC09168).
        self.write(0xC0916C, '<I', 0)
        self.write(0xC09168, '<H', 0)
        # Entities.
        self.colmodel_of = {}
        self.mi_type = {}
        self.entity_address = {}
        for e in case['entities']:
            self.make_entity(e)
        self.sector_nodes = {}
        for (x, y), ids in case['sectors'].items():
            head = 0
            for ident in reversed(ids):
                node = self.walloc(8)
                self.write(node, '<2I', self.entity_address[ident], head)
                head = node
            self.write(SECTORS + (y * 120 + x) * 8, '<I', head)

    def make_entity(self, e):
        col = e['col']
        verts = self.walloc(6 * len(col['verts']) + 2)
        for i, v in enumerate(col['verts']):
            self.write(verts + 6 * i, '<3h', *v)
        groups = col['groups']
        block = self.walloc(28 * len(groups) + 4 + 8 * len(col['tris']))
        for i, g in enumerate(groups):
            self.write(block + 28 * i, '<6f2H', *g['min'], *g['max'], g['first'], g['last'])
        tris = block + 28 * len(groups) + 4
        self.write(tris - 4, '<I', len(groups))
        for i, t in enumerate(col['tris']):
            self.write(tris + 8 * i, '<3H2B', *t)
        data = self.walloc(0x30)
        self.write(data, '<3hBB', 0, 0, len(col['tris']), 0, 2 if groups else 0)
        self.write(data + 0x14, '<2I', verts, tris)
        colmodel = self.walloc(0x30)
        self.write(colmodel, '<6f4f', *col['boxMin'], *col['boxMax'], *col['centre'], col['radius'])
        self.write(colmodel + 0x2C, '<I', data)
        matrix = self.walloc(0x48)
        m = e['matrix']
        self.write(matrix, '<4f4f4f4f', *m[0], 0, *m[1], 0, *m[2], 0, *m[3], 0)
        entity = self.walloc(0x40)
        self.write(entity + 0x14, '<I', matrix)
        self.write(entity + 0x1C, '<I', 0x4000000 if e['proc'] else 0)
        self.write(entity + 0x22, '<h', 100 + e['id'])
        self.write(entity + 0x2F, '<B', e['area'])
        vtable = self.walloc(0x20)
        self.write(vtable + 0x10, '<I', STUBS + 0x10)
        mi = self.walloc(0x40)
        self.write(mi, '<I', vtable)
        self.write(mi + 0x13, '<B', 2 if e['friendly'] else 0)
        self.mi_type[mi] = e['type']
        self.write(MODEL_INFOS + 4 * (100 + e['id']), '<I', mi)
        self.colmodel_of[entity] = colmodel
        self.entity_address[e['id']] = entity

    def delete(self, ident):
        """CWorld::Remove and delete: the sector lists lose it, the plant cache's reference is cleared."""
        address = self.entity_address[ident]
        for k in range(40):
            e = ENTRIES + k * ENTRY_SIZE
            if self.read(e, '<I')[0] == address:
                self.write(e, '<I', 0)
        for (x, y) in self.case['sectors']:
            slot = SECTORS + (y * 120 + x) * 8
            prev, node = slot, self.read(slot, '<I')[0]
            while node:
                item, nxt = self.read(node, '<2I')
                if item == address:
                    self.write(prev, '<I', nxt)
                else:
                    prev = node + 4
                node = nxt

    def tri_index(self, address):
        return -1 if address == 0 else (address - LOC_TRIS) // LOC_TRI_SIZE

    def entry_index(self, address):
        return -1 if address == 0 else (address - ENTRIES) // ENTRY_SIZE

    def dump(self):
        unused = self.tri_index(self.read(UNUSED_TRI, '<I')[0])
        heads = [self.tri_index(h) for h in self.read(CLOSE_TRI, '<4I')]
        lists = []
        for head in heads:
            items = []
            t = head
            while t >= 0:
                a = LOC_TRIS + t * LOC_TRI_SIZE
                v = self.read(a, '<13f')
                seeds = self.read(a + 0x34, '<3f')
                counts = self.read(a + 0x40, '<3H')
                surface, lighting, flags = self.read(a + 0x46, '<3B')
                nxt, prv = self.read(a + 0x4C, '<2I')
                items.append((t, v, seeds, counts, surface, lighting, flags & 7, self.tri_index(prv)))
                t = self.tri_index(nxt)
            lists.append(items)
        address_ids = {v: k for k, v in self.entity_address.items()}
        entries = []
        e = self.entry_index(self.read(CLOSE_ENTRY, '<I')[0])
        while e >= 0:
            a = ENTRIES + e * ENTRY_SIZE
            entity, objects = self.read(a, '<2I')
            count, = self.read(a + 8, '<H')
            nxt, = self.read(a + 0xC, '<I')
            tris = [self.tri_index(x) for x in self.read(objects, f'<{count}I')] if count else []
            entries.append((e, address_ids.get(entity, -1), count, tris))
            e = self.entry_index(nxt)
        unused_entry = self.entry_index(self.read(UNUSED_ENTRY, '<I')[0])
        return {'wind': self.read(WIND_BENDING, '<f')[0], 'unused': unused, 'heads': heads, 'lists': lists,
                'entries': entries, 'unusedEntry': unused_entry}

    def step(self, call):
        self.call_case = call
        for ident in call['delete']:
            self.delete(ident)
        self.write(TIME_MS, '<I', call['time'])
        self.write(WIND, '<f', call['wind'])
        self.write(CURR_AREA, '<i', call['area'])
        self.write(DN_BALANCE, '<f', call['dn'])
        camera = self.walloc(12)
        self.write(camera, '<3f', *call['cam'])
        self.call(UPDATE, camera)
        state = self.dump()
        self.visible = list(call['visible'])
        self.visible_asked = 0
        self.plants = []
        self.material = None
        self.call(RENDER)
        state['visibleAsked'] = self.visible_asked
        state['plants'] = self.plants
        probe = self.state
        probe = (probe * 214013 + 2531011) & 0xFFFFFFFF
        state['nextRand'] = (probe >> 16) & 0x7FFF
        return state


# --- case generation ---

def f32v(v):
    return tuple(f32(x) for x in v)


def random_props(rng, surfaces):
    props = []
    for surface in surfaces:
        plants = []
        for _ in range(3):
            plants.append({
                'model': rng.choice([0, 1, 2, 3, 0xFFFF]) if rng.random() < 0.9 else 0xFFFF,
                'uv': rng.randrange(0, 4), 'r': rng.randrange(256), 'g': rng.randrange(256), 'b': rng.randrange(256),
                'a': rng.choice([255, rng.randrange(256)]), 'i': rng.choice([255, rng.randrange(256)]),
                'iv': rng.randrange(256),
                'sxy': f32(rng.choice([0.5, 1.5, rng.uniform(0.1, 4)])), 'sz': f32(rng.choice([0.11, 0.6, rng.uniform(0.1, 3)])),
                'svxy': f32(rng.uniform(0, 2)), 'svz': f32(rng.uniform(0, 1)),
                'density': f32(rng.choice([0.0, 0.01, 0.1, 0.18, 0.3, rng.uniform(0, 0.6)])),
                'ws': f32(rng.choice([1.0, 5.0, rng.uniform(0, 6)])), 'wv': f32(rng.choice([0.0, 1.0, 3.0, rng.uniform(0, 6)])),
            })
        props.append((surface, {'slot': rng.randrange(0, 4), 'plants': plants}))
    return props


def random_matrix(rng, position):
    a = rng.uniform(-math.pi, math.pi)
    c, s = math.cos(a), math.sin(a)
    if rng.random() < 0.7:
        return (f32v((c, s, 0)), f32v((-s, c, 0)), f32v((0, 0, 1)), f32v(position))
    t = rng.uniform(-0.3, 0.3)
    up = (0.0, math.sin(t), math.cos(t))
    fwd = (-s * math.cos(t), c * math.cos(t), -math.sin(t))
    return (f32v((c, s, 0)), f32v(fwd), f32v(up), f32v(position))


def random_col(rng, surfaces):
    span = rng.choice([10, 30, 60])
    nverts = rng.randrange(4, 40)
    verts = [tuple(rng.randrange(-span * 128, span * 128) if k < 2 else rng.randrange(-5 * 128, 5 * 128)
                   for k in range(3)) for _ in range(nverts)]
    ntris = rng.randrange(1, 60)
    tris = []
    for _ in range(ntris):
        a, b, c = rng.sample(range(nverts), 3)
        tris.append((a, b, c, rng.choice(surfaces), rng.randrange(256)))
    pts = [(v[0] / 128, v[1] / 128, v[2] / 128) for v in verts]
    lo = tuple(min(p[k] for p in pts) for k in range(3))
    hi = tuple(max(p[k] for p in pts) for k in range(3))
    centre = tuple((lo[k] + hi[k]) / 2 for k in range(3))
    radius = math.sqrt(sum((hi[k] - centre[k]) ** 2 for k in range(3)))
    groups = []
    if ntris > 8 and rng.random() < 0.4:
        first = 0
        while first < ntris:
            last = min(ntris - 1, first + rng.randrange(2, 10))
            used = [pts[i] for t in tris[first:last + 1] for i in t[:3]]
            glo = tuple(min(p[k] for p in used) for k in range(3))
            ghi = tuple(max(p[k] for p in used) for k in range(3))
            groups.append({'min': f32v(glo), 'max': f32v(ghi), 'first': first, 'last': last})
            first = last + 1
    return {'verts': verts, 'tris': tris, 'groups': groups, 'boxMin': f32v(lo), 'boxMax': f32v(hi),
            'centre': f32v(centre), 'radius': f32(radius)}


def make_case(rng, seed):
    surfaces = rng.sample(range(1, 178), 10)
    plants = [False] * 256
    objects = [False] * 256
    for s in surfaces:
        plants[s] = rng.random() < 0.7
        objects[s] = rng.random() < 0.3
    prop_surfaces = [s for s in surfaces if plants[s] or rng.random() < 0.3]
    props = random_props(rng, prop_surfaces)
    centre = (rng.uniform(-2500, 2500), rng.uniform(-2500, 2500), rng.uniform(0, 50))
    entities = []
    sectors = {}
    for ident in range(rng.randrange(5, 40)):
        reach = 80 if rng.random() < 0.5 else 380
        pos = (centre[0] + rng.uniform(-reach, reach), centre[1] + rng.uniform(-reach, reach), centre[2] + rng.uniform(-3, 3))
        col = random_col(rng, surfaces + [rng.randrange(1, 178)])
        e = {'id': ident, 'area': rng.choice([0, 0, 0, 0, 13, 1]), 'proc': rng.random() < 0.05,
             'friendly': rng.random() < 0.85, 'type': 1 if rng.random() < 0.9 else 3,
             'matrix': random_matrix(rng, pos), 'col': col}
        entities.append(e)
        # The sectors of its bound rectangle (with an occasional extra one).
        sx = int(math.floor(pos[0] / 50 + 60))
        sy = int(math.floor(pos[1] / 50 + 60))
        r = int(col['radius'] / 50) + 1
        for x in range(max(0, sx - r), min(119, sx + r) + 1):
            for y in range(max(0, sy - r), min(119, sy + r) + 1):
                if rng.random() < 0.8 or (x == sx and y == sy):
                    sectors.setdefault((x, y), []).insert(0, ident)
    calls = []
    cam = centre
    alive = [e['id'] for e in entities]
    time = rng.randrange(0, 1 << 30)
    for _ in range(rng.randrange(20, 45)):
        if rng.random() < 0.5:
            cam = (cam[0] + rng.uniform(-15, 15), cam[1] + rng.uniform(-15, 15), centre[2] + rng.uniform(0, 4))
        if rng.random() < 0.05:
            cam = (centre[0] + rng.uniform(-200, 200), centre[1] + rng.uniform(-200, 200), centre[2])
        delete = []
        if alive and rng.random() < 0.05:
            delete.append(alive.pop(rng.randrange(len(alive))))
        time = (time + rng.choice([33, 34, 16, rng.randrange(0, 2000)])) & 0xFFFFFFFF
        calls.append({'cam': f32v(cam), 'time': time, 'wind': f32(rng.choice([0.0, 0.25, 0.5, 1.0, rng.uniform(0, 2)])),
                      'area': rng.choice([0, 0, 0, 0, 1]), 'dn': f32(rng.choice([0.0, 1.0, rng.uniform(0, 1)])),
                      'quality': rng.choice([2, 2, 3, 1, 0]), 'delete': delete,
                      'visible': [int(rng.random() < 0.85) for _ in range(800)]})
    return {'seed': seed, 'entCache': rng.choice([31, 31, 31, 12]), 'plants': plants, 'objects': objects, 'props': props, 'entities': entities,
            'sectors': sectors}, calls


# --- output ---

def h(v):
    return fmt_f(v)


def vec(v):
    return ' '.join(fmt_f(x) for x in v)


def write_case(out, n, case):
    flags = ' '.join(f'{s} {int(case["plants"][s])} {int(case["objects"][s])}' for s in range(256)
                     if case['plants'][s] or case['objects'][s])
    out.write(f'case {n} {case["seed"]} {case["entCache"]} {sum(1 for s in range(256) if case["plants"][s] or case["objects"][s])} {flags}\n')
    for surface, prop in case['props']:
        words = [str(surface), str(prop['slot'])]
        for p in prop['plants']:
            words += [str(p[k]) for k in ('model', 'uv', 'r', 'g', 'b', 'a', 'i', 'iv')]
            words += [h(p[k]) for k in ('sxy', 'sz', 'svxy', 'svz', 'density', 'ws', 'wv')]
        out.write('prop ' + ' '.join(words) + '\n')
    for e in case['entities']:
        col = e['col']
        words = [str(e['id']), str(e['area']), str(int(e['proc'])), str(int(e['friendly'] and e['type'] == 1))]
        words += [vec(row) for row in e['matrix']]
        words += [vec(col['boxMin']), vec(col['boxMax']), vec(col['centre']), h(col['radius'])]
        words.append(str(len(col['verts'])))
        words += [f'{v[0]} {v[1]} {v[2]}' for v in col['verts']]
        words.append(str(len(col['tris'])))
        words += [' '.join(str(x) for x in t) for t in col['tris']]
        words.append(str(len(col['groups'])))
        words += [f"{vec(g['min'])} {vec(g['max'])} {g['first']} {g['last']}" for g in col['groups']]
        out.write('entity ' + ' '.join(words) + '\n')
    for (x, y), ids in sorted(case['sectors'].items()):
        out.write(f'sector {x} {y} {len(ids)} ' + ' '.join(str(i) for i in ids) + '\n')


def write_step(out, call, s):
    words = ['step', vec(call['cam']), str(call['time']), h(call['wind']), str(call['area']), h(call['dn']),
             str(call['quality']), str(len(call['delete']))] + [str(d) for d in call['delete']]
    words += [str(len(call['visible']))] + [str(v) for v in call['visible']]
    words += ['=', h(s['wind']), str(s['unused'])] + [str(x) for x in s['heads']]
    for items in s['lists']:
        words.append(str(len(items)))
        for t, v, seeds, counts, surface, lighting, flags, prv in items:
            words += [str(t), vec(v), vec(seeds), ' '.join(str(c) for c in counts), str(surface), str(lighting),
                      str(flags), str(prv)]
    words += [str(s['unusedEntry']), str(len(s['entries']))]
    for e, ident, count, tris in s['entries']:
        words += [str(e), str(ident), str(count)] + [str(t) for t in tris]
    words += ['|', str(s['visibleAsked']), str(len(s['plants']))]
    for model, texture, pos, right, up, at, colour in s['plants']:
        words += [str(model), str(texture - 0x7700), vec(pos), vec(right), vec(up), vec(at)] + [str(c) for c in colour]
    words.append(str(s['nextRand']))
    out.write(' '.join(words) + '\n')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--seed', type=int, default=20261117)
    parser.add_argument('--cases', type=int, default=8)
    args = parser.parse_args()
    oracle = Oracle(args.exe)
    rng = random.Random(args.seed)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    steps = plants = 0
    with args.fixture.open('w', newline='\n') as out:
        out.write(f'# plants oracle: exe sha256 {base.EXE_HASH}, unicorn {UNICORN_VERSION}, seed {args.seed}\n')
        for n in range(args.cases):
            case, calls = make_case(rng, rng.randrange(0, 1 << 32))
            oracle.setup(case)
            write_case(out, n, case)
            for call in calls:
                s = oracle.step(call)
                write_step(out, call, s)
                steps += 1
                plants += len(s['plants'])
    print(f'plants oracle: {args.cases} cases, {steps} steps, {plants} plants -> {args.fixture}')


if __name__ == '__main__':
    main()
