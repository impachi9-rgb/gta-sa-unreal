"""Run COcclusion of the player's gta_sa.exe 1.0 US in Unicorn and write a fixture.

Usage: prepare_occlusion_oracle.py <exe> <fixture> [--content <content root>] [--seed N]

Parts (docs/notes/occlusion.ru.md):
  add     COcclusion::AddOne (0x71DCD0) over generated boxes: angles out of 0..360, sides under a
          metre, values past a short, both arrays filled past their capacity.
  load    CFileLoader::LoadOcclusionVolume (0x5B4C80) over the occl lines of the content's IPLs
          named by maps/default.dat and maps/gta.dat (with --content), else over generated lines.
  frames  COcclusion::ProcessBeforeRendering (0x7201C0) along camera paths near the loaded
          occluders, in the open and in an interior; after each frame CEntity::IsEntityOccluded
          (0x71FAE0) for generated entities placed behind and around the active occluders and
          COcclusion::IsPositionOccluded (0x7200B0) for points.
Each part writes the executable's state after it: the occluder arrays and lists, the active
occluders. tests/occlusion_comparison.cpp replays the same inputs through the port.
The fixture is derived data for the comparison and stays in the build tree. Needs unicorn.
"""
import argparse
import hashlib
import math
from pathlib import Path
import random
import struct

from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_FPCW, \
    UC_X86_REG_GDTR, UC_X86_REG_SS

from exe_disasm import Image

EXE_HASH = '237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059'
RETURN = 0x3000000
GDT = RETURN + 0x500
STACK = 0x20F0000
HEAP = 0x5000000
HEAP_SIZE = 0x1000000

INIT = 0x71DCA0
ADD_ONE = 0x71DCD0
LOAD_VOLUME = 0x5B4C80
PROCESS = 0x7201C0
IS_ENTITY_OCCLUDED = 0x71FAE0
IS_POSITION_OCCLUDED = 0x7200B0
SSCANF = 0x8220AD

OCCLUDERS = 0xC73FA0
NUM_OCCLUDERS = 0xC73F98
INTERIOR = 0xC73CC8
NUM_INTERIOR = 0xC73CC4
ACTIVE = 0xC78610
NUM_ACTIVE = 0xC73CC0
LISTS = 0x8D5D68  # far, near, walk, previous walk: four shorts at 0x8D5D68, 6C, 70, 74
CAMERA_MATRIX_PTR = 0xB6F03C
CAMERA_PLACEMENT = 0xB6F02C
VIEW_MATRIX = 0xB6FA2C
SCREEN_WIDTH = 0xC17044
SCREEN_HEIGHT = 0xC17048
FOV = 0x8D5038
CURR_AREA = 0xB72914
MODEL_INFO_PTRS = 0xA9B0C8
TEST_MODEL = 1


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def hexes(values):
    return ' '.join(f'{bits(v):08x}' for v in values)


class Emulator:
    def __init__(self, executable):
        if hashlib.sha256(executable.read_bytes()).hexdigest() != EXE_HASH:
            raise ValueError('Executable bytes differ from the reviewed 1.0 US image')
        image = Image(executable)
        self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        self.uc.mem_map(0, 0x1000)  # fs:[0], the SEH frames
        self.uc.mem_map(0x400000, 0x1200000)
        self.uc.mem_map(0x2000000, 0x100000)
        self.uc.mem_map(RETURN, 0x100000)
        self.uc.mem_map(HEAP, HEAP_SIZE)
        for va, size, raw in image.sections:
            self.uc.mem_write(va, image.data[raw:raw + size])
        # The protection stubs' pushfd / pop ss paths need a flat SS.
        flat = lambda access: struct.pack('<HHBBBB', 0xFFFF, 0, 0, access, 0xCF, 0)
        self.uc.mem_write(GDT, bytes(8) + flat(0x9B) + flat(0x93))
        self.uc.reg_write(UC_X86_REG_GDTR, (0, GDT, 24 - 1, 0))
        self.uc.reg_write(UC_X86_REG_SS, 0x10)
        self.top = HEAP
        # The CRT's sscanf needs the process the image never had in Unicorn: LoadOcclusionVolume's
        # one call ("%f %f %f %f %f %f %f %f %f %d ") is answered here, the rest runs as it is.
        self.uc.hook_add(UC_HOOK_CODE, self._sscanf, begin=SSCANF, end=SSCANF)

    def _sscanf(self, uc, address, size, _):
        sp = uc.reg_read(UC_X86_REG_ESP)
        ret, text_ptr, format_ptr = struct.unpack('<3I', uc.mem_read(sp, 12))
        text = self.string(text_ptr)
        fmt = self.string(format_ptr).split()
        targets = struct.unpack(f'<{len(fmt)}I', uc.mem_read(sp + 12, 4 * len(fmt)))
        stored = 0
        for word, conversion, target in zip(text.split(), fmt, targets):
            try:
                if conversion == '%f':
                    uc.mem_write(target, struct.pack('<f', f32(float(word))))
                else:
                    uc.mem_write(target, struct.pack('<i', int(word)))
            except ValueError:
                break
            stored += 1
        uc.reg_write(UC_X86_REG_EAX, stored)
        uc.reg_write(UC_X86_REG_ESP, sp + 4)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def string(self, address):
        data = bytearray()
        while True:
            chunk = bytes(self.uc.mem_read(address + len(data), 64))
            end = chunk.find(0)
            if end >= 0:
                return (data + chunk[:end]).decode('latin-1')
            data += chunk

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

    def run(self, address, args=(), ecx=None, count=50_000_000):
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


def fbits(value):
    return bits(value)


def occluder_lines(emu):
    """The occluder arrays and the list state, one line each."""
    out = []
    count, = emu.read(NUM_OCCLUDERS, '<i')
    interior, = emu.read(NUM_INTERIOR, '<i')
    lists = emu.read(LISTS, '<hxxhxxhxxhxx')
    out.append(f'occluders {count} {interior} {lists[0]} {lists[1]} {lists[2]} {lists[3]}')
    for base, n in ((OCCLUDERS, count), (INTERIOR, interior)):
        for i in range(n):
            raw = bytes(emu.uc.mem_read(base + i * 0x12, 0x12))
            mx, my, mz, sy, sx, h = struct.unpack_from('<6h', raw)
            rz, ry, rx = raw[12], raw[13], raw[14]
            word, = struct.unpack_from('<H', raw, 16)
            out.append(f'o {mx} {my} {mz} {sy} {sx} {h} {rz} {ry} {rx} {word if base == OCCLUDERS else 0}')
    return out


def active_lines(emu):
    out = []
    n, = emu.read(NUM_ACTIVE, '<i')
    lists = emu.read(LISTS, '<hxxhxxhxxhxx')
    out.append(f'state {n} {lists[0]} {lists[1]} {lists[2]} {lists[3]}')
    for i in range(n):
        raw = bytes(emu.uc.mem_read(ACTIVE + i * 0xAC, 0xAC))
        dist, lines, planes = struct.unpack_from('<hbb', raw, 0x78)
        values = []
        for k in range(lines):
            values += struct.unpack_from('<5f', raw, k * 20)
        for k in range(planes):
            values += struct.unpack_from('<3f', raw, 0x7C + k * 12)
            values += struct.unpack_from('<f', raw, 0xA0 + k * 4)
        out.append(f'a {dist} {lines} {planes} {hexes(values)}')
    return out


def make_view(position, yaw, pitch, fov, width, height):
    """RenderWare's view matrix for a camera at position (OcclusionCamera::Make): rows
    depth / 2 + right / (2 wx), depth / 2 - up / (2 wy), depth; returned as CMatrix columns."""
    cy, sy, cp, sp = math.cos(yaw), math.sin(yaw), math.cos(pitch), math.sin(pitch)
    forward = (cy * cp, sy * cp, sp)
    up0 = (0.0, 0.0, 1.0)
    right = (forward[1] * up0[2] - forward[2] * up0[1], forward[2] * up0[0] - forward[0] * up0[2],
             forward[0] * up0[1] - forward[1] * up0[0])
    length = math.sqrt(sum(c * c for c in right))
    right = tuple(c / length for c in right)
    up = (right[1] * forward[2] - right[2] * forward[1], right[2] * forward[0] - right[0] * forward[2],
          right[0] * forward[1] - right[1] * forward[0])
    wx = math.tan(math.radians(fov) / 2)
    wy = wx * height / width
    row_x = tuple(0.5 * f + r * 0.5 / wx for f, r in zip(forward, right))
    row_y = tuple(0.5 * f - u * 0.5 / wy for f, u in zip(forward, up))
    row_z = forward
    dot = lambda row: sum(a * b for a, b in zip(row, position))
    columns = [f32(v) for v in (row_x[0], row_y[0], row_z[0], row_x[1], row_y[1], row_z[1],
                                row_x[2], row_y[2], row_z[2], -dot(row_x), -dot(row_y), -dot(row_z))]
    return columns, forward


def write_view(emu, columns):
    right, fwd, up, pos = columns[0:3], columns[3:6], columns[6:9], columns[9:12]
    emu.write(VIEW_MATRIX, '<3fI3fI3fI3fI', *right, 0, *fwd, 0, *up, 0, *pos, 0)


def ipl_occl_lines(content):
    """(file name as gta.dat names it, line) for every occl line of the level's text IPLs."""
    lines = []
    for dat in ('maps/default.dat', 'maps/gta.dat'):
        path = content / dat
        if not path.exists():
            continue
        for entry in path.read_text(errors='replace').splitlines():
            fields = entry.split()
            if len(fields) < 2 or fields[0].upper() != 'IPL':
                continue
            ipl = content / fields[1]
            if not ipl.exists():
                continue
            data = ipl.read_bytes()
            if data[:4] == b'bnry':
                continue
            inside = False
            for raw in data.decode('latin-1').splitlines():
                # CFileLoader::LoadLine: controls and commas become spaces, leading spaces go.
                line = ''.join(' ' if (ord(c) < 32 or c == ',') else c for c in raw[:511]).lstrip(' ')
                if not line or line.startswith('#'):
                    continue
                if not inside:
                    inside = line.startswith('occl')
                    continue
                if line.startswith('end'):
                    inside = False
                    continue
                lines.append((fields[1], line))
    return lines


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe')
    parser.add_argument('fixture')
    parser.add_argument('--content')
    parser.add_argument('--seed', type=int, default=1171)
    args = parser.parse_args()
    rng = random.Random(args.seed)
    emu = Emulator(Path(args.exe))
    out = []

    # --- add: AddOne over generated boxes ---
    emu.run(INIT)
    out.append('part add')
    specials = [0.0, -0.0, 0.5, 0.99, 1.0, 1.5, -1.0, -0.99, 8191.9, 8192.0, 9000.0, -9000.0, 1e9, -1e9,
                float('nan'), float('inf')]
    angles = [0.0, -0.0, 360.0, 360.5, -360.0, -0.5, 720.25, -1000.0, 1e7, -1e7, 359.99, 0.7, float('nan')]
    for i in range(1500):
        interior = i % 25 == 0
        values = [rng.uniform(-3000, 3000), rng.uniform(-3000, 3000), rng.uniform(-50, 1100)]
        values += [rng.choice([rng.uniform(-100, 100), rng.uniform(-2, 2), rng.choice(specials)]) for _ in range(3)]
        values += [rng.choice([rng.uniform(-400, 800), rng.choice(angles)]) for _ in range(3)]
        if i % 17 == 0:
            values[rng.randrange(3)] = rng.choice(specials)
        values = [f32(v) for v in values]
        flags = rng.choice([0, 0, 1, 2, -1])
        emu.run(ADD_ONE, [bits(v) for v in values] + [flags & 0xFFFFFFFF, 1 if interior else 0])
        out.append(f'add {hexes(values)} {flags} {1 if interior else 0}')
    out += occluder_lines(emu)

    # --- load: LoadOcclusionVolume over the content's lines, else generated ones ---
    emu.run(INIT)
    out.append('part load')
    if args.content:
        loaded = ipl_occl_lines(Path(args.content))
    else:
        loaded = []
    if not loaded:
        for i in range(400):
            name = 'maps/occluint.ipl' if i % 9 == 0 else 'maps/occluLA.ipl'
            v = [rng.uniform(-2900, 2900), rng.uniform(-2900, 2900), rng.uniform(0, 120), rng.uniform(1, 150),
                 rng.uniform(1, 150), rng.uniform(-60, 60), rng.choice([0.0, rng.uniform(-180, 180)]), 0.0, 0.0]
            loaded.append((name, ' '.join(f'{x:.6g}' for x in v) + ' 0'))
    for name, line in loaded:
        line_ptr = emu.alloc(line.encode('latin-1') + b'\0')
        name_ptr = emu.alloc(name.encode('latin-1') + b'\0')
        emu.run(LOAD_VOLUME, [line_ptr, name_ptr])
        out.append(f'load {name} {line}')
        emu.top = line_ptr  # the strings are not kept
    out += occluder_lines(emu)
    world = []
    count, = emu.read(NUM_OCCLUDERS, '<i')
    for i in range(count):
        mx, my, mz = emu.read(OCCLUDERS + i * 0x12, '<3h')
        world.append((mx / 4, my / 4, mz / 4))
    interiors = []
    count, = emu.read(NUM_INTERIOR, '<i')
    for i in range(count):
        mx, my, mz = emu.read(INTERIOR + i * 0x12, '<3h')
        interiors.append((mx / 4, my / 4, mz / 4))

    # --- frames: ProcessBeforeRendering along camera paths, then the queries ---
    out.append('part frames')
    model_info = emu.alloc(bytes(0x40))
    col_model = emu.alloc(bytes(0x30))
    emu.write(model_info + 0x14, '<I', col_model)
    emu.write(MODEL_INFO_PTRS + TEST_MODEL * 4, '<I', model_info)
    entity_matrix = emu.alloc(bytes(0x48))
    entity = emu.alloc(bytes(0x40))
    emu.write(entity + 0x14, '<I', entity_matrix)
    emu.write(entity + 0x22, '<h', TEST_MODEL)
    emu.write(CAMERA_MATRIX_PTR, '<I', 0)
    screens = [(640, 480), (1920, 1080), (800, 600), (2560, 1080)]
    spots = []
    for i in range(14):
        if world:
            spots.append((0, rng.choice(world)))
        else:
            spots.append((0, (rng.uniform(-2500, 2500), rng.uniform(-2500, 2500), rng.uniform(5, 60))))
    for i in range(3):
        if interiors:
            spots.append((rng.choice([1, 3, 5]), rng.choice(interiors)))
    frames = 0
    for area, target in spots:
        width, height = rng.choice(screens)
        fov = f32(rng.choice([70.0, 70.0, rng.uniform(40, 100)]))
        emu.write(SCREEN_WIDTH, '<ii', width, height)
        emu.write(FOV, '<f', fov)
        emu.write(CURR_AREA, '<i', area)
        distance = rng.uniform(15, 220) if area == 0 else rng.uniform(3, 30)
        heading = rng.uniform(0, 2 * math.pi)
        base = (target[0] - math.cos(heading) * distance, target[1] - math.sin(heading) * distance,
                target[2] + rng.uniform(-8, 30))
        for step in range(80):
            position = tuple(f32(c + rng.uniform(-2, 2)) for c in base)
            dx, dy, dz = (t - p for t, p in zip(target, position))
            yaw = math.atan2(dy, dx) + rng.uniform(-0.5, 0.5)
            pitch = math.atan2(dz, math.hypot(dx, dy)) + rng.uniform(-0.3, 0.3)
            if step % 25 == 24:
                yaw += math.pi  # look away now and then
            columns, forward = make_view(position, yaw, pitch, fov, width, height)
            emu.write(CAMERA_PLACEMENT, '<3f', *position)
            write_view(emu, columns)
            emu.run(PROCESS)
            frames += 1
            out.append(f'frame {hexes(position)} {hexes(columns)} {width} {height} {bits(fov):08x} {area}')
            out += active_lines(emu)
            # Entities behind, at and in front of the target, and some anywhere ahead.
            for _ in range(24):
                along = rng.choice([rng.uniform(0.2, 0.9), rng.uniform(1.05, 3.0), rng.uniform(1.0, 1.6)])
                aim = (target[0] + rng.uniform(-30, 30), target[1] + rng.uniform(-30, 30),
                       target[2] + rng.uniform(-15, 15))
                centre = tuple(p + (a - p) * along for p, a in zip(position, aim))
                h = rng.uniform(0, 2 * math.pi)
                c, s = math.cos(h), math.sin(h)
                matrix = [f32(v) for v in (c, s, 0, -s, c, 0, 0, 0, 1, *centre)]
                half = [rng.choice([rng.uniform(0.3, 8), rng.uniform(8, 60)]) for _ in range(3)]
                offset = [rng.uniform(-2, 2) for _ in range(3)]
                box_min = [f32(o - hh) for o, hh in zip(offset, half)]
                box_max = [f32(o + hh) for o, hh in zip(offset, half)]
                sphere = [f32(o) for o in offset]
                radius = f32(math.sqrt(sum(hh * hh for hh in half)) * rng.uniform(0.7, 1.1))
                emu.write(entity_matrix, '<3fI3fI3fI3fI', *matrix[0:3], 0, *matrix[3:6], 0, *matrix[6:9], 0,
                          *matrix[9:12], 0)
                emu.write(col_model, '<6f', *box_min, *box_max)
                emu.write(col_model + 0x18, '<4f', *sphere, radius)
                result = emu.run(IS_ENTITY_OCCLUDED, ecx=entity) & 0xFF
                out.append(f'e {hexes(matrix + sphere + [radius] + box_min + box_max)} {result}')
            for _ in range(8):
                along = rng.uniform(0.3, 3.0)
                point = [f32(p + (t - p) * along + rng.uniform(-10, 10)) for p, t in zip(position, target)]
                radius = f32(rng.choice([0.0, rng.uniform(0.5, 20)]))
                result = emu.run(IS_POSITION_OCCLUDED, [*(bits(v) for v in point), bits(radius)]) & 0xFF
                out.append(f'p {hexes(point + [radius])} {result}')
    out += occluder_lines(emu)
    Path(args.fixture).parent.mkdir(parents=True, exist_ok=True)
    Path(args.fixture).write_text('\n'.join(out) + '\n')
    hidden = sum(1 for line in out if line.startswith('e ') and line.endswith(' 1'))
    entities = sum(1 for line in out if line.startswith('e '))
    actives = sum(1 for line in out if line.startswith('a '))
    print(f'{len(loaded)} occl lines, {frames} frames, {actives} active occluders, '
          f'{hidden} of {entities} entities occluded')


if __name__ == '__main__':
    main()
