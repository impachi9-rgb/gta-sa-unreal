"""Run the 1.0 US particle effects code in Unicorn on the user's effects.fxp; write a fixture for
tests/fx_comparison.cpp.

The executable's own loader reads the project line by line, FxManager_c::LoadFxProject's loop
(0x5C2420) around LoadFxSystemBP (0x5C1F50): FxSystemBP_c::Load, FxEmitterBP_c / FxPrimBP_c::Load,
FxInfoManager_c::Load with AddFxInfo and every info's and interpolation's Load. The loaded
blueprints are dumped field by field. Then, on those blueprints:

- interp: FxInterpInfoFloat_c / U255 / 32 / 255 ::GetVal at random times (inside, outside,
  looped), and FxInterpInfoFloat_c::GetVal(curve, time, span), the integral the emission rate uses;
- emission / movement / render: FxInfoManager_c::ProcessEmissionInfo, ProcessMovementInfo and
  ProcessRenderInfo of the fire and explosion emitters (with CWeather's wind and the CRT rand);
- emit: FxEmitter_c::CreateParticles of an emitter of a real FxSystem_c (FxSystem_c::Init), with the
  real CreateParticle and UpdateParticle: the emission intensity, how many particles, and every
  particle's state, then three more UpdateParticle steps of each;
- system: FxSystem_c::Play / PlayAndKill / Kill and a run of FxSystem_c::Update frames with the
  camera moving in and out of the cull distance and the frustum test answered by the case;
- sprites: after an emit case, FxEmitterBP_c::Render (0x4A2C40) of that emitter's particles for a
  random camera (with CCamera::m_mCameraMatrixOld's position and CTimer::ms_fTimeStep for the
  screen-space trails): every triangle Fx_c::RenderAddTri_ gets, positions and colours.

Replaced, and recorded where it matters: CFileMgr::ReadLine (the lines of the file), sscanf, sprintf,
RwTextureRead (the texture names), operator new and CMemoryMgr::Malloc (a bump heap; the FX memory
pool is a block of that heap), CRT rand (a recorded sequence), FxManager_c::GetParticle (a fresh
particle), FxFrustumInfo_c::IsCollision (the case's answer, its sphere recorded), the fire audio,
CWaterLevel::GetWaterLevel, Fx_c::RenderBegin / RenderEnd and the render states (nothing), Fx_c::
RenderAddTri_ (recorded). The RenderWare vector module's tables are built by its own open
callback, CMaths' sine table by InitMathsTables. Only generated data is written.

Usage: python tools/prepare_fx_oracle.py <gta_sa.exe> <effects.fxp> <fixture.txt> [--seed N] [--cases N]
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import struct

import prepare_collision_oracle as collision
import surfaces_handling_oracle
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import (UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_FPCW,
                               UC_X86_REG_MXCSR)

RETURN = collision.RETURN
STACK = collision.STACK
STORE_ST0 = RETURN + 0x200
RESULT = RETURN + 0x300
MALLOC = RETURN + 0x400
VECTOR_OPEN = 0x7EDE90
INIT_MATHS_TABLES = 0x59AC90
SIN_TABLE = 0xBB3E00
LOAD_SYSTEM_BP = 0x5C1F50
FX_MANAGER = 0xA9AE80
FX_POOL = 0xA9AF2C
FX_MATRICES, FX_MATRIX_INDEX = 0xA9AF0C, 0xA9AF08
WIND_DIR_PTR, WIND_PTR = 0xA9AEAC, 0xA9AEB0
WIND_DIR, WIND, RAIN = 0xC813E0, 0xC812F0, 0xC81324
SSE2_AVAILABLE = 0xC9C400
GETVAL = {0: 0x4A8470, 1: 0x4A8800, 2: 0x4A89C0, 3: 0x4A8B80}   # Float, U255, I1000, I128
GETVAL_INTEGRAL = 0x4A85C0
PROCESS_EMISSION, PROCESS_MOVEMENT, PROCESS_RENDER = 0x4A4960, 0x4A4A10, 0x4A4A80
SYSTEM_CTOR, SYSTEM_INIT, SYSTEM_UPDATE = 0x4AAF00, 0x4AA750, 0x4AAF70
PLAY, STOP, PLAY_AND_KILL, KILL = 0x4AA2F0, 0x4AA390, 0x4AA3D0, 0x4AA3F0
CREATE_PARTICLES, UPDATE_PARTICLE = 0x4A41E0, 0x4A21D0
EMITTER_RENDER, RENDER_BEGIN, RENDER_END, RENDER_ADD_TRI = 0x4A2C40, 0x4A13B0, 0x4A1600, 0x4A1410
CAMERA_OLD_POSITION, TIME_STEP = 0xB6FA14, 0xB7CB5C   # TheCamera.m_mCameraMatrixOld.pos, CTimer::ms_fTimeStep

# The interpolation class of each info type, as its constructor allocates it (checked against
# the loaded vtables of the interpolation members below).
INTERP_KIND = {
    0x1001: 0, 0x1004: 2, 0x1008: 2, 0x1010: 2, 0x1020: 0, 0x1040: 1, 0x1080: 0, 0x1100: 0, 0x1200: 0,
    0x2001: 2, 0x2002: 2, 0x2004: 2, 0x2008: 2, 0x2010: 2, 0x2020: 2, 0x2040: 2, 0x2080: 2, 0x2100: 0,
    0x2200: 0, 0x2400: 1, 0x4001: 1, 0x4002: 2, 0x4004: 3, 0x4008: 3, 0x4010: 1, 0x4020: 0, 0x4040: 0,
    0x4080: 2, 0x4100: 1, 0x4200: 1, 0x4400: 1, 0x8001: 1,
}
# The movement and render infos the port carries out; an emitter with others is left out of the
# cases that would run them.
MOVEMENT_PORTED = {0x2002, 0x2004, 0x2040, 0x2080, 0x2100}
RENDER_PORTED = {0x4001, 0x4002, 0x4004, 0x4008, 0x4010, 0x4020, 0x4040, 0x4200, 0x4400}
# The systems the game's fires and explosions play.
PORTED = ['explosion_small', 'explosion_molotov', 'explosion_medium', 'explosion_large', 'explosion_tiny',
          'explosion_fuel_car', 'fire', 'fire_med', 'fire_large', 'fire_car', 'fire_bike']


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def hexes(values):
    return ' '.join('%08x' % bits(v) for v in values)


class FxOracle(collision.Oracle):
    write = surfaces_handling_oracle.Oracle.write
    cstring = surfaces_handling_oracle.Oracle.cstring
    scan = surfaces_handling_oracle.Oracle.scan

    def __init__(self, executable):
        super().__init__(executable)
        self.lines = []
        self.line_index = 0
        self.textures = []
        self.rands = []
        self.rand_index = 0
        self.rng = random.Random(1)
        self.spheres = []
        self.visible = True
        self.created = []
        self.uc.mem_write(RETURN, b'\xC3' * 0x200)
        # fstp dword ptr [RESULT]: the float a function left on the x87 stack.
        self.uc.mem_write(STORE_ST0, b'\xd9\x1d' + struct.pack('<I', RESULT) + b'\x90\x90')
        self.uc.mem_write(MALLOC, b'\xC3')
        stubs = {
            0x5389B0: self.read_line, 0x8220AD: self.sscanf, 0x821BB5: lambda uc: self.ret(uc, 0, 0),
            0x7F3AC0: self.texture_read, 0x821195: self.new, 0x82119A: self.new, 0x72F420: self.new,
            MALLOC: self.new, 0x821B1E: self.rand, 0x823A0E: self.toupper, 0x4A93C0: self.get_particle, 0x4AA030: self.collision,
            0x4AAC90: lambda uc: self.ret(uc, 0, 0xC),
            RENDER_BEGIN: lambda uc: self.ret(uc, 0, 0), RENDER_END: lambda uc: self.ret(uc, 0, 0),
            RENDER_ADD_TRI: self.add_tri,
        }
        self.tris = []
        self.stubs = stubs
        for address in stubs:
            self.uc.hook_add(UC_HOOK_CODE, self.stub, begin=address, end=address)
        # __sse2_available and the SSE2 check: CRT pow takes its SSE2 path, as in the game.
        self.write(SSE2_AVAILABLE, '<II', 1, 1)
        # The RenderWare engine with the vector module (its open callback builds the sqrt tables)
        # and the matrix module's plain multiply (0x7F12F0).
        engine = self.alloc(bytes(0x1000))
        self.write(0xC97B24, '<I', engine)
        self.write(engine + 0x134, '<I', MALLOC)
        self.write(0xC979BC, '<I', 0x400)
        self.write(engine + 0x408, '<I', 0x7F12F0)
        # RwRenderStateSet (the device's fpRenderStateSet): nothing.
        self.write(engine + 0x20, '<I', RETURN + 0x20)  # a ret that is not the call's end
        self.call_raw(VECTOR_OPEN, engine, 0x200)
        self.call_raw(INIT_MATHS_TABLES)
        # The FX memory pool (FxMemoryPool_c::Init gives 1 MB) and the manager's scratch matrices.
        pool = self.alloc(bytes(0x400000))
        self.write(FX_POOL, '<III', pool, 0x400000, 0)
        for i in range(8):
            self.write(FX_MATRICES + 4 * i, '<I', self.alloc(bytes(0x40)))
        self.write(FX_MATRIX_INDEX, '<I', 0)
        self.write(WIND_DIR_PTR, '<I', WIND_DIR)
        self.write(WIND_PTR, '<I', WIND)
        self.top_mark = None

    # --- calls ------------------------------------------------------------------------------

    def call_raw(self, address, *args, ecx=None):
        self.uc.reg_write(UC_X86_REG_MXCSR, 0x1F80)
        return collision.Oracle.call(self, address, *args, ecx=ecx)

    def call_float(self, address, *args, ecx=None):
        self.call_raw(address, *args, ecx=ecx)
        self.uc.emu_start(STORE_ST0, STORE_ST0 + 6)
        return self.read(RESULT, '<f')[0]

    def arg(self, uc, index, fmt='<I'):
        sp = uc.reg_read(UC_X86_REG_ESP)
        return struct.unpack(fmt, uc.mem_read(sp + 4 + 4 * index, 4))[0]

    def ret(self, uc, value, pop):
        sp = uc.reg_read(UC_X86_REG_ESP)
        uc.reg_write(UC_X86_REG_EAX, value & 0xFFFFFFFF)
        uc.reg_write(UC_X86_REG_EIP, struct.unpack('<I', uc.mem_read(sp, 4))[0])
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)

    def stub(self, uc, address, size, user):
        self.stubs[address](uc)

    def read_line(self, uc):
        buffer = self.arg(uc, 1)
        if self.line_index >= len(self.lines):
            self.ret(uc, 0, 0)
            return
        line = self.lines[self.line_index]
        self.line_index += 1
        uc.mem_write(buffer, line.encode('latin-1')[:254] + b'\n\0')
        self.ret(uc, 1, 0)

    def sscanf(self, uc):
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda i: self.read(sp + 4 + 4 * i, '<I')[0]
        result = self.scan(self.cstring(arg(0)), self.cstring(arg(1)), lambda i: arg(i + 2))
        self.ret(uc, result, 0)

    def texture_read(self, uc):
        name = self.cstring(self.arg(uc, 0))
        block = self.alloc(name.encode('latin-1')[:31] + b'\0' + bytes(32))
        self.textures.append(name)
        self.ret(uc, block, 0)

    def toupper(self, uc):
        c = self.arg(uc, 0) & 0xFF
        self.ret(uc, c - 0x20 if 0x61 <= c <= 0x7A else c, 0)

    def new(self, uc):
        self.ret(uc, self.alloc(bytes(max(self.arg(uc, 0), 4))), 0)

    def rand(self, uc):
        value = self.rng.randrange(0, 0x8000)
        self.rands.append(value)
        self.ret(uc, value, 0)

    def get_particle(self, uc):
        self.created.append(self.alloc(bytes(0x40)))
        self.ret(uc, self.created[-1], 4)

    def add_tri(self, uc):
        # cdecl: three positions, three uv pairs, three RGBA colours (each byte in a dword).
        sp = uc.reg_read(UC_X86_REG_ESP)
        values = struct.unpack('<27I', uc.mem_read(sp + 4, 27 * 4))
        self.tris.append(values[:9] + tuple(v & 0xFF for v in values[15:27]))
        self.ret(uc, 0, 0)

    def collision(self, uc):
        sphere = self.arg(uc, 0)
        self.spheres.append(self.read(sphere, '<4f'))
        self.ret(uc, int(self.visible), 4)

    # --- loading ------------------------------------------------------------------------------

    def load_project(self, text):
        """LoadFxProject's loop: the first three lines, then LoadFxSystemBP while the line after a
        system and a blank is FX_SYSTEM_DATA:."""
        self.lines = text.replace('\r\n', '\n').split('\n')
        self.line_index = 3
        systems = []
        while self.line_index <= len(self.lines) and self.lines[self.line_index - 1].split()[:1] == ['FX_SYSTEM_DATA:']:
            self.textures = []
            bp = self.call_raw(LOAD_SYSTEM_BP, 0, 0, 0, 0, ecx=FX_MANAGER)
            systems.append((bp, list(self.textures)))
            self.line_index += 2
            if self.line_index > len(self.lines):
                break
        return systems

    def dump_interp(self, interp, kind):
        looped, keys, count = self.read(interp + 4, '<BbB')
        count = struct.unpack('<b', bytes([count]))[0]
        times_ptr, keys_ptr = self.read(interp + 8, '<II')
        times = list(self.read(times_ptr, '<%dH' % keys)) if keys > 0 and count > 0 else []
        values = []
        for curve in range(count):
            data, = self.read(keys_ptr + 4 * curve, '<I')
            if kind == 0:
                values.append(list(self.read(data, '<%dI' % keys)) if keys > 0 else [])
            else:
                values.append(list(self.read(data, '<%dH' % keys)) if keys > 0 else [])
        return looped, keys, count, times, values

    def dump(self, bp, textures):
        key, length, loop_min, loop_len, cull, play_mode, prims, prims_ptr, sphere = self.read(bp + 8, '<I3fHBbII')
        sphere_values = self.read(sphere, '<4f') if sphere else (0.0, 0.0, 0.0, 0.0)
        system = {'bp': bp, 'key': key, 'length': length, 'loopMin': loop_min, 'loopLen': loop_len, 'cull': cull,
                  'playMode': play_mode, 'sphere': 1 if sphere else 0, 'sphereValues': sphere_values, 'prims': []}
        for p in range(prims):
            prim, = self.read(prims_ptr + 4 * p, '<I')
            src, dst, alpha, matrix = self.read(prim + 5, '<BBBI')
            texture_names = []
            for texture in self.read(prim + 0xC, '<4I'):
                texture_names.append(self.cstring(texture) if texture else 'NULL')
            shorts = list(self.read(matrix, '<12h')) if matrix else [0] * 12
            infos_count, infos_ptr, movement, render = self.read(prim + 0x2C, '<iIbb')
            lod_start, lod_end, flat, haze = self.read(prim + 0x38, '<HHBB')
            infos = []
            for i in range(infos_count):
                info, = self.read(infos_ptr + 4 * i, '<I')
                type_, mode = self.read(info + 4, '<HB')
                infos.append({'address': info, 'type': type_, 'mode': mode,
                              'interp': self.dump_interp(info + 8, INTERP_KIND[type_])})
            system['prims'].append({'address': prim, 'src': src, 'dst': dst, 'alpha': alpha,
                                    'hasMatrix': 1 if matrix else 0, 'matrix': shorts,
                                    'textures': texture_names, 'movement': movement, 'render': render,
                                    'lod': (lod_start, lod_end), 'flat': flat, 'haze': haze, 'infos': infos})
        return system


def names(text):
    result = []
    lines = text.split('\n')
    for i, line in enumerate(lines):
        if line.startswith('NAME: ') and i >= 1 and lines[i - 1].startswith('FILENAME:'):
            result.append(line.split()[1])
    return result


def interp_time(rng, times):
    end = times[-1] / 256.0 if times else 1.0
    return f32(rng.choice([rng.uniform(0.0, max(end, 0.01)), rng.uniform(-0.5, end + 1.5), 0.0, end,
                           rng.choice(times) / 256.0 if times else 0.5, rng.uniform(0, 8.0)]))


def prepare(args):
    oracle = FxOracle(args.exe)
    text = args.project.read_text(encoding='latin-1')
    system_names = names(text)
    loaded = oracle.load_project(text)
    if len(loaded) != len(system_names):
        raise RuntimeError(f'loaded {len(loaded)} systems, the file names {len(system_names)}')
    systems = [oracle.dump(bp, tex) for bp, tex in loaded]
    rng = random.Random(args.seed)
    out = []
    table = oracle.read(SIN_TABLE, '<256I')
    out.append('sintable ' + ' '.join('%08x' % v for v in table))
    for index, (name, s) in enumerate(zip(system_names, systems)):
        sv = s['sphereValues']
        out.append(f"system {index} {name} {s['key']:08x} {hexes([s['length'], s['loopMin'], s['loopLen']])} "
                   f"{s['playMode']} {s['cull']} {s['sphere']} {hexes(sv)} {len(s['prims'])}")
        for p in s['prims']:
            out.append(f"prim {p['src']} {p['dst']} {p['alpha']} {p['hasMatrix']} "
                       + ' '.join(str(v) for v in p['matrix']) + ' ' + ' '.join(p['textures'])
                       + f" {p['lod'][0]} {p['lod'][1]} {p['flat']} {p['haze']} {len(p['infos'])} {p['movement']} {p['render']}")
            for info in p['infos']:
                looped, keys, count, times, values = info['interp']
                out.append(f"info {info['type']:04x} {info['mode']} {looped} {keys} {count} "
                           + ' '.join(str(t) for t in times) + ' | '
                           + ' | '.join(' '.join('%x' % v for v in curve) for curve in values))
    ported = [i for i, n in enumerate(system_names) if n in PORTED]
    kinds = lambda prim, mask: {info['type'] for info in prim['infos'] if info['type'] & 0xF000 == mask}
    pairs = [(si, pi) for si, s in enumerate(systems) for pi in range(len(s['prims']))]
    moves = {pair for pair in pairs if kinds(systems[pair[0]]['prims'][pair[1]], 0x2000) <= MOVEMENT_PORTED}
    draws = {pair for pair in pairs
             if {i['type'] for i in systems[pair[0]]['prims'][pair[1]]['infos'] if i['type'] & 0xC000} <= RENDER_PORTED}
    emits = sorted(moves)
    whole = [si for si in range(len(systems)) if systems[si]['prims']
             and all((si, pi) in moves for pi in range(len(systems[si]['prims'])))]
    counts = {'interp': 0, 'integral': 0, 'emission': 0, 'movement': 0, 'render': 0, 'emit': 0, 'sprites': 0,
              'system': 0}
    values_out = oracle.alloc(bytes(64))

    # Curves of every info of every system.
    for _ in range(args.cases):
        si = rng.randrange(len(systems))
        s = systems[si]
        if not s['prims']:
            continue
        pi = rng.randrange(len(s['prims']))
        prim = s['prims'][pi]
        if not prim['infos']:
            continue
        ii = rng.randrange(len(prim['infos']))
        info = prim['infos'][ii]
        looped, keys, count, times, values = info['interp']
        if count <= 0 or keys <= 0:
            continue
        kind = INTERP_KIND[info['type']]
        t = interp_time(rng, times)
        oracle.uc.mem_write(values_out, bytes(64))
        oracle.call_raw(GETVAL[kind], values_out, bits(t), ecx=info['address'] + 8)
        result = oracle.read(values_out, '<%df' % count)
        out.append(f'interp {si} {pi} {ii} {bits(t):08x} = {hexes(result)}')
        counts['interp'] += 1
        if kind == 0:
            curve = rng.randrange(count)
            # The integral reads the key before the first one when the time is before it; the
            # emission rate never asks for a time below zero.
            time = f32(abs(interp_time(rng, times)))
            span = f32(rng.choice([rng.uniform(0.0, 0.2), 0.0333333, rng.uniform(0.0, 2.0), time,
                                   rng.uniform(-0.1, 0.1)]))
            value = oracle.call_float(GETVAL_INTEGRAL, curve, bits(time), bits(span), ecx=info['address'] + 8)
            out.append(f'integral {si} {pi} {ii} {curve} {bits(time):08x} {bits(span):08x} = {bits(value):08x}')
            counts['integral'] += 1

    def weather(rng):
        wind = f32(rng.choice([0.0, rng.uniform(0.0, 1.0), rng.uniform(0.0, 3.0)]))
        rain = f32(rng.choice([0.0, 0.0, rng.uniform(0.0, 1.0)]))
        angle = rng.uniform(-math.pi, math.pi)
        direction = (f32(math.cos(angle)), f32(math.sin(angle)), f32(rng.choice([0.0, 0.1])))
        oracle.write(WIND, '<f', wind)
        oracle.write(RAIN, '<f', rain)
        oracle.write(WIND_DIR, '<3f', *direction)
        return wind, rain, direction

    block = oracle.alloc(bytes(0x200))
    for case in range(args.cases):
        si, pi = rng.choice(pairs) if case % 2 else (lambda s: (s, rng.randrange(len(systems[s]['prims']))))(rng.choice(ported))
        s = systems[si]
        prim = s['prims'][pi]
        manager = prim['address'] + 0x2C
        t = f32(rng.choice([rng.uniform(0.0, s['length'] + 0.5), 0.0, rng.uniform(0.0, 0.1), s['length']]))
        dt = f32(rng.choice([0.0333333, 0.02, rng.uniform(0.0, 0.1), 0.0]))
        use_const = rng.random() < 0.15
        oracle.uc.mem_write(block, bytes(0x200))
        oracle.call_raw(PROCESS_EMISSION, bits(t), bits(dt), bits(s['length']), int(use_const), block, ecx=manager)
        out.append(f'emission {si} {pi} {bits(t):08x} {bits(dt):08x} {int(use_const)} = '
                   + ' '.join('%08x' % v for v in oracle.read(block, '<26I')))
        counts['emission'] += 1
        if (si, pi) not in moves:
            continue

        mult = f32(rng.uniform(0.0, 1.0))
        wind, rain, direction = weather(rng)
        position = [f32(rng.uniform(-50, 50)) for _ in range(3)]
        velocity = [f32(rng.uniform(-5, 5)) for _ in range(3)]
        oracle.uc.mem_write(block, bytes(0x200))
        oracle.write(block, '<6f', *position, *velocity)
        oracle.rands = []
        oracle.call_raw(PROCESS_MOVEMENT, bits(t), bits(mult), bits(dt), bits(s['length']), 0, block, ecx=manager)
        result = oracle.read(block, '<10I') + oracle.read(block + 0x28, '<BB')
        out.append(f'movement {si} {pi} {bits(t):08x} {bits(mult):08x} {bits(dt):08x} {hexes(position)} '
                   f'{hexes(velocity)} {hexes((wind, rain) + direction)} {len(oracle.rands)} '
                   + ' '.join(str(r) for r in oracle.rands) + ' = ' + ' '.join('%08x' % v for v in result[:10])
                   + f' {result[10]} {result[11]}')
        counts['movement'] += 1
        if (si, pi) not in draws:
            continue

        oracle.uc.mem_write(block, bytes(0x200))
        oracle.call_raw(PROCESS_RENDER, bits(t), bits(mult), 0, bits(s['length']), 0, block, ecx=manager)
        c1 = oracle.read(block, '<4B')
        c2 = oracle.read(block + 4, '<4B')
        colour_type, = oracle.read(block + 8, '<i')
        sizes = oracle.read(block + 0xC, '<8I')
        trail, = oracle.read(block + 0x2C, '<i')
        trail_time, = oracle.read(block + 0x30, '<I')
        flags = oracle.read(block + 0x34, '<4B')
        flat = oracle.read(block + 0x38, '<3I') + oracle.read(block + 0x48, '<3I') + oracle.read(block + 0x58, '<3I')
        tail = oracle.read(block + 0x78, '<4b')
        direction = oracle.read(block + 0x7C, '<3I')
        out.append(f'render {si} {pi} {bits(t):08x} {bits(mult):08x} = ' + ' '.join(str(v) for v in c1 + c2)
                   + f' {colour_type} ' + ' '.join('%08x' % v for v in sizes) + f' {trail} '
                   + ' '.join(str(v) for v in flags) + ' ' + ' '.join(str(v) for v in tail)
                   + f' {trail_time:08x} ' + ' '.join('%08x' % v for v in flat + direction))
        counts['render'] += 1

    def new_system(si):
        system = oracle.alloc(bytes(0x110))
        oracle.call_raw(SYSTEM_CTOR, ecx=system)
        return system

    def init_system(system, si, matrix):
        m = oracle.alloc(struct.pack('<16f', *matrix[0:3], 0.0, *matrix[3:6], 0.0, *matrix[6:9], 0.0,
                                     *matrix[9:12], 0.0))
        oracle.call_raw(SYSTEM_INIT, systems[si]['bp'], m, 0, ecx=system)

    def random_matrix(rng):
        heading = rng.uniform(-math.pi, math.pi)
        c, s_ = math.cos(heading), math.sin(heading)
        position = [rng.uniform(-3000, 3000), rng.uniform(-3000, 3000), rng.uniform(0, 50)]
        if rng.random() < 0.3:
            position = [float(rng.randrange(-3000, 3000)), float(rng.randrange(-3000, 3000)), float(rng.randrange(0, 50))]
        if rng.random() < 0.5:
            values = [1, 0, 0, 0, 1, 0, 0, 0, 1] + position
        else:
            values = [c, s_, 0, -s_, c, 0, 0, 0, 1] + position
        return [f32(v) for v in values]

    def particle_dump(p):
        floats = oracle.read(p + 8, '<8I')
        bytes_ = oracle.read(p + 0x2C, '<12B')
        rotation, = oracle.read(p + 0x38, '<I')
        return ' '.join('%08x' % v for v in floats) + ' ' + ' '.join(str(v) for v in bytes_) + ' %08x' % rotation

    for case in range(args.cases // 2):
        if case % 2:
            si, pi = rng.choice(emits)
        else:
            si = rng.choice(ported)
            pi = rng.randrange(len(systems[si]['prims']))
        s = systems[si]
        if s['prims'][pi]['haze'] and rng.random() < 0.7:
            continue
        matrix = random_matrix(rng)
        system = new_system(si)
        init_system(system, si, matrix)
        wind, rain, direction = weather(rng)
        time_mult = rng.choice([1000, 1000, rng.randrange(200, 3000)])
        rate_mult = rng.choice([1000, 1000, 500, 750, rng.randrange(0, 3000)])
        distance = f32(rng.choice([rng.uniform(0, 5), rng.uniform(0, 60), 0.0]))
        intensity = f32(rng.choice([0.0, rng.uniform(0.0, 1.0)]))
        local = rng.random() < 0.2
        velocity = [f32(rng.choice([0.0, rng.uniform(-10, 10)])) for _ in range(3)]
        use_const = rng.random() < 0.1
        flags, = oracle.read(system + 0x62, '<B')
        flags = (flags & ~0x02) | (0x02 if local else 0)
        oracle.write(system + 0x52, '<B', int(use_const))
        oracle.write(system + 0x58, '<f', distance)
        oracle.write(system + 0x5E, '<HH', rate_mult, time_mult)
        oracle.write(system + 0x62, '<B', flags)
        oracle.write(system + 0x68, '<3f', *velocity)
        prims, = oracle.read(system + 0x78, '<I')
        emitter, = oracle.read(prims + 4 * pi, '<I')
        oracle.write(emitter + 0x10, '<f', intensity)
        oracle.write(s['prims'][pi]['address'] + 0x20, '<III', 0, 0, 0)
        t = f32(rng.choice([rng.uniform(0.0, s['length']), 0.0333333, s['length']]))
        oracle.write(system + 0x54, '<f', t)
        dt = f32(rng.choice([0.0333333, 0.0333333, 0.02, rng.uniform(0.0, 0.25)]))
        oracle.rands = []
        oracle.created = []
        oracle.call_raw(CREATE_PARTICLES, bits(t), bits(dt), ecx=emitter)
        after, = oracle.read(emitter + 0x10, '<I')
        line = (f'emit {si} {pi} {hexes(matrix)} {hexes((wind, rain) + direction)} {time_mult} {rate_mult} '
                f'{bits(distance):08x} {bits(intensity):08x} {int(local)} {int(use_const)} {hexes(velocity)} '
                f'{bits(t):08x} {bits(dt):08x} = {after:08x} {len(oracle.created)}')
        steps = [f32(rng.choice([0.0333333, 0.02, rng.uniform(0.0, 0.1)])) for _ in range(3)]
        dumps = []
        for p in oracle.created:
            states = [particle_dump(p)]
            for step in steps:
                dead = oracle.call_raw(UPDATE_PARTICLE, bits(step), p, ecx=s['prims'][pi]['address']) & 0xFF
                states.append(f'{dead} ' + particle_dump(p))
            dumps.append(' ; '.join(states))
        sprites = ''
        if (si, pi) in draws and oracle.created and not s['prims'][pi]['haze']:
            # A camera a few metres from the system looking about at it, its old position a step away.
            yaw, pitch = rng.uniform(-math.pi, math.pi), rng.uniform(-1.2, 1.2)
            at = [math.cos(pitch) * math.cos(yaw), math.cos(pitch) * math.sin(yaw), math.sin(pitch)]
            right = [math.sin(yaw), -math.cos(yaw), 0.0]
            up = [right[1] * at[2] - right[2] * at[1], right[2] * at[0] - right[0] * at[2],
                  right[0] * at[1] - right[1] * at[0]]
            distance = rng.uniform(1.0, 25.0)
            position = [matrix[9 + k] - at[k] * distance for k in range(3)]
            old = [position[k] + rng.choice([0.0, rng.uniform(-0.5, 0.5)]) for k in range(3)]
            camera_values = [f32(v) for v in right + up + at + position]
            old = [f32(v) for v in old]
            time_step = f32(rng.choice([1.0, 1.6666666, rng.uniform(0.1, 3.0)]))
            brightness = f32(rng.choice([1.0, 0.4, rng.uniform(0.4, 1.0)]))
            camera = oracle.alloc(bytes(0x10))
            frame = oracle.alloc(bytes(0x60))
            oracle.write(camera + 4, '<I', frame)
            oracle.write(frame + 0x10, '<3f', *camera_values[0:3])
            oracle.write(frame + 0x20, '<3f', *camera_values[3:6])
            oracle.write(frame + 0x30, '<3f', *camera_values[6:9])
            oracle.write(frame + 0x40, '<3f', *camera_values[9:12])
            oracle.write(CAMERA_OLD_POSITION, '<3f', *old)
            oracle.write(TIME_STEP, '<f', time_step)
            oracle.tris = []
            oracle.call_raw(EMITTER_RENDER, camera, 0, bits(brightness), 0, ecx=s['prims'][pi]['address'])
            sprites = (f' ~ {hexes(camera_values)} {hexes(old)} {bits(time_step):08x} {bits(brightness):08x} '
                       f'{len(oracle.tris)} ' + ' '.join(' '.join('%08x' % v for v in tri[:9]) + ' '
                                                      + ' '.join(str(v) for v in tri[9:]) for tri in oracle.tris))
            counts['sprites'] += 1
        out.append(line + ' ' + hexes(steps) + ' ' + str(len(oracle.rands)) + ' '
                   + ' '.join(str(r) for r in oracle.rands) + ' # ' + ' # '.join(dumps) + sprites)
        oracle.write(s['prims'][pi]['address'] + 0x20, '<III', 0, 0, 0)
        counts['emit'] += 1
        oracle.top = oracle.top_mark or oracle.top

    oracle.top_mark = oracle.top
    camera = oracle.alloc(bytes(0x10))
    frame = oracle.alloc(bytes(0x60))
    oracle.write(camera + 4, '<I', frame)
    for _ in range(args.cases // 8):
        oracle.top = oracle.top_mark + 0x80
        si = rng.choice(ported) if rng.random() < 0.6 else rng.choice(whole)
        s = systems[si]
        matrix = random_matrix(rng)
        # No system of effects.fxp has a loop gap: some cases give one (and play mode 2) to the
        # blueprint for their run, the fixture says which.
        saved = oracle.uc.mem_read(s['bp'] + 0x10, 0x0C)
        loop = ' noloop'
        if rng.random() < 0.3:
            loop_min = f32(rng.uniform(0.05, 1.0))
            loop_len = f32(loop_min + rng.choice([0.0, rng.uniform(0.0, 1.0)]))
            oracle.write(s['bp'] + 0x10, '<ff', loop_min, loop_len)
            oracle.write(s['bp'] + 0x1A, '<B', 2)
            loop = f' loop {bits(loop_min):08x} {bits(loop_len):08x}'
        system = new_system(si)
        init_system(system, si, matrix)
        wind, rain, direction = weather(rng)
        action = rng.choice(['play', 'play', 'playkill', 'stopped'])
        oracle.rands = []
        oracle.created = []
        if action == 'play':
            oracle.call_raw(PLAY, ecx=system)
        elif action == 'playkill':
            oracle.call_raw(PLAY_AND_KILL, ecx=system)
        use_const = rng.random() < 0.1
        const_time = rng.randrange(0, 512)
        oracle.write(system + 0x52, '<B', int(use_const))
        oracle.write(system + 0x5C, '<H', const_time)
        cull = s['cull'] / 256.0
        frames = rng.randrange(60, 160) if loop != ' noloop' or action == 'playkill' else rng.randrange(5, 60)
        line = f'update {si} {hexes(matrix)} {hexes((wind, rain) + direction)} {action} {int(use_const)} {const_time} {frames}' + loop
        steps = []
        centre = matrix[9:12]
        for f in range(frames):
            kill = rng.random() < 0.03
            if kill:
                oracle.call_raw(KILL, ecx=system)
            near = rng.random() < 0.7
            r = rng.uniform(0, cull * 0.9) if near else rng.uniform(cull, cull + 30)
            lift = 1.0
            if rng.random() < 0.15:
                r, lift = cull, 0.0   # exactly at the cull distance
            camera_position = [f32(centre[0] + r), f32(centre[1]), f32(centre[2] + lift)]
            oracle.write(frame + 0x40, '<3f', *camera_position)
            oracle.visible = rng.random() < 0.85
            dt = f32(rng.choice([0.0333333, 0.0333333, 0.02, rng.uniform(0.0, 0.1)]))
            before_rands, before_created = len(oracle.rands), len(oracle.created)
            oracle.spheres = []
            result = oracle.call_raw(SYSTEM_UPDATE, camera, bits(dt), ecx=system) & 0xFF
            time_, = oracle.read(system + 0x54, '<I')
            play, kill_status = oracle.read(system + 0x50, '<BB')
            flag_bits, = oracle.read(system + 0x62, '<B')
            loop_interval, = oracle.read(system + 0x64, '<I')
            distance, = oracle.read(system + 0x58, '<I')
            prims, = oracle.read(system + 0x78, '<I')
            intensities = [oracle.read(oracle.read(prims + 4 * p, '<I')[0] + 0x10, '<I')[0] for p in range(len(s['prims']))]
            sphere = oracle.spheres[0] if oracle.spheres else (0.0, 0.0, 0.0, 0.0)
            steps.append(f'{int(kill)} {hexes(camera_position)} {int(oracle.visible)} {bits(dt):08x} {result} '
                         f'{time_:08x} {play} {kill_status} {flag_bits & 0x1A} {loop_interval:08x} {distance:08x} '
                         + ' '.join('%08x' % v for v in intensities)
                         + f' {len(oracle.created) - before_created} {len(oracle.rands) - before_rands} '
                         f'{len(oracle.spheres)} {hexes(sphere)}')
            for p in range(len(s['prims'])):
                oracle.write(s['prims'][p]['address'] + 0x20, '<III', 0, 0, 0)
        out.append(line + ' ' + str(len(oracle.rands)) + ' ' + ' '.join(str(r) for r in oracle.rands) + ' # '
                   + ' # '.join(steps))
        counts['system'] += 1
        oracle.uc.mem_write(s['bp'] + 0x10, bytes(saved))

    args.output.write_text('\n'.join(out) + '\n', encoding='ascii', newline='\n')
    identity = {'executable_sha256': collision.EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'seed': args.seed,
                'effects_sha256': hashlib.sha256(args.project.read_bytes()).hexdigest(), 'counts': counts,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original FX loader, curves, infos, emitter and system update'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{len(systems)} systems; ' + ', '.join(f'{k} {v}' for k, v in counts.items()))


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('project', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--seed', type=int, default=0x46580001)
    parser.add_argument('--cases', type=int, default=3000)
    prepare(parser.parse_args())
