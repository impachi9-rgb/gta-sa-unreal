"""Run CBulletTraces of gta_sa.exe 1.0 US in Unicorn and write a fixture for tests/bullet_traces_behavior.cpp.

Usage: python tools/prepare_bullet_traces_oracle.py <gta_sa.exe> <fixture> [--seed N]

Executes, as original code with the x87 control word 0x7F the game runs with:
  impact  CBulletTraces::AddTrace(start, end, weaponType, entity) (0x726AF0), which calls
          AddTrace(start, end, radius, lifetime, transparency) (0x723750) with CVector::Normalise,
          log10 and _ftol, on a random pool of 16 traces and a random camera;
  update  CBulletTraces::Update (0x723FB0) on a random pool;
  render  CBulletTraces::Render (0x723C10) of one trace, with CrossProduct and Normalise.
Stubs: FindPlayerPed / FindPlayerVehicle return the case's entities, rand returns the case's
numbers, CAudioEngine::ReportFrontendAudioEvent records its event and volume, RwIm3DTransform
records its six vertices, the render-state calls return. Only generated data is written.
Needs unicorn.
"""
import argparse
import hashlib
import math
from pathlib import Path
import random
import struct

from exe_disasm import Image
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import (UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_FPCW)

EXE_HASH = '237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059'
STACK = 0x2000000
RETURN = 0x3000000
HEAP = 0x3100000
TRACES = 0xC7C748
TRACE_SIZE = 0x2C
TIMER_MS = 0xB7CB84
CAMERA_MATRIX_PTR, CAMERA_POS = 0xB6F03C, 0xB6F02C
CAMERA_RIGHT, CAMERA_FORWARD, CAMERA_UP = 0xB6F99C, 0xB6F9AC, 0xB6F9BC
ACTIVE_CAM, CAM_MODES = 0xB6F081, 0xB6F1A8
RW_ENGINE = 0xC97B24
PED, VEHICLE, OTHER = HEAP + 0x100, HEAP + 0x300, HEAP + 0x500
MODES = [0x22, 7, 0x2E, 8, 0x33, 0x2A, 0x27, 0x28, 0x34, 0x2D, 4, 0x35, 0x10, 0x12, 1]


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


def hexf(value):
    return f'{struct.unpack("<I", struct.pack("<f", value))[0]:08x}'


def vec(values):
    return ','.join(hexf(v) for v in values)


class Oracle:
    def __init__(self, exe):
        if hashlib.sha256(exe.read_bytes()).hexdigest() != EXE_HASH:
            raise ValueError('Executable bytes differ from the reviewed 1.0 US image')
        image = Image(exe)
        uc = self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        uc.mem_map(0x400000, 0x1200000)
        uc.mem_map(STACK - 0x10000, 0x20000)
        uc.mem_map(RETURN, 0x200000)
        for va, size, raw in image.sections:
            uc.mem_write(va, image.data[raw:raw + size])
        uc.mem_write(RETURN, b'\xC3')
        uc.mem_write(RETURN + 0x10, b'\xC3')
        # RwEngineInstance: a table whose +0x20 (SetRenderState) is a plain return.
        table = HEAP + 0x800
        uc.mem_write(table + 0x20, struct.pack('<I', RETURN + 0x10))
        uc.mem_write(RW_ENGINE, struct.pack('<I', table))
        self.stubs = {
            0x56E210: lambda: self.ret(self.case['ped'], 0),
            0x56E0D0: lambda: self.ret(self.case['vehicle'], 0),
            0x821B1E: self.rand,
            0x506EA0: self.audio,
            0x7EF450: self.transform,
        }
        for address in self.stubs:
            uc.hook_add(UC_HOOK_CODE, lambda u, a, s, d: self.stubs[a](), begin=address, end=address)

    def arg(self, index, fmt='<I'):
        sp = self.uc.reg_read(UC_X86_REG_ESP)
        return struct.unpack(fmt, self.uc.mem_read(sp + 4 + 4 * index, 4))[0]

    def ret(self, value, pop):
        uc = self.uc
        sp = uc.reg_read(UC_X86_REG_ESP)
        uc.reg_write(UC_X86_REG_EAX, value & 0xFFFFFFFF)
        uc.reg_write(UC_X86_REG_EIP, struct.unpack('<I', uc.mem_read(sp, 4))[0])
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)

    def rand(self):
        value = self.case['rands'][self.used]
        self.used += 1
        self.ret(value, 0)

    def audio(self):
        self.sound = (self.arg(0), self.arg(1, '<f'))
        self.ret(0, 0xC)

    def transform(self):
        base = self.arg(0)
        vertices = []
        for i in range(self.arg(1)):
            x, y, z = struct.unpack('<3f', self.uc.mem_read(base + 0x24 * i, 12))
            colour = struct.unpack('<I', self.uc.mem_read(base + 0x24 * i + 0x18, 4))[0]
            vertices.append((x, y, z, colour))
        self.vertices.append(vertices)
        self.ret(0, 0)

    def write_pool(self, pool):
        for i, t in enumerate(pool):
            self.uc.mem_write(TRACES + i * TRACE_SIZE, struct.pack(
                '<6fBxxxIIfBxxx', *t['start'], *t['end'], int(t['existent']), t['created'], t['lifetime'],
                t['radius'], t['transparency']))

    def read_pool(self):
        pool = []
        for i in range(16):
            v = struct.unpack('<6fBxxxIIfBxxx', self.uc.mem_read(TRACES + i * TRACE_SIZE, TRACE_SIZE))
            pool.append(v)
        return pool

    def call(self, address, args, case):
        self.case, self.used, self.sound, self.vertices = case, 0, None, []
        uc = self.uc
        sp = STACK - 0x100
        uc.mem_write(sp, struct.pack('<I', RETURN) + b''.join(struct.pack('<I', a) for a in args))
        uc.reg_write(UC_X86_REG_ESP, sp)
        uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        uc.emu_start(address, RETURN, count=200000)
        if uc.reg_read(UC_X86_REG_EIP) != RETURN:
            raise RuntimeError(f'{address:x} did not return')

    def camera(self, c):
        uc = self.uc
        uc.mem_write(CAMERA_MATRIX_PTR, struct.pack('<I', 0))
        uc.mem_write(CAMERA_POS, struct.pack('<3f', *c['cam']))
        uc.mem_write(CAMERA_RIGHT, struct.pack('<3f', *c['right']))
        uc.mem_write(CAMERA_FORWARD, struct.pack('<3f', *c['forward']))
        uc.mem_write(CAMERA_UP, struct.pack('<3f', *c['up']))
        uc.mem_write(ACTIVE_CAM, struct.pack('<B', c['active']))
        uc.mem_write(CAM_MODES + 0x238 * c['active'], struct.pack('<h', c['mode']))
        uc.mem_write(TIMER_MS, struct.pack('<I', c['now']))
        uc.mem_write(PED + 0x44, struct.pack('<3f', *c['pedSpeed']))
        uc.mem_write(VEHICLE + 0x44, struct.pack('<3f', *c['vehSpeed']))


def rvec(rng, scale):
    return [f32(rng.uniform(-scale, scale)) for _ in range(3)]


def basis(rng):
    yaw, pitch = rng.uniform(-math.pi, math.pi), rng.uniform(-1.2, 1.2)
    forward = [math.cos(pitch) * -math.sin(yaw), math.cos(pitch) * math.cos(yaw), math.sin(pitch)]
    right = [math.cos(yaw), math.sin(yaw), 0.0]
    up = [right[1] * forward[2] - right[2] * forward[1], right[2] * forward[0] - right[0] * forward[2],
          right[0] * forward[1] - right[1] * forward[0]]
    return [f32(v) for v in right], [f32(v) for v in forward], [f32(v) for v in up]


def random_pool(rng, now):
    pool = []
    alive = rng.choice([0, 2, 4, 5, 7, 9, 10, 12, 15, 16])
    flags = [True] * alive + [False] * (16 - alive)
    rng.shuffle(flags)
    for flag in flags:
        pool.append({'start': rvec(rng, 50), 'end': rvec(rng, 50), 'existent': flag,
                     'created': (now - rng.randint(0, 400)) & 0xFFFFFFFF,
                     'lifetime': rng.choice([0, 1, 75, 150, 299, 300, 301, rng.randint(0, 0xFFFFFFFF)]),
                     'radius': f32(rng.uniform(0, 0.05)), 'transparency': rng.randint(0, 255)})
    return pool


def camera_case(rng):
    right, forward, up = basis(rng)
    return {'cam': rvec(rng, 40), 'right': right, 'forward': forward, 'up': up, 'active': rng.randint(0, 2),
            'mode': rng.choice(MODES), 'now': rng.choice([rng.randint(0, 5000), rng.randint(0, 0xFFFFFFFF)])}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe')
    parser.add_argument('fixture')
    parser.add_argument('--seed', type=int, default=319)
    args = parser.parse_args()
    oracle = Oracle(Path(args.exe))
    rng = random.Random(args.seed)
    lines = []
    sounds = 0
    for _ in range(4000):
        c = camera_case(rng)
        c['pedSpeed'] = [f32(rng.choice([0.0, 0.02, 0.04, 0.06, 0.2]) * rng.uniform(-1, 1)) for _ in range(3)]
        c['vehSpeed'] = [f32(rng.choice([0.0, 0.02, 0.2]) * rng.uniform(-1, 1)) for _ in range(3)]
        firer = rng.choice(['ped', 'veh', 'other'])
        c['ped'] = PED
        c['vehicle'] = VEHICLE if rng.random() < 0.4 else 0
        entity = {'ped': PED, 'veh': c['vehicle'] or VEHICLE, 'other': OTHER}[firer]
        # Most lines pass close to the camera, so the bullet-pass sound is reached often.
        cam, fwd = c['cam'], c['forward']
        side = [rng.uniform(-2.5, 2.5) * v for v in c['right']]
        lift = [rng.uniform(-2.5, 2.5) * v for v in c['up']]
        back, ahead = rng.uniform(-30, 5), rng.uniform(-5, 30)
        start = [f32(cam[i] + fwd[i] * back + side[i] + lift[i]) for i in range(3)]
        end = [f32(cam[i] + fwd[i] * ahead + side[i] * rng.uniform(0.5, 1.5) + lift[i]) for i in range(3)]
        if rng.random() < 0.1:
            end = list(start)
        c['rands'] = [rng.randint(0, 0x7FFF) for _ in range(3)]
        pool = random_pool(rng, c['now'])
        oracle.camera(c)
        oracle.write_pool(pool)
        PTR = RETURN + 0x1000
        oracle.uc.mem_write(PTR, struct.pack('<3f', *start))
        oracle.uc.mem_write(PTR + 0x10, struct.pack('<3f', *end))
        oracle.call(0x726AF0, [PTR, PTR + 0x10, 28, entity], c)
        after = oracle.read_pool()
        sound = oracle.sound
        sounds += sound is not None
        firer_player = entity == PED or (c['vehicle'] != 0 and entity == c['vehicle'])
        speed = c['vehSpeed'] if c['vehicle'] else c['pedSpeed']
        head = (f"impact now={c['now']} cam={vec(c['cam'])} right={vec(c['right'])} fwd={vec(c['forward'])} "
                f"up={vec(c['up'])} mode={c['mode']} player={int(firer_player)} speed={vec(speed)} "
                f"start={vec(start)} end={vec(end)} rands={','.join(map(str, c['rands']))}")
        lines.append(head + ' ' + pool_text(pool, 'in') + ' ' + pool_text_raw(after, 'out') +
                     f" used={oracle.used} sound={sound[0] if sound else -1},{hexf(sound[1]) if sound else '0'}")
    for _ in range(1500):
        now = rng.choice([rng.randint(0, 5000), rng.randint(0, 0xFFFFFFFF)])
        pool = random_pool(rng, now)
        oracle.write_pool(pool)
        oracle.uc.mem_write(TIMER_MS, struct.pack('<I', now))
        oracle.call(0x723FB0, [], {})
        after = oracle.read_pool()
        lines.append(f"update now={now} " + pool_text(pool, 'in') + ' alive=' + ''.join(str(t[6]) for t in after))
    for _ in range(3000):
        c = camera_case(rng)
        pool = [{'start': [0, 0, 0], 'end': [0, 0, 0], 'existent': False, 'created': 0, 'lifetime': 0, 'radius': 0,
                 'transparency': 0} for _ in range(16)]
        trace = {'start': rvec(rng, 50), 'end': rvec(rng, 50), 'existent': True,
                 'created': (c['now'] - rng.randint(0, 300)) & 0xFFFFFFFF,
                 'lifetime': rng.choice([300, 150, 75, rng.randint(1, 600)]),
                 'radius': f32(rng.choice([0.01, rng.uniform(0, 0.05)])), 'transparency': rng.choice([70, rng.randint(0, 255)])}
        pool[rng.randint(0, 15)] = trace
        oracle.write_pool(pool)
        oracle.uc.mem_write(CAMERA_MATRIX_PTR, struct.pack('<I', 0))
        oracle.uc.mem_write(CAMERA_POS, struct.pack('<3f', *c['cam']))
        oracle.uc.mem_write(TIMER_MS, struct.pack('<I', c['now']))
        oracle.call(0x723C10, [], {})
        verts = oracle.vertices[0] if oracle.vertices else []
        text = ';'.join(f'{hexf(x)},{hexf(y)},{hexf(z)},{col:08x}' for x, y, z, col in verts)
        lines.append(f"render now={c['now']} cam={vec(c['cam'])} start={vec(trace['start'])} end={vec(trace['end'])} "
                     f"created={trace['created']} lifetime={trace['lifetime']} radius={hexf(trace['radius'])} "
                     f"transparency={trace['transparency']} verts={text}")
    Path(args.fixture).parent.mkdir(parents=True, exist_ok=True)
    Path(args.fixture).write_text('\n'.join(lines) + '\n')
    print(f'{len(lines)} cases, {sounds} bullet-pass sounds')


def pool_text(pool, tag):
    return f'{tag}=' + '|'.join(
        f"{vec(t['start'])},{vec(t['end'])},{int(t['existent'])},{t['created']},{t['lifetime']},{hexf(t['radius'])},"
        f"{t['transparency']}" for t in pool)


def pool_text_raw(pool, tag):
    return f'{tag}=' + '|'.join(
        f"{vec(t[0:3])},{vec(t[3:6])},{t[6]},{t[7]},{t[8]},{hexf(t[9])},{t[10]}" for t in pool)


if __name__ == '__main__':
    main()
