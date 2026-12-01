"""Run the reviewed gta_sa.exe 1.0 US ped animation code in Unicorn.

The original CAnimBlend* instructions run unmodified with x87 PC=24. Host services are
substituted: CMemoryMgr allocation (bump allocator), GetFirstAtomic/RpSkinGeometryGetSkin
(the clump is skinned), RwFrameUpdateObjects and operator delete (no-ops), and the RW
engine's matrix-optimisation flags for RwMatrixInvert. Keys come from the player's own
content/anims/ped.glb; no executable bytes or game data are written.
"""
import json
from pathlib import Path
import struct

from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP
from surfaces_handling_oracle import Oracle

HEAP = 0x5000000
HEAP_SIZE = 0x1000000
CLUMP_OFFSET = 0x40
FAKE_CLUMP, FAKE_ATOMIC, FAKE_GEOMETRY, FAKE_SKIN, FAKE_ENGINE = (
    0x4f00000, 0x4f00100, 0x4f00200, 0x4f00300, 0x4f01000)
PED_BONES = [(0, -1), (1, 0), (2, 1), (3, 2), (4, 3), (5, 4), (8, 5), (6, 5), (7, 5), (31, 4),
             (32, 31), (33, 32), (34, 33), (35, 34), (36, 35), (21, 4), (22, 21), (23, 22),
             (24, 23), (25, 24), (26, 25), (302, 3), (301, 3), (201, 2), (41, 1), (42, 41),
             (43, 42), (44, 43), (51, 1), (52, 51), (53, 52), (54, 53)]


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


def fbits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def hexf(value):
    return '%08x' % fbits(value)


def from_bits(bits):
    return struct.unpack('<f', struct.pack('<I', bits))[0]


# --- glb reading -------------------------------------------------------------------------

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


def accessor(document, binary, index):
    a = document['accessors'][index]
    if a['componentType'] != 5126:
        raise ValueError('only FLOAT accessors are read')
    view = document['bufferViews'][a['bufferView']]
    width = {'SCALAR': 1, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}[a['type']]
    start = view.get('byteOffset', 0) + a.get('byteOffset', 0)
    stride = view.get('byteStride', 4 * width)
    return [list(struct.unpack_from('<%df' % width, binary, start + k * stride)) for k in range(a['count'])]


def stored_float(value):
    if isinstance(value, str):
        return from_bits(int(value[2:], 16))
    return f32(value)


def read_clip(document, binary, name):
    """The AnimClip the host builds (sa::AnimClip): tracks in channel order, glTF axes."""
    animation = next(a for a in document['animations'] if a['name'] == name)
    clip = {'name': name, 'compressed': (animation.get('extras') or {}).get('gtasa', {}).get('compressed', True),
            'tracks': []}
    by_node = {}
    for channel in animation['channels']:
        path = channel['target']['path']
        if path not in ('rotation', 'translation'):
            continue
        node_index = channel['target']['node']
        node = document['nodes'][node_index]
        if node_index not in by_node:
            gtasa = (node.get('extras') or {}).get('gtasa', {})
            rest = node.get('rotation', [0.0, 0.0, 0.0, 1.0])
            by_node[node_index] = {'bone': node.get('name', ''), 'boneId': gtasa.get('boneId', -1),
                                   'rest': [f32(v) for v in rest], 'r': None, 't': None}
            clip['tracks'].append(by_node[node_index])
        sampler = animation['samplers'][channel['sampler']]
        if sampler.get('interpolation', 'LINEAR') == 'CUBICSPLINE':
            raise ValueError('CUBICSPLINE is not prepared by this oracle')
        extras = (sampler.get('extras') or {}).get('gtasa', {})
        times = [row[0] for row in accessor(document, binary, sampler['input'])]
        values = accessor(document, binary, sampler['output'])
        by_node[node_index]['r' if path == 'rotation' else 't'] = {
            'times': times, 'values': values, 'step': sampler.get('interpolation') == 'STEP',
            'start': f32(extras.get('start', 0.0)),
            'storedTimes': [(int(e[0]), stored_float(e[1])) for e in extras.get('storedTimes', [])],
            'storedValues': [(int(e[0]), [stored_float(v) for v in e[1:]]) for e in extras.get('storedValues', [])]}
    return clip


# --- the Resource System loader's ANP3 keys (src/anim/library.cpp, anp3_writer.cpp) -------

def from_gltf(v):
    out = [v[0], -v[2], v[1]]
    return out + [v[3]] if len(v) == 4 else out


def steps(value, scale):
    scaled = f32(value * scale)
    if not (-32768.5 < scaled < 32767.5):
        return None
    whole = int(scaled)
    fraction = f32(scaled - whole)
    if fraction >= 0.5:
        whole += 1
    elif fraction <= -0.5:
        whole -= 1
    return whole


def binding_name(name):
    dot = name.rfind('.')
    if dot >= 0 and dot + 4 == len(name) and name[dot + 1:].isdigit():
        return name[:dot]
    return name


def package_sequence(track):
    rotation, translation = track['r'], track['t']
    times = list(rotation['times']) if rotation else []
    if translation and translation['times'] != times:
        raise NotImplementedError('channels with different key times are not prepared')
    if not rotation:
        raise NotImplementedError('translation-only tracks are not prepared')
    stored_r = dict(rotation['storedValues'])
    stored_t = dict(translation['storedValues']) if translation else {}
    times_r = {i: s for i, s in rotation['storedTimes']}
    keys = []
    for i, t in enumerate(times):
        time = times_r.get(i, f32(t + rotation['start']))
        if i in stored_r:
            q = from_gltf(stored_r[i])
        else:
            q = from_gltf(rotation['values'][i])
            if keys:
                p = keys[-1]['q']
                dot = f32(f32(f32(f32(p[0] * q[0]) + f32(p[1] * q[1])) + f32(p[2] * q[2])) + f32(p[3] * q[3]))
                if dot < 0.0:
                    q = [-c for c in q]
        key = {'q': q, 'time': time}
        if translation:
            key['t'] = from_gltf(stored_t.get(i, translation['values'][i]))
        keys.append(key)
    return {'boneId': track['boneId'], 'name': binding_name(track['bone']),
            'translation': translation is not None, 'keys': keys}


def package_clip(clip):
    sequences = [package_sequence(track) for track in clip['tracks']]

    def fits(sequence):
        for key in sequence['keys']:
            values = [(key['time'], 60.0)] + [(c, 4096.0) for c in key['q']]
            if sequence['translation']:
                values += [(c, 1024.0) for c in key['t']]
            if any(steps(v, s) is None for v, s in values):
                return False
        return True
    compressed = clip['compressed'] and all(fits(s) for s in sequences)
    return sequences, compressed


# --- Unicorn ------------------------------------------------------------------------------

class AnimOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.uc.mem_map(0, 0x1000)
        self.write(0, '<I', 0xffffffff)
        self.uc.mem_map(0x4f00000, 0x100000)
        self.uc.mem_map(HEAP, HEAP_SIZE)
        self.heap = HEAP
        for address in (0x72f420, 0x72f4c0, 0x72f430, 0x72f4f0, 0x734820, 0x7c7550, 0x7f0910, 0x8214bd,
                        0x823a0e):
            self.uc.hook_add(UC_HOOK_CODE, self.host, begin=address, end=address)
        self.write(0xb5f878, '<I', CLUMP_OFFSET)
        self.write(FAKE_ATOMIC + 0x18, '<I', FAKE_GEOMETRY)
        # RwMatrixInvert reads the engine's matrix-optimisation mask (identity flag allowed).
        self.write(0xc97b24, '<I', FAKE_ENGINE)
        self.write(0xc979bc, '<I', 0x100)
        self.write(FAKE_ENGINE + 0x104, '<I', 0xffffffff)
        # The port computes CKeyGen's table (0x8CD068) as the reflected CRC-32 polynomial.
        table = []
        for n in range(256):
            c = n
            for _ in range(8):
                c = 0xedb88320 ^ (c >> 1) if c & 1 else c >> 1
            table.append(c)
        if list(self.read(0x8cd068, '<256I')) != table:
            raise ValueError('CKeyGen table differs from CRC-32')

    def alloc(self, size, align=16):
        self.heap = (self.heap + align - 1) & ~(align - 1)
        address = self.heap
        self.heap += max(size, 4)
        if self.heap > HEAP + HEAP_SIZE:
            raise MemoryError('oracle heap exhausted')
        self.uc.mem_write(address, bytes(max(size, 4)))
        return address

    def host(self, uc, address, size, user):
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda n: self.read(sp + 4 + 4 * n, '<I')[0]
        result = 0
        if address == 0x72f420:
            result = self.alloc(arg(0))
        elif address == 0x72f4c0:
            result = self.alloc(arg(0), max(arg(1), 16))
        elif address == 0x734820:
            result = FAKE_ATOMIC
        elif address == 0x7c7550:
            result = FAKE_SKIN
        elif address == 0x823a0e:  # CRT toupper, "C" locale
            c = arg(0)
            result = c - 32 if 0x61 <= c <= 0x7a else c
        ret, = self.read(sp, '<I')
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def matrix_invert(self, rows, flags):
        source, target = self.alloc(64), self.alloc(64)
        r, u, a, p = rows
        self.write(source, '<3fI3fI3fI3fI', *r, flags, *u, 0, *a, 0, *p, 0)
        self.call(0x7f2070, target, source)
        values = self.read(target, '<3fI3fI3fI3fI')
        return [values[0:3], values[4:7], values[8:11], values[12:15]], values[3]

    def hierarchy(self, sequences, compressed):
        """A CAnimBlendHierarchy as LoadAnimFile leaves an ANP3 clip, then Uncompress."""
        size = sum(len(s['keys']) * ((16 if s['translation'] else 10) if compressed else
                                     (32 if s['translation'] else 20)) for s in sequences)
        block = self.alloc(size)
        table = self.alloc(12 * len(sequences))
        hier = self.alloc(0x18)
        cursor = block
        for n, sequence in enumerate(sequences):
            flags = 1 | (2 if sequence['translation'] else 0) | (4 if compressed else 0) | 8
            if sequence['boneId'] != -1:
                self.write(table + 12 * n, '<hxxHhI', sequence['boneId'], flags | 0x10, len(sequence['keys']), cursor)
            else:  # CAnimBlendSequence::SetName (0x4D0C50) on the 24-byte name field
                name = self.alloc(24)
                self.uc.mem_write(name, sequence['name'].encode('ascii') + b'\0')
                key = self.call(0x53cf30, name)
                self.write(table + 12 * n, '<IHhI', key, flags, len(sequence['keys']), cursor)
            for key in sequence['keys']:
                if compressed:
                    values = [steps(c, 4096.0) for c in key['q']] + [steps(key['time'], 60.0)]
                    if sequence['translation']:
                        values += [steps(c, 1024.0) for c in key['t']]
                    self.write(cursor, '<%dh' % len(values), *values)
                    cursor += 2 * len(values)
                else:
                    values = list(key['q']) + [key['time']] + (list(key['t']) if sequence['translation'] else [])
                    self.write(cursor, '<%df' % len(values), *values)
                    cursor += 4 * len(values)
        self.write(hier, '<IIhBBif', 0, table, len(sequences), int(compressed), 0, 0, 0.0)
        if compressed:
            self.call(0x4cf5f0, this=hier)
        else:
            for n in range(len(sequences)):
                self.call(0x4d1190, this=table + 12 * n)
            self.call(0x4cf2f0, this=hier)
        return hier

    def read_hierarchy(self, hier):
        table, count = self.read(hier + 4, '<Ih')
        total, = self.read(hier + 0x10, '<I')
        sequences = []
        for n in range(count):
            bone, flags, frames, data = self.read(table + 12 * n, '<hxxHhI')
            translation = bool(flags & 2)
            stride = 32 if translation else 20
            keys = [self.read(data + k * stride, '<%dI' % (stride // 4)) for k in range(frames)]
            sequences.append((bone, translation, keys))
        return total, sequences

    def clump(self, bone_positions, root_flags, extract):
        frames = self.alloc(0x18 * len(bone_positions), 64)
        interp = self.alloc(28 * len(bone_positions))
        data = self.alloc(0x14)
        movement = self.alloc(16)
        for i, (bone, position) in enumerate(bone_positions):
            flags = root_flags if i == 0 else 0
            self.write(frames + 0x18 * i, '<B3x3fIi', flags, *position, interp + 28 * i, bone)
            self.write(interp + 28 * i, '<7f', 0, 0, 0, 1, 0, 0, 0)
        self.write(data, '<IIIII', 0, 0, len(bone_positions), movement if extract else 0, frames)
        self.write(FAKE_CLUMP + CLUMP_OFFSET, '<I', data)
        self.write(FAKE_CLUMP + 4, '<I', 0)
        self.frames, self.interp, self.data, self.movement = frames, interp, data, movement
        self.count = len(bone_positions)

    def add(self, hier, flags, start, blend):
        association = self.alloc(0x3c)
        self.call(0x4cefc0, FAKE_CLUMP, hier, this=association)
        self.call(0x4d6790, FAKE_CLUMP, association, flags, fbits(start), fbits(blend))
        return association

    def update(self, step, on_screen):
        self.call(0x4d34f0, FAKE_CLUMP, fbits(step), int(on_screen))

    def bone_name(self, bone):
        address = self.call(0x4d56f0, bone & 0xffffffff)
        return self.cstring(address) if address else None

    def associations(self):
        out = []
        link, = self.read(self.data, '<I')
        while link:
            association = link - 4
            out.append(association)
            link, = self.read(link, '<I')
        return out
