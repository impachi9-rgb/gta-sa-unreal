"""Run the 1.0 US weather effects in Unicorn and write a fixture for tests/weather_fx_comparison.cpp.

Executes, as original code (docs/notes/weather-fx.ru.md):
  - CWeather::RenderRainStreaks (0x72AF70) up to RwIm3DTransform: the streak arrays and the
    line vertices;
  - CWeather::AddRain (0x72A9A0) with AddSandStormParticles (0x72A820) and FxPrtMult_c's
    constructor: every FxSystem_c::AddParticle call (recorded, not run);
  - CClouds::MovingFogInit (0x713660), MovingFogRender (0x716C90) with MovingFog_Update and
    MovingFog_Create: the fog quads handed to RwIm3DTransform and the slots;
  - CPostEffects::HeatHazeFX (0x701780) with HeatHazeFXInit (0x701450), normal mode: the
    RwIm2D vertices and the particles;
  - CCoronas::RenderReflections (0x6FB630): the corona flags and heights and every
    CSprite::RenderBufferedOneXLUSprite call.
rand, the camera's look queries, the player and vehicle lookups, CWorld::ProcessVerticalLine,
CSprite::CalcScreenCoors and the RenderWare calls are Python stubs that answer from the case and
record their inputs. Each case runs several calls on one state with rand continuing (the MSVC
LCG from the case's seed). Only generated data is written; no executable bytes are stored.

Usage: python tools/prepare_weather_fx_oracle.py <gta_sa.exe> <fixture.txt> [--seed N] [--cases N]
"""
import argparse
import math
from pathlib import Path
import random
import struct

import prepare_vehicle_damage_oracle as base
from prepare_vehicle_damage_oracle import f32, fmt_f, RETURN, STACK, HEAP
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_ECX, UC_X86_REG_ESP, UC_X86_REG_FPCW, UC_X86_REG_EIP

STUBS = RETURN + 0x3000
RW_ENGINE = 0xC97B24
CODE_PAUSE, FRAME, TIME_STEP = 0xB7CB48, 0xB7CB4C, 0xB7CB5C
CAMERA_MATRIX, CAMERA_PLACEMENT = 0xB6F03C, 0xB6F02C
CAMERA_FORWARD, CAMERA_ORIENTATION = 0xB6F9AC, 0xB6F178
RAIN, WIND, WIND_DIR, UNDERWATER = 0xC81324, 0xC812F0, 0xC813E0, 0xC8132C
FOGGY_SF, WET_ROADS, FOG_REDUCTION, CURR_AREA = 0xC812FC, 0xC81308, 0xB79E48, 0xB72914
STREAK_STRENGTH = 0xC812B0
STREAK_ARRAYS = (0xC81420, 0xC8141C, 0xC81418, 0xC81414)
RAINED_RECENTLY, STREAM_TIMER, HAZE_ALPHA = 0xC81328, 0x8D5EAC, 0xC81410
FX_SAND2, FX_SPLASH = 0xA9AE1C, 0xA9AE30
FOG_USED, FOG_POS, FOG_SIZE, FOG_INT, FOG_MAX, FOG_SPEED = 0xC6C158, 0xC6C2B8, 0xC6D320, 0xC6D898, 0xC6DE10, 0xC6E394
FOG_FX = 0x8D5798
SKY_BOTTOM = 0xB7C4CA
SCENE_CAMERA, FRAME_RASTER, SCREEN_W, SCREEN_H = 0xC1703C, 0xC402D8, 0xC17044, 0xC17048
HH = dict(type=0xC402BC, last=0x8D50E4, intensity=0x8D50E8, shift=0xC402C0, smin=0x8D50EC, smax=0x8D50F0,
          sizes=0xC40304, x=0xC3FE08, y=0xC3FB38, s=0xC3F868, mask=0xC402BB)
CORONAS = 0xC3E058

RENDER_RAIN_STREAKS, ADD_RAIN, FOG_INIT, FOG_RENDER = 0x72AF70, 0x72A9A0, 0x713660, 0x716C90
HEAT_HAZE, REFLECTIONS = 0x701780, 0x6FB630


class Oracle(base.Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.uc.mem_map(0x6000000, 0x1000000)
        handlers = {
            0x821B1E: self.rand,
            0x72DDB0: lambda uc: self.ret(uc, int(self.case['camNoRain']), 0),
            0x72DDC0: lambda uc: self.ret(uc, int(self.case['playerNoRain']), 0),
            0x821195: self.new,
            STUBS + 0x40: lambda uc: self.ret(uc, 1, 0),        # RwRenderStateSet / Get
            0x7EF450: self.im3d_transform,
            0x7EF550: lambda uc: self.ret(uc, 1, 0),
            0x7EF6B0: lambda uc: self.ret(uc, 1, 0),
            0x7EF520: lambda uc: self.ret(uc, 1, 0),
            0x56E210: lambda uc: self.ret(uc, self.player, 0),
            0x56E0D0: lambda uc: self.ret(uc, self.vehicle, 0),
            0x50AE60: lambda uc: self.ret(uc, int(self.case['lookingLRB']), 0),
            0x6D25D0: lambda uc: self.ret(uc, int(self.case['roof']), 0),
            0x5674E0: self.vertical_line,
            0x4AA440: self.add_particle,
            0x700CC0: lambda uc: self.ret(uc, 0, 0),
            0x700D70: lambda uc: self.ret(uc, 0, 0),
            0x700E00: lambda uc: self.ret(uc, 0, 0),
            0x7EE180: lambda uc: self.ret(uc, 0, 0),
            0x7FB060: lambda uc: self.ret(uc, 0, 0),
            0x7FAF50: lambda uc: self.ret(uc, 0, 0),
            0x7FB110: lambda uc: self.ret(uc, 0, 0),
            0x619450: lambda uc: self.ret(uc, 1, 0),
            0x734EA0: self.im2d_indexed,
            0x70CFB0: lambda uc: self.ret(uc, 0, 0),
            0x70CF20: lambda uc: self.ret(uc, 0, 0),
            0x70CE30: self.calc_screen,
            0x70E4A0: self.buffered_sprite,
        }
        for address, handler in handlers.items():
            if address >= STUBS:
                self.uc.mem_write(address, b'\xC3')
            if address not in self.stubs:
                self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=address, end=address)
            self.stubs[address] = handler
        self.big = 0x6000000

    # --- common ---
    def reset(self, case):
        self.case, self.top, self.events = case, HEAP, []
        self.big = 0x6000000
        self.state = case['seed'] & 0xFFFFFFFF
        table = self.alloc(0x100)
        self.write(table + 0x18, '<f', 0.0)
        self.write(table + 0x20, '<I', STUBS + 0x40)
        self.write(table + 0x24, '<I', STUBS + 0x40)
        self.write(RW_ENGINE, '<I', table)
        self.matrix = self.alloc(0x48)
        self.write(CAMERA_MATRIX, '<I', self.matrix)
        self.write(CODE_PAUSE, '<B', 0)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)

    def call(self, address, *args, ecx=None):
        self.write(STACK, '<' + 'I' * (len(args) + 1), RETURN, *args)
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        if ecx is not None:
            self.uc.reg_write(UC_X86_REG_ECX, ecx)
        self.uc.emu_start(address, RETURN, count=200_000_000)
        if self.uc.reg_read(UC_X86_REG_EIP) != RETURN:
            raise RuntimeError(f'{address:x} did not return')

    def use(self, c, call):
        self.case = dict(c, **{k: list(v) if isinstance(v, list) else v for k, v in call.items()})

    def rand(self, uc):
        self.state = (self.state * 214013 + 2531011) & 0xFFFFFFFF
        self.ret(uc, (self.state >> 16) & 0x7FFF, 0)

    def new(self, uc):
        size = self.arg(uc, 0)
        address = self.big
        self.uc.mem_write(address, bytes(size))
        self.big += (size + 15) & ~15
        self.ret(uc, address, 0)

    def camera(self, c):
        right, forward, up, pos = c['right'], c['fwd'], c['up'], c['cam']
        self.write(self.matrix, '<4f4f4f4f', *right, 0, *forward, 0, *up, 0, *pos, 0)
        self.write(CAMERA_PLACEMENT, '<3f', *pos)
        self.write(CAMERA_FORWARD, '<3f', *forward)
        self.write(CAMERA_ORIENTATION, '<f', c['orientation'])

    def weather(self, c):
        self.write(RAIN, '<f', c['rain'])
        self.write(WIND, '<f', c['wind'])
        self.write(WIND_DIR, '<3f', *c['windDir'])
        self.write(UNDERWATER, '<f', c['uw'])
        self.write(CURR_AREA, '<i', c['area'])
        self.write(TIME_STEP, '<f', c['timeStep'])

    def im3d_transform(self, uc):
        verts, count = self.arg(uc, 0), self.arg(uc, 1)
        for i in range(count):
            x, y, z = self.read(verts + 0x24 * i, '<3f')
            colour, = self.read(verts + 0x24 * i + 0x18, '<I')
            u, v = self.read(verts + 0x24 * i + 0x1C, '<2f')
            self.events.append(('v3', x, y, z, colour, u, v))
        self.ret(uc, 1, 0)

    def im2d_indexed(self, uc):
        verts, count = self.arg(uc, 1), self.arg(uc, 2)
        for i in range(count):
            x, y = self.read(verts + 0x1C * i, '<2f')
            colour, = self.read(verts + 0x1C * i + 0x10, '<I')
            u, v = self.read(verts + 0x1C * i + 0x14, '<2f')
            self.events.append(('v2', x, y, colour, u, v))
        self.ret(uc, 1, 0)

    def vertical_line(self, uc):
        origin = self.read(self.arg(uc, 0), '<3f')
        z_end, = struct.unpack('<f', struct.pack('<I', self.arg(uc, 1)))
        answer = self.case['lines'].pop(0) if self.case['lines'] else None
        self.events.append(('line',) + origin + (z_end, answer))
        if answer is None:
            self.ret(uc, 0, 0)
        else:
            self.write(self.arg(uc, 2) + 8, '<f', answer)
            self.ret(uc, 1, 0)

    def add_particle(self, uc):
        system = uc.reg_read(UC_X86_REG_ECX)
        name = {0x1111: 'Sand2', 0x2222: 'Splash'}.get(system, '?')
        pos = self.read(self.arg(uc, 0), '<3f')
        vel = self.read(self.arg(uc, 1), '<3f')
        time_since, = struct.unpack('<f', struct.pack('<I', self.arg(uc, 2)))
        mult = self.read(self.arg(uc, 3), '<7f')
        rot, bright, light = (struct.unpack('<f', struct.pack('<I', self.arg(uc, k)))[0] for k in (4, 5, 6))
        local = self.arg(uc, 7) & 0xFF
        self.events.append(('prt', name) + pos + vel + (time_since,) + mult + (rot, bright, light, local))
        self.ret(uc, 0, 0x20)

    def calc_screen(self, uc):
        point = self.read(self.arg(uc, 0), '<3f')
        answer = self.case['screens'].pop(0)
        self.events.append(('screen',) + point)
        ok, x, y, z, w, h = answer
        self.write(self.arg(uc, 1), '<3f', x, y, z)
        self.write(self.arg(uc, 2), '<f', w)
        self.write(self.arg(uc, 3), '<f', h)
        self.ret(uc, ok, 0)

    def buffered_sprite(self, uc):
        values = [self.arg(uc, k) for k in range(11)]
        x, y, z, w, h = (struct.unpack('<f', struct.pack('<I', v))[0] for v in values[:5])
        r, g, b = (values[k] & 0xFF for k in (5, 6, 7))
        intensity = values[8] & 0xFFFF
        recip, = struct.unpack('<f', struct.pack('<I', values[9]))
        self.events.append(('sprite', x, y, w, h, r, g, b, intensity, recip))
        self.ret(uc, 0, 0)

    # --- runs ---
    def streaks(self, c, calls):
        self.reset(c)
        for k in range(4):
            self.write(STREAK_ARRAYS[k], '<I', 0)
        self.write(STREAK_STRENGTH, '<I', 0)
        lines = []
        for call in calls:
            self.use(c, call)
            self.events = []
            self.camera(call)
            self.weather(call)
            self.write(CODE_PAUSE, '<B', call['paused'])
            self.write(FOG_REDUCTION, '<i', call['fogReduction'])
            self.call(RENDER_RAIN_STREAKS)
            current, = self.read(STREAK_STRENGTH, '<I')
            px, = self.read(STREAK_ARRAYS[0], '<I')
            state = [current, 1 if px else 0]
            if px:
                xs = self.read(px, '<32i')
                ys = self.read(self.read(STREAK_ARRAYS[1], '<I')[0], '<32i')
                zs = self.read(self.read(STREAK_ARRAYS[2], '<I')[0], '<32i')
                ss = self.read(self.read(STREAK_ARRAYS[3], '<I')[0], '<32B')
                for i in range(32):
                    state += [xs[i], ys[i], zs[i], ss[i]]
            lines.append((call, state, list(self.events)))
        return lines

    def rain(self, c, calls):
        self.reset(c)
        self.write(RAINED_RECENTLY, '<i', 0)
        self.write(STREAM_TIMER, '<i', 800)
        self.write(HAZE_ALPHA, '<f', 0.0)
        self.write(FX_SAND2, '<I', 0x1111)
        self.write(FX_SPLASH, '<I', 0x2222)
        out = []
        for call in calls:
            self.use(c, call)
            self.events = []
            self.camera(call)
            self.weather(call)
            self.player = 0
            if call['player']:
                self.player = self.alloc(0x800)
                self.write(self.player + 0x2F, '<B', call['playerArea'])
            self.vehicle = self.alloc(0x800) if call['vehicle'] else 0
            self.call(ADD_RAIN)
            state = (self.read(RAINED_RECENTLY, '<i')[0], self.read(STREAM_TIMER, '<i')[0],
                     self.read(HAZE_ALPHA, '<f')[0])
            out.append((call, state, list(self.events)))
        return out

    def fog(self, c, calls):
        self.reset(c)
        self.call(FOG_INIT)
        self.write(FOG_FX, '<f', 1.0)
        texture = self.alloc(0x10)
        self.write(0xC6AA7C, '<I', texture)
        out = []
        for call in calls:
            self.use(c, call)
            self.events = []
            self.camera(call)
            self.weather(call)
            self.write(FOGGY_SF, '<f', call['fsf'])
            self.write(SKY_BOTTOM, '<3H', *call['sky'])
            self.player = self.alloc(0x800)
            self.write(self.player + 0x2F, '<B', call['playerArea'])
            self.call(FOG_RENDER)
            used = self.read(FOG_USED, '<350B')
            pos = self.read(FOG_POS, '<1050f')
            size = self.read(FOG_SIZE, '<350f')
            inten = self.read(FOG_INT, '<350f')
            mx = self.read(FOG_MAX, '<350f')
            sp = self.read(FOG_SPEED, '<350f')
            slots = [(i, pos[3 * i], pos[3 * i + 1], pos[3 * i + 2], size[i], inten[i], mx[i], sp[i])
                     for i in range(350) if used[i]]
            out.append((call, (self.read(FOG_FX, '<f')[0], slots), list(self.events)))
        return out

    def heat_haze(self, c, calls):
        self.reset(c)
        raster = self.alloc(0x40)
        self.write(raster + 0x14, '<i', 0x20)
        camera = self.alloc(0x100)
        self.write(camera + 0x60, '<I', raster)
        self.write(camera + 0x80, '<f', c['near'])
        self.write(SCENE_CAMERA, '<I', camera)
        frame = self.alloc(0x40)
        self.write(frame + 0xC, '<2i', c['width'], c['height'])
        self.write(FRAME_RASTER, '<I', frame)
        self.write(SCREEN_W, '<2i', c['width'], c['height'])
        self.write(HH['type'], '<i', c['type'])
        self.write(HH['last'], '<i', -1)
        self.write(HH['mask'], '<B', 0)
        out = []
        for call in calls:
            self.use(c, call)
            self.events = []
            self.write(TIME_STEP, '<f', call['timeStep'])
            self.call(HEAT_HAZE, struct.unpack('<I', struct.pack('<f', call['intensity']))[0], 0)
            hp = (self.read(HH['x'], '<180i'), self.read(HH['y'], '<180i'), self.read(HH['s'], '<180i'))
            out.append((call, hp, list(self.events)))
        return out

    def reflections(self, c, calls):
        self.reset(c)
        self.uc.mem_write(CORONAS, bytes(64 * 0x3C))
        texture = self.alloc(0x10)
        self.write(0xC3E00C, '<I', texture)
        camera = self.alloc(0x100)
        self.write(camera + 0x80, '<f', c['near'])
        self.write(SCENE_CAMERA, '<I', camera)
        for slot, corona in c['coronas'].items():
            a = CORONAS + slot * 0x3C
            self.write(a, '<3f', *corona['pos'])
            self.write(a + 0xC, '<I', corona['id'])
            self.write(a + 0x14, '<f', corona['size'])
            self.write(a + 0x1C, '<f', corona['far'])
            self.write(a + 0x24, '<f', corona['height'])
            self.write(a + 0x2C, '<4B', corona['r'], corona['g'], corona['b'], corona['i'])
            self.write(a + 0x30, '<B', corona['faded'])
            self.write(a + 0x33, '<B', corona['refl'])
            self.write(a + 0x36, '<B', 4 if corona['valid'] else 0)
        out = []
        for call in calls:
            self.use(c, call)
            self.events = []
            self.write(CAMERA_PLACEMENT, '<3f', *call['cam'])
            self.write(self.matrix + 0x30, '<3f', *call['cam'])
            self.write(WET_ROADS, '<f', call['wet'])
            self.write(FRAME, '<I', call['frame'])
            self.call(REFLECTIONS)
            state = []
            for slot in sorted(c['coronas']):
                a = CORONAS + slot * 0x3C
                state.append((slot, self.read(a + 0x24, '<f')[0], (self.read(a + 0x36, '<B')[0] >> 2) & 1))
            out.append((call, state, list(self.events)))
        return out


# --- case generation ---

def unit_vector(rng):
    while True:
        v = [rng.uniform(-1, 1) for _ in range(3)]
        n = math.sqrt(sum(x * x for x in v))
        if 0.2 < n <= 1:
            return tuple(f32(x / n) for x in v)


def camera_axes(rng):
    heading = rng.uniform(-math.pi, math.pi)
    pitch = rng.uniform(-0.6, 0.6)
    fwd = (math.sin(heading) * math.cos(pitch), math.cos(heading) * math.cos(pitch), math.sin(pitch))
    right = (math.cos(heading), -math.sin(heading), 0.0)
    up = (right[1] * fwd[2] - right[2] * fwd[1], right[2] * fwd[0] - right[0] * fwd[2],
          right[0] * fwd[1] - right[1] * fwd[0])
    return (tuple(f32(v) for v in right), tuple(f32(v) for v in fwd), tuple(f32(v) for v in up),
            f32(math.atan2(fwd[0], fwd[1])))


def base_call(rng, cam):
    right, fwd, up, orientation = camera_axes(rng)
    return {
        'cam': cam, 'right': right, 'fwd': fwd, 'up': up, 'orientation': orientation,
        'rain': f32(rng.choice([0.0, 0.05, 0.1, 0.25, 0.5, 1.0, 1.0, rng.uniform(0, 1), rng.uniform(1, 1.5)])),
        'wind': f32(rng.choice([0.0, 0.5, 1.0, 1.01, 1.5, rng.uniform(0, 2)])),
        'windDir': tuple(f32(rng.uniform(-1, 1)) for _ in range(3)),
        'uw': f32(rng.choice([0.0, 0.0, 0.0, 0.3, 0.6, -0.1])),
        'area': rng.choice([0, 0, 0, 0, 0, 1]),
        'timeStep': f32(rng.choice([1.0, 1.0, 0.5, rng.uniform(0.2, 3)])),
        'camNoRain': rng.random() < 0.1, 'playerNoRain': rng.random() < 0.1,
    }


def streak_calls(rng):
    cam = (f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-3000, 3000)), f32(rng.choice([rng.uniform(-5, 200), 899.9, 901.0])))
    calls = []
    for _ in range(rng.randrange(20, 80)):
        call = base_call(rng, cam)
        call['uw'] = f32(0.0) if rng.random() < 0.9 else call['uw']
        call['area'] = 0 if rng.random() < 0.95 else call['area']
        call['camNoRain'] = rng.random() < 0.03
        call['playerNoRain'] = rng.random() < 0.03
        call['paused'] = 1 if rng.random() < 0.03 else 0
        call['fogReduction'] = rng.choice([0, 0, 0, 10, 32, 64])
        if rng.random() < 0.5:
            cam = tuple(f32(cam[k] + rng.uniform(-6, 6)) for k in range(3))
            call['cam'] = cam
        calls.append(call)
    return calls


def rain_calls(rng):
    cam = (f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-3000, 3000)), f32(rng.choice([rng.uniform(-5, 200), 899.9, 901.0])))
    calls = []
    for _ in range(rng.randrange(10, 40)):
        call = base_call(rng, cam)
        call['uw'] = f32(0.0) if rng.random() < 0.85 else call['uw']
        call['area'] = 0 if rng.random() < 0.9 else call['area']
        call['camNoRain'] = rng.random() < 0.05
        call['playerNoRain'] = rng.random() < 0.05
        call['player'] = rng.random() < 0.95
        call['playerArea'] = 0 if rng.random() < 0.9 else 3
        call['vehicle'] = rng.random() < 0.3
        call['lookingLRB'] = rng.random() < 0.2
        call['roof'] = rng.random() < 0.5
        call['lines'] = [None if rng.random() < 0.2 else f32(rng.uniform(-45, 45)) for _ in range(12)]
        calls.append(call)
    return calls


def fog_calls(rng):
    cam = (f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-3000, 3000)), f32(rng.uniform(0, 100)))
    calls = []
    fsf = f32(rng.choice([1.0, 1.0, 0.5, rng.uniform(0, 1)]))
    for _ in range(rng.randrange(10, 50)):
        call = base_call(rng, cam)
        call['uw'] = f32(0.0) if rng.random() < 0.9 else f32(rng.choice([0.5, 0.535, 0.6]))
        call['area'] = 0 if rng.random() < 0.95 else 1
        call['playerArea'] = 0 if rng.random() < 0.95 else 2
        call['camNoRain'] = rng.random() < 0.2
        call['playerNoRain'] = call['camNoRain'] and rng.random() < 0.8
        call['fsf'] = fsf if rng.random() < 0.95 else f32(0.0)
        call['sky'] = tuple(rng.randrange(0, 256) for _ in range(3))
        call['timeStep'] = f32(rng.choice([1.0, 1.0, 5.0, 20.0, rng.uniform(0.2, 3)]))
        if rng.random() < 0.5:
            cam = tuple(f32(cam[k] + rng.uniform(-30, 30)) for k in range(3))
            call['cam'] = cam
        calls.append(call)
    return calls


def heat_calls(rng):
    calls = []
    for _ in range(rng.randrange(5, 30)):
        calls.append({'intensity': f32(rng.choice([1.0, 0.5, 0.0, 1.2, -0.1, rng.uniform(0, 1)])),
                      'timeStep': f32(rng.choice([1.0, 1.0, 0.5, rng.uniform(0.2, 3)]))})
    return calls


def corona_case(rng):
    cam = (f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-3000, 3000)), f32(rng.uniform(0, 60)))
    coronas = {}
    for slot in rng.sample(range(64), rng.randrange(1, 12)):
        coronas[slot] = {
            'pos': (f32(cam[0] + rng.uniform(-60, 60)), f32(cam[1] + rng.uniform(-60, 60)), f32(cam[2] + rng.uniform(-20, 25))),
            'id': rng.choice([0, rng.randrange(1, 1 << 30)]) if rng.random() < 0.1 else rng.randrange(1, 1 << 30),
            'size': f32(rng.uniform(0.2, 4)), 'far': f32(rng.choice([150.0, 50.0, rng.uniform(5, 300)])),
            'height': f32(rng.uniform(-5, 30)), 'r': rng.randrange(256), 'g': rng.randrange(256), 'b': rng.randrange(256),
            'i': rng.choice([0, 255, rng.randrange(256)]), 'faded': rng.choice([0, 255, rng.randrange(256)]),
            'refl': rng.choice([0, 1, 1]), 'valid': rng.random() < 0.5,
        }
    calls = []
    frame = rng.randrange(0, 1 << 20)
    for _ in range(rng.randrange(3, 20)):
        calls.append({'cam': cam, 'wet': f32(rng.choice([0.0, 1.0, 0.5, rng.uniform(0, 1)])), 'frame': frame,
                      'lines': [None if rng.random() < 0.3 else f32(rng.uniform(-30, 60)) for _ in range(64)],
                      'screens': [(int(rng.random() < 0.9), f32(rng.uniform(0, 640)), f32(rng.uniform(0, 480)),
                                   f32(rng.choice([rng.uniform(0.5, 80), 27.5, 55.0])), f32(rng.uniform(1, 400)),
                                   f32(rng.uniform(1, 400))) for _ in range(64)]})
        frame += rng.randrange(1, 18)
    return {'cam': cam, 'coronas': coronas, 'near': f32(rng.choice([0.1, 0.3, 1.0, rng.uniform(0.05, 2)]))}, calls


# --- output ---

def h(v):
    return fmt_f(v)


def vec(v):
    return ' '.join(fmt_f(x) for x in v)


def common_inputs(call):
    return ' '.join([vec(call['cam']), vec(call['right']), vec(call['fwd']), vec(call['up']), h(call['orientation']),
                     h(call['rain']), h(call['wind']), vec(call['windDir']), h(call['uw']), str(call['area']),
                     h(call['timeStep']), str(int(call['camNoRain'])), str(int(call['playerNoRain']))])


def event_words(events):
    words = [str(len(events))]
    for e in events:
        kind = e[0]
        if kind == 'v3':
            words += ['v3', vec(e[1:4]), f'{e[4]:08x}', h(e[5]), h(e[6])]
        elif kind == 'v2':
            words += ['v2', h(e[1]), h(e[2]), f'{e[3]:08x}', h(e[4]), h(e[5])]
        elif kind == 'line':
            words += ['line', vec(e[1:4]), h(e[4]), '-' if e[5] is None else h(e[5])]
        elif kind == 'prt':
            words += ['prt', e[1]] + [h(x) for x in e[2:19]] + [str(e[19])]
        elif kind == 'screen':
            words += ['screen', vec(e[1:4])]
        elif kind == 'sprite':
            words += ['sprite'] + [h(x) for x in e[1:5]] + [str(x) for x in e[5:9]] + [h(e[9])]
    return ' '.join(words)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--seed', type=int, default=20261117)
    parser.add_argument('--cases', type=int, default=60)
    args = parser.parse_args()
    oracle = Oracle(args.exe)
    rng = random.Random(args.seed)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    counts = {}
    with args.fixture.open('w', newline='\n') as out:
        out.write(f'# weather fx oracle: exe sha256 {base.EXE_HASH}, unicorn {UNICORN_VERSION}, seed {args.seed}\n')
        for n in range(args.cases):
            seed = rng.randrange(0, 1 << 32)
            for call, state, events in oracle.streaks({'seed': seed}, streak_calls(rng)):
                out.write(f"streaks {n} {seed} {common_inputs(call)} {call['paused']} {call['fogReduction']} = "
                          f"{' '.join(str(s) for s in state)} | {event_words(events)}\n")
                counts['streaks'] = counts.get('streaks', 0) + 1
        for n in range(args.cases):
            seed = rng.randrange(0, 1 << 32)
            for call, state, events in oracle.rain({'seed': seed}, rain_calls(rng)):
                lines = ' '.join('-' if v is None else h(v) for v in call['lines'])
                out.write(f"rain {n} {seed} {common_inputs(call)} {int(call['player'])} {call['playerArea']} "
                          f"{int(call['vehicle'])} {int(call['lookingLRB'])} {int(call['roof'])} {lines} = "
                          f"{state[0]} {state[1]} {h(state[2])} | {event_words(events)}\n")
                counts['rain'] = counts.get('rain', 0) + 1
        for n in range(args.cases):
            seed = rng.randrange(0, 1 << 32)
            for call, state, events in oracle.fog({'seed': seed}, fog_calls(rng)):
                slots = ' '.join(f'{s[0]} ' + ' '.join(h(v) for v in s[1:]) for s in state[1])
                out.write(f"fog {n} {seed} {common_inputs(call)} {call['playerArea']} {h(call['fsf'])} "
                          f"{' '.join(str(v) for v in call['sky'])} = {h(state[0])} {len(state[1])} {slots} | "
                          f"{event_words(events)}\n")
                counts['fog'] = counts.get('fog', 0) + 1
        for n in range(args.cases):
            seed = rng.randrange(0, 1 << 32)
            case = {'seed': seed, 'type': rng.choice([0, 0, 1, 2, 3, 4]),
                    'width': rng.choice([640, 800, 1024, 1280, 1920, rng.randrange(320, 2560)]),
                    'height': rng.choice([448, 480, 600, 720, 1080, rng.randrange(240, 1440)]),
                    'near': f32(rng.choice([0.1, 0.3, 1.0]))}
            for call, hp, events in oracle.heat_haze(case, heat_calls(rng)):
                out.write(f"heat {n} {seed} {case['type']} {case['width']} {case['height']} {h(case['near'])} "
                          f"{h(call['intensity'])} {h(call['timeStep'])} = "
                          f"{' '.join(str(v) for arr in hp for v in arr)} | {event_words(events)}\n")
                counts['heat'] = counts.get('heat', 0) + 1
        for n in range(args.cases):
            case, calls = corona_case(rng)
            case['seed'] = 1
            coronas = ' '.join(
                f"{slot} {vec(c['pos'])} {c['id']} {h(c['size'])} {h(c['far'])} {h(c['height'])} {c['r']} {c['g']} "
                f"{c['b']} {c['i']} {c['faded']} {c['refl']} {int(c['valid'])}" for slot, c in sorted(case['coronas'].items()))
            for call, state, events in oracle.reflections(case, calls):
                screens = ' '.join(f'{s[0]} ' + ' '.join(h(v) for v in s[1:]) for s in call['screens'])
                lines = ' '.join('-' if v is None else h(v) for v in call['lines'])
                st = ' '.join(f'{s[0]} {h(s[1])} {s[2]}' for s in state)
                out.write(f"refl {n} {len(case['coronas'])} {coronas} {vec(call['cam'])} {h(call['wet'])} {call['frame']} {h(case['near'])} "
                          f"{lines} {screens} = {st} | {event_words(events)}\n")
                counts['refl'] = counts.get('refl', 0) + 1
    print('weather fx oracle:', ', '.join(f'{k} {v}' for k, v in counts.items()), '->', args.fixture)


if __name__ == '__main__':
    main()
