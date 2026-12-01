"""Run CJ's body builder of the player's gta_sa.exe 1.0 US in Unicorn on the player's own
converted clothes (content/clothes) and write a fixture for tests/clothes_comparison.cpp.

Usage: prepare_clothes_oracle.py <exe> <content> <fixture>

What runs unmodified (x87 PC=24 through FPCW 0x7F): CClothes::Init (0x5A80D0) with
LoadClothesFile (0x5A7B30) on data/clothes.dat, CClothesBuilder::CreateSkinnedClump
(0x5A69D0) with everything of the builder it calls (PreprocessClothesDesc, the blend ratios,
ConstructTextures and the texture blends, ConstructGeometryArray, BlendGeometry,
StoreBoneArray, ConstructGeometryAndSkinArrays, BuildBoneIndexConversionTable),
RwV3dNormalize with the tables the RenderWare vector module builds in RwEngineStart (run with
FPCW 0x7F: the Direct3D device already set single precision), RwTexDictionary list and
lookup functions, RpHAnimIDGetIndex, _ftol, CKeyGen and CStats::GetStatValue.
Host services replace streaming and the player.img directory, RpGeometry/RpSkin/RpClump/
RwFrame/RwRaster/RwTexture creation (plain memory in the engine's layout), raster locks and
CTimer suspension. Each clothing glb is read the way the Resource System loader builds its
DFF clump (src/clothes/clothes_mesh.cpp, clothes_skeleton.cpp: _VERTEX_ID order, joints by
depth-first node order, GTA axes); textures are decoded PNGs in raster byte order (B, G, R,
A; alpha 255 without an alpha channel). Only generated fixture files are written; no
executable bytes or game data.
Needs unicorn and capstone; the portable C++ build does not depend on either package.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random
import struct
import zlib

from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import (UC_X86_REG_EAX, UC_X86_REG_EBX, UC_X86_REG_ECX, UC_X86_REG_EDI,
                               UC_X86_REG_EIP, UC_X86_REG_ESI, UC_X86_REG_ESP, UC_X86_REG_FPCW)

from surfaces_handling_oracle import Oracle

CREATE_SKINNED_CLUMP = 0x5A69D0
CLOTHES_INIT = 0x5A80D0
PREPROCESS = 0x5A44C0
RATIOS = 0x5A42B0
MOTION_GROUP = 0x5A7FB0
NORMALIZE = 0x7ED9B0
VECTOR_OPEN = 0x7EDE90
UPPERCASE_KEY = 0x53CF30
PLAYER_CLOTHES = 0xBC1C78
STATS_FLOAT = 0xB79380
ENGINE_POINTER = 0xC97B24
MODEL_INFOS = 0xA9B0C8
TXD_POOL_POINTER = 0xC8800C
RULE_COUNT = 0xBC12FC
RULES = 0xBC1300

HEAP = 0x5000000
HEAP_SIZE = 0x6000000
STUBS = 0x4F00000            # host-service code and small objects
ENGINE = 0x4F10000
FAKE_MALLOC = STUBS + 0x10
TRAMPOLINE = STUBS + 0x100
DESC = STUBS + 0x1000
BONES_CLUMP, PLAYER_ATOMIC, PLAYER_GEOMETRY, PLAYER_SKIN, PLAYER_HIERARCHY, PLAYER_ANIM = (
    STUBS + 0x2000, STUBS + 0x2100, STUBS + 0x2200, STUBS + 0x2300, STUBS + 0x2400, STUBS + 0x2500)
PLAYER_NODES = STUBS + 0x2600
PLAYER_MATRICES = STUBS + 0x3000
DICTIONARY = STUBS + 0x4000
POOL = STUBS + 0x5000
POOL_SLOTS = 256
MODEL_INFO_BLOCK = STUBS + 0x8000
STOCK_BONES = [0, 1, 2, 3, 4, 5, 8, 6, 7, 31, 32, 33, 34, 35, 36, 21, 22, 23, 24, 25, 26, 302, 301,
               201, 41, 42, 43, 44, 51, 52, 53, 54]


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


def fbits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def uppercase_key(name):
    key = 0xFFFFFFFF
    for ch in name.encode('ascii'):
        if 0x61 <= ch <= 0x7A:
            ch -= 0x20
        entry = (key ^ ch) & 0xFF
        for _ in range(8):
            entry = (entry >> 1) ^ 0xEDB88320 if entry & 1 else entry >> 1
        key = (key >> 8) ^ entry
    return key


def fnv64(data):
    value = 0xCBF29CE484222325
    for byte in data:
        value = ((value ^ byte) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return value


# --- the host's view of content/clothes -------------------------------------------------------

def read_glb(path):
    data = Path(path).read_bytes()
    offset, document, binary = 12, None, b''
    while offset + 8 <= len(data):
        length, kind = struct.unpack_from('<II', data, offset)
        chunk = data[offset + 8:offset + 8 + length]
        if kind == 0x4E4F534A:
            document = json.loads(chunk)
        elif kind == 0x004E4942:
            binary = chunk
        offset += 8 + length
    return document, binary


COMPONENTS = {5120: ('b', 1), 5121: ('B', 1), 5122: ('h', 2), 5123: ('H', 2), 5125: ('I', 4), 5126: ('f', 4)}
WIDTHS = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}


def accessor(document, binary, index):
    a = document['accessors'][index]
    if a.get('normalized') or 'sparse' in a:
        raise NotImplementedError('normalized or sparse accessors are not read')
    code, size = COMPONENTS[a['componentType']]
    width = WIDTHS[a['type']]
    view = document['bufferViews'][a['bufferView']]
    start = view.get('byteOffset', 0) + a.get('byteOffset', 0)
    stride = view.get('byteStride', size * width)
    return [list(struct.unpack_from('<%d%s' % (width, code), binary, start + k * stride))
            for k in range(a['count'])]


def gta(v):
    return [v[0], -v[2], v[1]]


def gtasa(item):
    return (item.get('extras') or {}).get('gtasa', {})


def read_item(path):
    """A clothing glb as the loader's three shapes (clothes_mesh.cpp, clothes_skeleton.cpp)."""
    document, binary = read_glb(path)
    nodes = document['nodes']
    parent = {}
    for index, node in enumerate(nodes):
        for child in node.get('children', []):
            parent[child] = index
    shapes = {}
    for index, node in enumerate(nodes):
        shape = gtasa(node).get('bodyShape')
        if shape:
            shapes[shape] = node
    skin = document['skins'][shapes['normal']['skin']]
    joints = skin['joints']
    parents = []
    for joint in joints:
        p, found = parent.get(joint), -1
        while p is not None and found < 0:
            if p in joints:
                found = joints.index(p)
            p = parent.get(p)
        parents.append(found)
    if parents.count(-1) != 1:
        raise ValueError(f'{path}: the joints form {parents.count(-1)} trees')
    order, stack = [], [parents.index(-1)]
    while stack:
        joint = stack.pop()
        order.append(joint)
        for child in range(len(parents) - 1, -1, -1):
            if parents[child] == joint:
                stack.append(child)
    joint_nodes = [joints[j] for j in order]
    bone_ids = [gtasa(nodes[n])['boneId'] for n in joint_nodes]
    if skin.get('inverseBindMatrices') is not None:
        # The loader moves meshes bound outside the joints' rest space; converter output is not.
        pass
    meshes = []
    for name in ('normal', 'fat', 'ripped'):
        node = shapes[name]
        node_joints = document['skins'][node['skin']]['joints']
        joint_to_node = [joint_nodes.index(j) for j in node_joints]
        mesh = document['meshes'][node['mesh']]
        positions, normals, uvs, bones, weights, ids, triangles = [], [], [], [], [], [], []
        shared = {}
        for primitive in mesh['primitives']:
            if primitive.get('mode', 4) != 4:
                raise NotImplementedError('only triangle lists are read')
            at = primitive['attributes']
            key = tuple(at.get(k) for k in ('POSITION', 'NORMAL', 'TEXCOORD_0', 'TEXCOORD_1', 'JOINTS_0',
                                            'WEIGHTS_0', '_VERTEX_ID'))
            if key in shared:
                base = shared[key]
                count = len(accessor(document, binary, at['POSITION']))
            else:
                base = len(positions)
                shared[key] = base
                pos = accessor(document, binary, at['POSITION'])
                count = len(pos)
                positions += [gta(v) for v in pos]
                normals += [gta(v) for v in accessor(document, binary, at['NORMAL'])]
                uvs += accessor(document, binary, at['TEXCOORD_0'])
                bones += accessor(document, binary, at['JOINTS_0'])
                weights += accessor(document, binary, at['WEIGHTS_0'])
                if '_VERTEX_ID' in at:
                    ids += [int(v[0]) if v[0] >= 0 else 0xFFFFFFFF
                            for v in accessor(document, binary, at['_VERTEX_ID'])]
            indices = ([v[0] for v in accessor(document, binary, primitive['indices'])]
                       if 'indices' in primitive else list(range(count)))
            for i in range(0, len(indices) - 2, 3):
                tri = indices[i:i + 3]
                if all(v < count for v in tri):
                    triangles.append([base + v for v in tri])
        if ids:
            total = max(ids) + 1
            first = [None] * total
            for i, vid in enumerate(ids):
                if first[vid] is None:
                    first[vid] = i
            if None in first:
                raise ValueError(f'{path}: a _VERTEX_ID is missing')
            positions = [positions[i] for i in first]
            normals = [normals[i] for i in first]
            uvs = [uvs[i] for i in first]
            bones = [bones[i] for i in first]
            weights = [weights[i] for i in first]
            triangles = [[ids[v] for v in tri] for tri in triangles]
        bones = [[joint_to_node[j] for j in b] for b in bones]
        meshes.append({'positions': [[f32(c) for c in v] for v in positions],
                       'normals': [[f32(c) for c in v] for v in normals],
                       'uvs': [[f32(c) for c in v] for v in uvs], 'bones': bones,
                       'weights': [[f32(c) for c in v] for v in weights], 'triangles': triangles})
    return {'boneIds': bone_ids, 'shapes': meshes}


def read_png(path):
    data = Path(path).read_bytes()
    if data[:8] != b'\x89PNG\r\n\x1a\n':
        raise ValueError(f'{path}: not a PNG')
    at, idat, header = 8, b'', None
    while at < len(data):
        length, kind = struct.unpack_from('>I4s', data, at)
        body = data[at + 8:at + 8 + length]
        if kind == b'IHDR':
            header = struct.unpack('>IIBBBBB', body)
        elif kind == b'IDAT':
            idat += body
        at += 12 + length
    width, height, depth, colour, _, _, interlace = header
    if depth != 8 or colour not in (2, 6) or interlace:
        raise NotImplementedError(f'{path}: only 8-bit RGB/RGBA non-interlaced PNGs are read')
    channels = 3 if colour == 2 else 4
    raw = zlib.decompress(idat)
    stride = width * channels
    rows, previous, at = [], bytearray(stride), 0
    for _ in range(height):
        kind, line = raw[at], bytearray(raw[at + 1:at + 1 + stride])
        at += 1 + stride
        for i in range(stride):
            a = line[i - channels] if i >= channels else 0
            b = previous[i]
            c = previous[i - channels] if i >= channels else 0
            if kind == 1:
                line[i] = (line[i] + a) & 0xFF
            elif kind == 2:
                line[i] = (line[i] + b) & 0xFF
            elif kind == 3:
                line[i] = (line[i] + ((a + b) >> 1)) & 0xFF
            elif kind == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 0xFF
        rows.append(line)
        previous = line
    bgra = bytearray(width * height * 4)
    for y, line in enumerate(rows):
        for x in range(width):
            s, d = x * channels, (y * width + x) * 4
            bgra[d:d + 4] = bytes((line[s + 2], line[s + 1], line[s], line[s + 3] if channels == 4 else 255))
    return width, height, bytes(bgra)


def read_dictionary(folder):
    """A clothes texture dictionary in RwTexDictionary iteration order: the loader writes the
    files in descending name order and RenderWare puts each texture it reads first."""
    textures = []
    for png in sorted(folder.glob('*.png'), key=lambda p: p.name):
        width, height, bgra = read_png(png)
        textures.append({'name': png.stem, 'width': width, 'height': height, 'bgra': bgra})
    return textures


# --- the emulator ---------------------------------------------------------------------------

class ClothesOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.uc.mem_map(STUBS, 0x100000)
        self.uc.mem_map(HEAP, HEAP_SIZE)
        self.uc.mem_write(TRAMPOLINE, b'\xc3')
        self.top = HEAP
        self.atomics = {}       # clump -> [(atomic, frame name)]
        self.skins = {}         # geometry -> skin, skin -> (indices, weights)
        self.hierarchies = {}   # atomic -> hierarchy
        self.created = []       # RpGeometryCreate results
        self.triangle_materials = {}
        self.material_slots = {}
        self.skin_created = None
        self.txd_slots = 0
        self.library = {}       # dictionary key -> list of textures
        self.handlers = {}
        services = {
            0x5322F0: self.ret(0, pops=2), 0x532350: self.ret(1, pops=1), 0x53CF70: self.ret(0),
            0x5324D0: self.find_item, 0x40A080: self.ret(0), 0x40EA10: self.ret(0), 0x40E3A0: self.ret(0),
            0x4089A0: self.ret(0), 0x5A41C0: self.ret(0), 0x407610: self.ret(0), 0x5A4220: self.request_texture,
            0x749B70: self.for_all_atomics, 0x7C7550: self.lookup(self.skins), 0x7C7800: self.skin_part(0),
            0x7C77F0: self.skin_part(1), 0x7C7540: self.lookup(self.hierarchies), 0x74C7D0: self.ret_arg(0),
            0x74C800: self.ret_arg(0), 0x74CCB0: self.ret_arg(0), 0x74CCC0: self.ret(1), 0x8088D0: self.ret(0),
            0x808820: self.ret(0), 0x74CA90: self.geometry_create, 0x74C6C0: self.set_material,
            0x74C200: self.ret_arg(0), 0x82119A: self.new, 0x8214BD: self.ret(0), 0x734820: self.ret(PLAYER_ATOMIC),
            0x7C77E0: self.ret(len(STOCK_BONES)), 0x7C7810: self.ret(PLAYER_MATRICES), 0x7C75B0: self.skin_create,
            0x7C7560: self.ret_arg(0), 0x7C4ED0: self.alloc_ret(0x40), 0x7F0410: self.alloc_ret(0x100),
            0x7C5130: self.ret_arg(0), 0x749C50: self.alloc_ret(0x80), 0x749D40: self.ret_arg(0),
            0x7C7520: self.ret_arg(0), 0x74BF20: self.ret_arg(0), 0x7C7830: self.ret_arg(0), 0x7F0B00: self.ret_arg(0),
            0x74A290: self.alloc_ret(0x40), 0x74A490: self.ret_arg(0), 0x7F3A70: self.ret_arg(0), 0x74DA20: self.ret(1),
            0x74D990: self.material_create, 0x74DBC0: self.material_set_texture, 0x7F3820: self.ret(1),
            0x7F38A0: self.texture_set_name, 0x7FB230: self.raster_create, 0x7FB2D0: self.raster_lock,
            0x7FAEC0: self.ret(1), 0x7F37C0: self.texture_create, 0x5619D0: self.ret(0), 0x561A00: self.ret(0),
            0x823A0E: self.toupper, 0x8214D0: self.strncmp, 0x8229B6: self.stricmp, FAKE_MALLOC: self.malloc}
        for address, handler in services.items():
            self.handlers[address] = handler
            self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=address, end=address)
        self.setup_world()
        # Builds reuse the heap above what engine open allocated (the vector tables).
        self.case_base = (self.top + 0xFFFF) & ~0xFFFF

    # host-service plumbing
    def dispatch(self, uc, address, size, user):
        sp = uc.reg_read(UC_X86_REG_ESP)
        args = lambda i: self.read(sp + 4 + 4 * i, '<I')[0]
        result, pops = self.handlers[address](args)
        ret, = self.read(sp, '<I')
        uc.reg_write(UC_X86_REG_EAX, result & 0xFFFFFFFF)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + 4 * pops)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def ret(self, value, pops=0):
        return lambda args: (value, pops)

    def ret_arg(self, index):
        return lambda args: (args(index), 0)

    def lookup(self, table):
        return lambda args: (table.get(args(0), 0), 0)

    def skin_part(self, part):
        return lambda args: (self.skins[args(0)][part], 0)

    def alloc(self, size, align=16):
        self.top = (self.top + align - 1) & ~(align - 1)
        address = self.top
        self.top += size
        if self.top > HEAP + HEAP_SIZE:
            raise MemoryError('oracle heap')
        self.uc.mem_write(address, b'\0' * size)
        return address

    def alloc_ret(self, size):
        return lambda args: (self.alloc(size), 0)

    def new(self, args):
        return self.alloc(max(args(0), 1)), 0

    def malloc(self, args):
        return self.alloc(max(args(0), 1)), 0

    def find_item(self, args):
        self.write(args(1), '<I', 0)
        self.write(args(2), '<I', 0)
        return 1, 3

    def toupper(self, args):
        c = args(0) & 0xFF
        return (c - 0x20 if 0x61 <= c <= 0x7A else c), 0

    def strncmp(self, args):
        a, b, n = bytes(self.uc.mem_read(args(0), args(2))), bytes(self.uc.mem_read(args(1), args(2))), args(2)
        for i in range(n):
            if a[i] != b[i]:
                return (a[i] - b[i]) & 0xFFFFFFFF, 0
            if a[i] == 0:
                break
        return 0, 0

    def stricmp(self, args):
        a, b = self.cstring(args(0)).lower(), self.cstring(args(1)).lower()
        return (0 if a == b else 1 if a > b else 0xFFFFFFFF), 0

    def for_all_atomics(self, args):
        clump, callback, data = args(0), args(1), args(2)
        if callback != 0x5A47E0:
            raise NotImplementedError(f'RpClumpForAllAtomics callback {callback:x}')
        name = self.cstring(self.read(data, '<I')[0]).lower()
        for atomic, frame in self.atomics.get(clump, []):
            if frame.lower() == name:
                self.write(data + 4, '<I', atomic)
        return clump, 0

    def geometry_create(self, args):
        vertices, triangles, flags = args(0), args(1), args(2)
        geometry = self.alloc(0x80)
        morph = self.alloc(0x20)
        positions, normals = self.alloc(12 * vertices + 4), self.alloc(12 * vertices + 4)
        uvs, tris = self.alloc(8 * vertices + 4), self.alloc(8 * triangles + 4)
        self.write(geometry + 8, '<I', flags)
        self.write(geometry + 0x10, '<II', triangles, vertices)
        self.write(geometry + 0x2C, '<I', tris)
        self.write(geometry + 0x34, '<I', uvs)
        self.write(geometry + 0x5C, '<I', morph)
        self.write(morph + 0x14, '<II', positions, normals)
        self.created.append(geometry)
        return geometry, 0

    def set_material(self, args):
        geometry, triangle, material = args(0), args(1), args(2)
        self.triangle_materials[triangle] = material
        return geometry, 0

    def skin_create(self, args):
        vertices, bones, weights, indices = args(0), args(1), args(2), args(3)
        self.skin_created = {'vertices': vertices, 'bones': bones,
                             'weights': bytes(self.uc.mem_read(weights, 16 * vertices)),
                             'indices': bytes(self.uc.mem_read(indices, 4 * vertices))}
        return self.alloc(0x40), 0

    def material_create(self, args):
        material = self.alloc(0x20)
        self.material_slots[material] = self.uc.reg_read(UC_X86_REG_ESI) // 4
        return material, 0

    def material_set_texture(self, args):
        self.write(args(0), '<I', args(1))
        return args(0), 0

    def texture_set_name(self, args):
        name = self.cstring(args(1))[:31].encode('ascii')
        self.uc.mem_write(args(0) + 0x10, name + b'\0' * (32 - len(name)))
        return args(0), 0

    def raster_create(self, args):
        width, height, depth, flags = args(0), args(1), args(2), args(3)
        return self.new_raster(width, height, None, flags >> 8 & 0xFF, depth), 0

    def new_raster(self, width, height, bgra, fmt=5, depth=32):
        raster = self.alloc(0x40)
        pixels = self.alloc(width * height * 4)
        if bgra:
            self.uc.mem_write(pixels, bgra)
        self.write(raster + 4, '<I', pixels)
        self.write(raster + 0xC, '<IIII', width, height, depth, width * 4)
        self.uc.mem_write(raster + 0x20, bytes((4, 0, 0, fmt)))
        return raster

    def raster_lock(self, args):
        return self.read(args(0) + 4, '<I')[0], 0

    def texture_create(self, args):
        texture = self.alloc(0x60)
        self.write(texture, '<I', args(0))
        self.write(texture + 0x50, '<II', 0x1101, 1)
        return texture, 0

    def new_texture(self, entry):
        raster = self.new_raster(entry['width'], entry['height'], entry['bgra'])
        texture = self.texture_create(lambda i: raster)[0]
        name = entry['name'][:31].encode('ascii')
        self.uc.mem_write(texture + 0x10, name + b'\0' * (32 - len(name)))
        return texture

    def build_dictionary(self, dictionary, textures):
        """Links textures into the dictionary in iteration order (head first)."""
        head = dictionary + 8
        links = [self.new_texture(t) + 8 for t in textures]
        chain = [head] + links + [head]
        for a, b in zip(chain, chain[1:]):
            self.write(a, '<I', b)          # next
            self.write(b + 4, '<I', a)      # prev
        for link in links:
            self.write(link - 8 + 4, '<I', dictionary)

    def read_dictionary_textures(self, dictionary):
        out, link = [], self.read(dictionary + 8, '<I')[0]
        while link != dictionary + 8:
            texture = link - 8
            raster = self.read(texture, '<I')[0]
            pixels, = self.read(raster + 4, '<I')
            width, height = self.read(raster + 0xC, '<II')
            out.append({'name': self.cstring(texture + 0x10), 'width': width, 'height': height,
                        'filter': self.read(texture + 0x50, '<I')[0],
                        'bgra': bytes(self.uc.mem_read(pixels, width * height * 4))})
            link = self.read(link, '<I')[0]
        return out

    def request_texture(self, args):
        key = args(0)
        if key == 0:
            return 0xFFFFFFFF, 0
        slot = self.txd_slots % POOL_SLOTS
        self.txd_slots += 1
        dictionary = self.alloc(0x20)
        self.build_dictionary(dictionary, self.library.get(key, []))
        objects = self.read(POOL, '<I')[0]
        self.write(objects + 12 * slot, '<I', dictionary)
        return slot, 0

    def setup_world(self):
        self.write(ENGINE_POINTER, '<I', ENGINE)
        self.write(ENGINE + 0x134, '<I', FAKE_MALLOC)
        self.write(TXD_POOL_POINTER, '<I', POOL)
        objects, flags = POOL + 0x100, POOL + 0x100 + 12 * POOL_SLOTS
        self.write(POOL, '<II', objects, flags)
        self.write(0x20F0000, '<III', 0x3000000, ENGINE, 0x100)
        self.uc.reg_write(UC_X86_REG_ESP, 0x20F0000)
        # The vector module's tables are built by its plugin constructor in RwEngineStart
        # (0x7F2E70), after the Direct3D device exists (created without FPU_PRESERVE): FPCW 0x7F.
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        self.uc.emu_start(VECTOR_OPEN, 0x3000000, count=1000000)
        # The player's clump: one skinned atomic with the stock hierarchy.
        self.write(PLAYER_ATOMIC + 0x18, '<I', PLAYER_GEOMETRY)
        self.skins[PLAYER_GEOMETRY] = PLAYER_SKIN
        self.hierarchies[PLAYER_ATOMIC] = PLAYER_HIERARCHY
        self.write(PLAYER_HIERARCHY, '<II', 0x3000, len(STOCK_BONES))
        self.write(PLAYER_HIERARCHY + 0x10, '<I', PLAYER_NODES)
        self.write(PLAYER_HIERARCHY + 0x20, '<I', PLAYER_ANIM)
        self.write(PLAYER_ANIM + 0x20, '<I', 36)
        for i, bone in enumerate(STOCK_BONES):
            self.write(PLAYER_NODES + 16 * i, '<i', bone)
        # The player's texture dictionary starts empty.
        self.write(DICTIONARY + 8, '<II', DICTIONARY + 8, DICTIONARY + 8)
        for i in range(10):
            info = MODEL_INFO_BLOCK + 0x40 * i
            self.write(MODEL_INFOS + 4 * (384 + i), '<I', info)

    def load_item(self, slot, item):
        """Model info 384 + slot holds the item's clump: three atomics, one per body shape."""
        clump = self.alloc(0x40)
        self.write(MODEL_INFO_BLOCK + 0x40 * slot + 0x1C, '<I', clump)
        self.atomics[clump] = []
        for shape_name, shape in zip(('Normal', 'Fat', 'Ripped'), item['shapes']):
            count = len(shape['positions'])
            atomic, geometry, morph, skin = self.alloc(0x80), self.alloc(0x80), self.alloc(0x20), self.alloc(0x20)
            positions, normals = self.alloc(12 * count + 4), self.alloc(12 * count + 4)
            uvs, indices, weights = self.alloc(8 * count + 4), self.alloc(4 * count + 4), self.alloc(16 * count + 4)
            tris = self.alloc(8 * len(shape['triangles']) + 4)
            self.uc.mem_write(positions, b''.join(struct.pack('<3f', *v) for v in shape['positions']))
            self.uc.mem_write(normals, b''.join(struct.pack('<3f', *v) for v in shape['normals']))
            self.uc.mem_write(uvs, b''.join(struct.pack('<2f', *v) for v in shape['uvs']))
            self.uc.mem_write(indices, b''.join(struct.pack('<4B', *v) for v in shape['bones']))
            self.uc.mem_write(weights, b''.join(struct.pack('<4f', *v) for v in shape['weights']))
            self.uc.mem_write(tris, b''.join(struct.pack('<4H', *t, 0) for t in shape['triangles']))
            self.write(atomic + 0x18, '<I', geometry)
            self.write(geometry + 0x10, '<II', len(shape['triangles']), count)
            self.write(geometry + 0x2C, '<I', tris)
            self.write(geometry + 0x34, '<I', uvs)
            self.write(geometry + 0x5C, '<I', morph)
            self.write(morph + 0x14, '<II', positions, normals)
            self.skins[geometry] = skin
            self.skins[skin] = (indices, weights)
            hierarchy, nodes = self.alloc(0x40), self.alloc(16 * len(item['boneIds']) + 16)
            self.write(hierarchy + 4, '<I', len(item['boneIds']))
            self.write(hierarchy + 0x10, '<I', nodes)
            for n, bone in enumerate(item['boneIds']):
                self.write(nodes + 16 * n, '<i', bone)
            self.hierarchies[atomic] = hierarchy
            self.atomics[clump].append((atomic, shape_name))

    def call_fp(self, address, *args, fpcw=0x7F):
        self.write(0x20F0000, '<' + 'I' * (len(args) + 1), 0x3000000, *args)
        self.uc.reg_write(UC_X86_REG_ESP, 0x20F0000)
        self.uc.reg_write(UC_X86_REG_FPCW, fpcw)
        try:
            self.uc.emu_start(address, 0x3000000, count=200000000)
        except Exception as error:
            raise RuntimeError(f'{address:x}: EIP={self.uc.reg_read(UC_X86_REG_EIP):x}') from error
        if self.uc.reg_read(UC_X86_REG_EIP) != 0x3000000:
            raise RuntimeError(f'Instruction limit in {address:x}')
        return self.uc.reg_read(UC_X86_REG_EAX)

    def stats(self, fat, muscle):
        self.write(STATS_FLOAT + 4 * 21, '<f', fat)
        self.write(STATS_FLOAT + 4 * 23, '<f', muscle)


def desc_words(desc):
    return list(desc['models']) + list(desc['textures']) + [fbits(desc['fat']), fbits(desc['muscle'])]


def new_desc():
    return {'models': [0] * 10, 'textures': [0] * 18, 'fat': 0.0, 'muscle': 0.0}


def set_texture_and_model(desc, texture, model, part):
    dependency = {0: 0, 1: 1, 2: 3, 3: 4, 13: 5, 14: 6, 15: 7, 16: 8, 17: 9}
    desc['textures'][part] = uppercase_key(texture) if texture else 0
    if part in dependency:
        desc['models'][dependency[part]] = uppercase_key(model) if model else 0


OUTFITS = [
    ('new game', [('vest', 'vest', 0), ('jeansdenim', 'jeans', 2), ('sneakerbincblk', 'sneaker', 3),
                  ('player_face', 'head', 1)], (0.0, 0.0)),
    ('new game again', None, (0.0, 0.0)),
    ('heavy', None, (800.0, 100.0)),
    ('heavy and strong', None, (1000.0, 1000.0)),
    ('strong', None, (150.0, 700.0)),
    ('tattoos', [('4weed', None, 4), ('5gun', None, 5), ('8sa', None, 8), ('12angels', None, 12),
                 ('9gun', None, 9)], (420.0, 380.0)),
    ('street', [('hoodyablack', 'hoodya', 0), ('tracktrgang', 'tracktr', 2), ('bask1eris', 'bask1', 3),
                ('afroblond', 'afro', 1), ('glasses04dark', 'glasses04', 15), ('capblk', 'cap', 16),
                ('neckgold', 'neck2', 13), ('watchpro', 'watch', 14)], (600.0, 200.0)),
    ('gimp', [('gimpleg', 'gimpleg', 17)], (300.0, 300.0)),
    ('valet', [(None, None, 17), ('valet', 'valet', 17), ('cornrowsb', 'cornrows', 1)], (300.0, 300.0)),
    ('balaclava', [('balaclava', 'balaclava', 17), (None, None, 16), ('shirtbplaid', 'shirtb', 0)],
     (250.0, 900.0)),
    ('textures only', [('shirtbgang', 'shirtb', 0)], (250.0, 900.0)),
]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('fixture', type=Path)
    args = parser.parse_args()
    clothes = args.content / 'clothes'
    out_dir = args.fixture.parent
    (out_dir / 'tex').mkdir(parents=True, exist_ok=True)
    oracle = ClothesOracle(args.exe)
    rng = random.Random(0x5A69D0)
    lines = []

    # CClothes::Init on clothes.dat (with PlayerClothes marked as built from nothing).
    clothes_dat = (args.content / 'data' / 'clothes.dat').read_text(encoding='latin-1')
    oracle.load(CLOTHES_INIT, clothes_dat, 0)
    count = oracle.read(RULE_COUNT, '<I')[0]
    words = list(oracle.read(RULES, '<%dI' % count))
    lines.append('clothesdat ' + str((args.content / 'data' / 'clothes.dat').resolve()).replace('\\', '/'))
    lines.append('rules ' + ' '.join('%x' % w for w in words))
    lines.append('playerclothes ' + ' '.join('%08x' % w for w in oracle.read(PLAYER_CLOTHES, '<30I')))

    # RwV3dNormalize on unit-ish and arbitrary vectors.
    vector = STUBS + 0x6000
    for i in range(3000):
        scale = 10 ** rng.uniform(-3, 3)
        v = [f32(rng.uniform(-1, 1) * scale) for _ in range(3)]
        if i % 7 == 0:
            v[rng.randrange(3)] = 0.0
        oracle.write(vector, '<3f', *v)
        oracle.floating(NORMALIZE, vector + 16, vector)
        length = oracle.read(0x3020040, '<I')[0]
        out = oracle.read(vector + 16, '<3I')
        lines.append('norm ' + ' '.join('%08x' % fbits(c) for c in v) + ' %08x ' % length +
                     ' '.join('%08x' % c for c in out))

    # The blend ratios (0x5A42B0 takes the descriptor in eax and the outputs in edi/esi/ebx).
    code = (b'\xb8' + struct.pack('<I', DESC) + b'\xbf' + struct.pack('<I', STUBS + 0x6100) +
            b'\xbe' + struct.pack('<I', STUBS + 0x6104) + b'\xbb' + struct.pack('<I', STUBS + 0x6108) +
            b'\xe8' + struct.pack('<i', RATIOS - (TRAMPOLINE + 0x20 + 25)) + b'\xc3')
    oracle.uc.mem_write(TRAMPOLINE + 0x20, code)
    for i in range(3000):
        fat = f32(rng.choice([rng.uniform(-100, 1300), rng.choice([0.0, 200.0, 1000.0, 1200.0])]))
        muscle = f32(rng.choice([rng.uniform(-100, 1300), rng.choice([0.0, 500.0, 1000.0])]))
        oracle.write(DESC + 0x70, '<f', fat)
        oracle.stats(0.0, muscle)
        oracle.call_fp(TRAMPOLINE + 0x20)
        muscle_r, fat_r, normal_r = oracle.read(STUBS + 0x6100, '<3I')
        lines.append('ratio %08x %08x %08x %08x %08x' % (fbits(fat), fbits(muscle), normal_r, fat_r, muscle_r))
        stat_fat = f32(rng.uniform(0, 1000))
        oracle.stats(stat_fat, muscle)
        lines.append('motion %08x %08x %x' % (fbits(stat_fat), fbits(muscle), oracle.call_fp(MOTION_GROUP)))

    # PreprocessClothesDesc on random descriptors made of the rules' own keys.
    rule_keys = sorted({w for w in words if w > 16})
    for i in range(1500):
        desc = new_desc()
        desc['models'] = [rng.choice(rule_keys + [0, 0]) for _ in range(10)]
        desc['textures'] = [rng.choice(rule_keys + [0, 0, rng.getrandbits(32)]) for _ in range(18)]
        desc['fat'] = f32(rng.uniform(0, 1000))
        cutscene = rng.randrange(2)
        oracle.write(DESC, '<30I', *desc_words(desc))
        oracle.call_fp(PREPROCESS, DESC, cutscene)
        after = oracle.read(DESC, '<30I')
        lines.append('pre %d ' % cutscene + ' '.join('%08x' % w for w in desc_words(desc)) + ' ' +
                     ' '.join('%08x' % w for w in after))

    # Whole builds in sequence, as CClothes::RebuildPlayer runs them against PlayerClothes.
    items, dictionaries = {}, {}
    desc = new_desc()
    written_dictionaries = set()
    for name, changes, (fat, muscle) in OUTFITS:
        for texture, model, part in changes or []:
            set_texture_and_model(desc, texture, model, part)
        desc['fat'], desc['muscle'] = f32(fat), f32(muscle)
        oracle.stats(f32(fat), f32(muscle))
        names = {p.stem for p in (clothes / 'models').glob('*.glb')}
        oracle.top = oracle.case_base
        oracle.atomics.clear()
        oracle.skins.clear()
        oracle.skins[PLAYER_GEOMETRY] = PLAYER_SKIN
        oracle.hierarchies.clear()
        oracle.hierarchies[PLAYER_ATOMIC] = PLAYER_HIERARCHY
        oracle.created.clear()
        oracle.triangle_materials.clear()
        oracle.material_slots.clear()
        oracle.skin_created = None
        # The player's dictionary survives between builds: rebuild it from the last output.
        previous = getattr(oracle, 'dictionary_state', [])
        oracle.write(DICTIONARY + 8, '<II', DICTIONARY + 8, DICTIONARY + 8)
        oracle.build_dictionary(DICTIONARY, previous)
        # Streaming: load every model the descriptor (after the rules) might name.
        oracle.library = {}
        for folder in (clothes / 'textures').iterdir():
            key = uppercase_key(folder.name)
            if key not in dictionaries:
                dictionaries[key] = (folder.name, None)
        needed = set(desc['textures']) | {uppercase_key(n) for n in
                                           ('player_torso', 'player_legs', 'player_face', 'player_feet')}
        needed |= set(words)
        for key in needed:
            if key in dictionaries:
                folder, textures = dictionaries[key]
                if textures is None:
                    textures = read_dictionary(clothes / 'textures' / folder)
                    dictionaries[key] = (folder, textures)
                oracle.library[key] = textures
        oracle.write(DESC, '<30I', *desc_words(desc))
        before = desc_words(desc)
        # The descriptor after the stock models and rules decides the streamed models: run
        # PreprocessClothesDesc on a copy first (pure), then load those items into slots.
        probe = STUBS + 0x7000
        filled = list(before)
        for part, stock in enumerate(('torso', 'head', 'hands', 'legs', 'feet')):
            if filled[part] == 0:
                filled[part] = uppercase_key(stock)
        oracle.write(probe, '<30I', *filled)
        oracle.call_fp(PREPROCESS, probe, 0)
        model_keys = oracle.read(probe, '<10I')
        model_names = {uppercase_key(n): n for n in names}
        for slot, key in enumerate(model_keys):
            if key:
                model = model_names[key]
                if model not in items:
                    items[model] = read_item(clothes / 'models' / (model + '.glb'))
                oracle.load_item(slot, items[model])
        result = oracle.call_fp(CREATE_SKINNED_CLUMP, BONES_CLUMP, DICTIONARY, DESC, PLAYER_CLOTHES, 0)
        after = oracle.read(DESC, '<30I')
        changed = oracle.read(0x8D0AA4, '<3B')
        oracle.uc.mem_write(PLAYER_CLOTHES, bytes(oracle.uc.mem_read(DESC, 0x78)))
        desc = {'models': list(after[:10]), 'textures': list(after[10:28]),
                'fat': struct.unpack('<f', struct.pack('<I', after[28]))[0],
                'muscle': struct.unpack('<f', struct.pack('<I', after[29]))[0]}
        lines.append('case %s|%08x %08x|' % (name, fbits(fat), fbits(muscle)) +
                     ' '.join('%08x' % w for w in before))
        lines.append('changes %d %d %d' % changed)
        lines.append('filled ' + ' '.join('%08x' % w for w in after))
        for slot, key in enumerate(model_keys):
            if key:
                lines.append('slot %d %s' % (slot, model_names[key]))
        if not result:
            lines.append('result none')
            continue
        dictionary = oracle.read_dictionary_textures(DICTIONARY)
        oracle.dictionary_state = [{k: t[k] for k in ('name', 'width', 'height', 'bgra')} for t in dictionary]
        geometry = oracle.created[-1]
        triangles, vertices = oracle.read(geometry + 0x10, '<II')
        tris_at, = oracle.read(geometry + 0x2C, '<I')
        uvs_at, = oracle.read(geometry + 0x34, '<I')
        morph, = oracle.read(geometry + 0x5C, '<I')
        positions_at, normals_at = oracle.read(morph + 0x14, '<II')
        skin = oracle.skin_created
        lines.append('result built %d %d %d' % (vertices, triangles, skin['bones']))
        for v in range(vertices):
            values = (oracle.read(positions_at + 12 * v, '<3I') + oracle.read(normals_at + 12 * v, '<3I') +
                      oracle.read(uvs_at + 8 * v, '<2I'))
            bones = skin['indices'][4 * v:4 * v + 4]
            weights = struct.unpack_from('<4I', skin['weights'], 16 * v)
            lines.append('v ' + ' '.join('%08x' % x for x in values) + ' ' + ' '.join('%d' % b for b in bones) +
                         ' ' + ' '.join('%08x' % w for w in weights))
        order = []
        for t in range(triangles):
            a, b, c = oracle.read(tris_at + 8 * t, '<3H')
            material = oracle.triangle_materials.get(tris_at + 8 * t, 0)
            if material and material not in order:
                order.append(material)
            lines.append('t %d %d %d %d' % (a, b, c, order.index(material) if material else -1))
        for material in order:
            texture = oracle.read(material, '<I')[0]
            lines.append('m %d %s' % (oracle.material_slots[material], oracle.cstring(texture + 0x10)))
        for texture in dictionary:
            lines.append('d %s %d %d %08x %016x' % (texture['name'], texture['width'], texture['height'],
                                                    texture['filter'], fnv64(texture['bgra'])))

    # BlendTextures with one source (0x5A5820): the vanilla face has no face_fat, so the
    # builds never reach it; run it on a tattoo (varying alpha) and the body textures.
    oracle.top = oracle.case_base
    torso_key = uppercase_key('player_torso')
    body = {t['name']: t for t in dictionaries[torso_key][1]}
    for i in range(4):
        target = oracle.new_texture(dictionaries[uppercase_key('4weed')][1][0])  # an RGBA image
        source = oracle.new_texture(body[('torso_fat', 'torso_ripped')[i % 2]])
        a, b = f32(rng.uniform(0, 1)), f32(rng.uniform(0, 1))
        oracle.write(STUBS + 0x6200, '<II', fbits(a), fbits(b))
        oracle.call_fp(0x5A5820, target, source, fbits(a), fbits(b), 0x6C)
        raster = oracle.read(target, '<I')[0]
        pixels = bytes(oracle.uc.mem_read(oracle.read(raster + 4, '<I')[0], 256 * 256 * 4))
        lines.append('blend2 %s %08x %08x %016x' % (('torso_fat', 'torso_ripped')[i % 2], fbits(a), fbits(b),
                                                   fnv64(pixels)))

    # The inputs the port needs: every item and every dictionary the builds used.
    head = []
    for model, item in sorted(items.items()):
        head.append('item %s %s' % (model, ' '.join(str(b) for b in item['boneIds'])))
        for s, shape in enumerate(item['shapes']):
            head.append('shape %d %d %d' % (s, len(shape['positions']), len(shape['triangles'])))
            for p, n, uv, b, w in zip(shape['positions'], shape['normals'], shape['uvs'], shape['bones'],
                                      shape['weights']):
                head.append('v ' + ' '.join('%08x' % fbits(x) for x in (*p, *n, *uv)) + ' ' +
                            ' '.join('%d' % x for x in b) + ' ' + ' '.join('%08x' % fbits(x) for x in w))
            for tri in shape['triangles']:
                head.append('t %d %d %d' % tuple(tri))
    for key, (folder, textures) in sorted(dictionaries.items(), key=lambda kv: kv[1][0]):
        if textures is None:
            continue
        head.append('dict %s %d' % (folder, len(textures)))
        for t in textures:
            path = out_dir / 'tex' / ('%s__%s.bgra' % (folder, t['name']))
            if path not in written_dictionaries:
                path.write_bytes(t['bgra'])
                written_dictionaries.add(path)
            head.append('tex %s %d %d %s' % (t['name'], t['width'], t['height'], path.name))
    args.fixture.write_text('\n'.join(head + lines) + '\n', encoding='ascii')
    manifest = {'exe_sha256': hashlib.sha256(args.exe.read_bytes()).hexdigest(),
                'unicorn_version': UNICORN_VERSION,
                'clothes_dat_sha256': hashlib.sha256((args.content / 'data' / 'clothes.dat').read_bytes()).hexdigest(),
                'items': sorted(items), 'dictionaries': sorted(f for f, t in dictionaries.values() if t is not None),
                'fixture_sha256': hashlib.sha256(args.fixture.read_bytes()).hexdigest(),
                'method': 'Original x86 instructions, x87 PC=24 (vector tables PC=53); host streaming, '
                          'RW object creation and raster services'}
    args.fixture.with_suffix('.identity.json').write_text(json.dumps(manifest, indent=2) + '\n', encoding='utf-8')
    print(f'{len(items)} items, {sum(1 for l in lines if l.startswith("case"))} builds, '
          f'{len(lines)} oracle lines')


if __name__ == '__main__':
    main()
