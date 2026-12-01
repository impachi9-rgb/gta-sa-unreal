"""Run the 1.0 US sky in Unicorn and write a fixture for tests/sky_comparison.cpp.

Executes, as original code (docs/notes/sky.ru.md):
  - CClouds::Update (0x712FF0) and CClouds::Render (0x713950): the moon, the stars, the low
    clouds, the rainbow and the shooting star;
  - CClouds::RenderBottomFromHeight (0x7154B0);
  - CClouds::VolumetricCloudsInit (0x7131C0) and VolumetricCloudsRender (0x716380) with
    VolumetricClouds_Create (0x715F40);
  - CBirds::Init (0x711EC0), Update (0x712330) with CreateNumberOfBirds (0x711EF0), Render
    (0x712810) and HandleGunShot (0x712E40).
rand, CSprite::CalcScreenCoors, the water level, the line of sight, the player lookups and the
RenderWare and CSprite drawing calls are Python stubs that answer from the case and record what
they get. Each case runs several calls on one state with rand continuing (the MSVC LCG from the
case's seed). Each line is the inputs, '=', and the outputs in the words tests/sky_comparison.cpp
prints for the port. Only generated data is written; no executable bytes are stored.

Usage: python tools/prepare_sky_oracle.py <gta_sa.exe> <fixture.txt> [--seed N] [--cases N]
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
FRAME, TIME_MS, TIME_STEP = 0xB7CB4C, 0xB7CB84, 0xB7CB5C
CAMERA_MATRIX, CAMERA_PLACEMENT, CAMERA_FORWARD, CAMERA_ORIENTATION = 0xB6F03C, 0xB6F02C, 0xB6F9AC, 0xB6F178
DIST_TO_WATER = 0xB6F10C
CLOCK_SECONDS, CLOCK_MINUTES, CLOCK_HOURS, CLOCK_DAYS = 0xB70150, 0xB70152, 0xB70153, 0xB70154
CLOUD_COVER, FOGGY, EXTRA_SUNNY, RAINBOW, OLD_W, NEW_W = 0xC81304, 0xC81300, 0xC812F8, 0xC812E4, 0xC81320, 0xC8131C
WIND, WIND_DIR, REGION, CURR_AREA = 0xC812F0, 0xC813E0, 0xC81314, 0xB72914
SKY_TOP, LOW_CLOUDS, FLUFFY, CLOUD_ALPHA = 0xB7C4C4, 0xB7C4FC, 0xB7C502, 0xB7C538
MOON_SIZE, FAR_Z, SCENE_CAMERA = 0x8D4B60, 0xC3EF9C, 0xC1703C
CLOUD_ROT, IND_ROT, ROLL, WIND_SHIFT = 0xC6AA70, 0xC6AA6C, 0xC6AA64, 0xC6E954
VC_BASE, VC_END = 0xC6AA58, 0xC6C158      # m_fVolumetricCloudMaxDistance .. ms_mf
VC_USED, VC_JUST, VC_POS, VC_SIZE, VC_ALPHA, VC_NUM = 0xC6AAB0, 0xC6AB64, 0xC6AC18, 0xC6B488, 0xC6BCF8, 0xC6AA5C
VC_GLOBALS = 0xC6E954                     # windShift, camera/player coors, fader, guard: 0x24 bytes
BIRDS, BIRD_NUM, BIRD_SHOT, BIRD_SHOT_AT = 0xC6A8B0, 0xC6A8A4, 0xC6A8A0, 0xC6AA48
TEMP_VERTS, TEMP_INDICES, TEMP_NV, TEMP_NI = 0xC4D958, 0xC4B958, 0xC4B950, 0xC4B954
TEXTURES = (0xC3E000, 0xC3E008, 0xC6AA74, 0xC6AA78, 0xC6AA7C, 0xC6BFC8)

UPDATE, RENDER, BOTTOM, VC_INIT, VC_RENDER = 0x712FF0, 0x713950, 0x7154B0, 0x7131C0, 0x716380
BIRDS_INIT, BIRDS_UPDATE, BIRDS_RENDER, BIRDS_SHOT = 0x711EC0, 0x712330, 0x712810, 0x712E40


def u(v):
    return struct.unpack('<I', struct.pack('<f', v))[0]


class Oracle(base.Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.uc.mem_map(0x6000000, 0x1000000)
        handlers = {
            0x821B1E: self.rand,
            STUBS + 0x40: lambda uc: self.ret(uc, 1, 0),        # RwRenderStateSet
            0x53C4A0: lambda uc: self.ret(uc, int(self.case['outside']), 0),
            0x70CE30: self.calc_screen,
            0x70D000: lambda uc: self.sprite(uc, 1),
            0x70E4A0: lambda uc: self.sprite(uc, 2),
            0x70EAB0: lambda uc: self.sprite(uc, 3),
            0x70CFB0: lambda uc: self.ret(uc, 0, 0),
            0x70CF20: lambda uc: self.ret(uc, 0, 0),
            0x7EF450: self.im3d_transform,
            0x7EF550: self.im3d_indexed,
            0x7EF6B0: self.im3d_primitive,
            0x7EF520: lambda uc: self.ret(uc, 1, 0),
            0x700CC0: lambda uc: self.ret(uc, 0, 0),
            0x700D70: lambda uc: self.ret(uc, 0, 0),
            0x700E00: lambda uc: self.ret(uc, 0, 0),
            0x49EA50: lambda uc: self.ret(uc, self.case['quality'], 0),
            0x56E210: lambda uc: self.ret(uc, self.player, 0),
            0x56E0D0: lambda uc: self.ret(uc, self.vehicle, 0),
            0x56E010: self.player_coors,
            0x6E8580: self.water_level,
            0x56A490: self.line_of_sight,
            0x722150: self.geometry_buffer,
        }
        for address, handler in handlers.items():
            if address >= STUBS:
                self.uc.mem_write(address, b'\xC3')
            if address not in self.stubs:
                self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=address, end=address)
            self.stubs[address] = handler

    # --- common ---
    def reset(self, case):
        self.case, self.top, self.events = case, HEAP, []
        self.state = case['seed'] & 0xFFFFFFFF
        table = self.alloc(0x100)
        self.write(table + 0x20, '<I', STUBS + 0x40)
        self.write(table + 0x24, '<I', STUBS + 0x40)
        self.write(RW_ENGINE, '<I', table)
        self.matrix = self.alloc(0x48)
        self.write(CAMERA_MATRIX, '<I', self.matrix)
        for slot in TEXTURES:
            texture = self.alloc(0x10)
            self.write(texture, '<I', self.alloc(0x10))
            self.write(slot, '<I', texture)
        self.player = self.alloc(0x800)
        self.vehicle = 0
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

    def rand(self, uc):
        self.state = (self.state * 214013 + 2531011) & 0xFFFFFFFF
        self.ret(uc, (self.state >> 16) & 0x7FFF, 0)

    def farg(self, uc, k):
        return struct.unpack('<f', struct.pack('<I', self.arg(uc, k)))[0]

    def calc_screen(self, uc):
        point = self.read(self.arg(uc, 0), '<3f')
        answer = self.case['screens'].pop(0) if self.case['screens'] else (0, 0.0, 0.0, 0.0, 0.0, 0.0)
        self.events.append(('C',) + point)
        ok, x, y, z, w, h = answer
        self.write(self.arg(uc, 1), '<3f', x, y, z)
        self.write(self.arg(uc, 2), '<f', w)
        self.write(self.arg(uc, 3), '<f', h)
        self.ret(uc, ok, 0)

    def sprite(self, uc, kind):
        x, y, z, w, h = (self.farg(uc, k) for k in range(5))
        r, g, b = (self.arg(uc, k) & 0xFF for k in (5, 6, 7))
        intensity = struct.unpack('<h', struct.pack('<H', self.arg(uc, 8) & 0xFFFF))[0]
        recip = self.farg(uc, 9)
        if kind == 3:
            rotation, alpha = self.farg(uc, 10), self.arg(uc, 11) & 0xFF
        else:
            rotation, alpha = 0.0, self.arg(uc, 10) & 0xFF
        self.events.append(('S', kind, x, y, z, w, h, r, g, b, intensity, recip, rotation, alpha))
        self.ret(uc, 0, 0)

    def vertices(self, address, count):
        out = []
        for i in range(count):
            x, y, z = self.read(address + 0x24 * i, '<3f')
            colour, = self.read(address + 0x24 * i + 0x18, '<I')
            uu, vv = self.read(address + 0x24 * i + 0x1C, '<2f')
            out.append((x, y, z, colour, uu, vv))
        return out

    def im3d_transform(self, uc):
        self.pending = self.vertices(self.arg(uc, 0), self.arg(uc, 1))
        self.ret(uc, 1, 0)

    def im3d_indexed(self, uc):
        prim, indices, count = self.arg(uc, 0), self.arg(uc, 1), self.arg(uc, 2)
        self.events.append(('M', prim, self.pending, list(self.read(indices, f'<{count}H'))))
        self.ret(uc, 1, 0)

    def im3d_primitive(self, uc):
        self.events.append(('M', self.arg(uc, 0), self.pending, list(range(len(self.pending)))))
        self.ret(uc, 1, 0)

    def geometry_buffer(self, uc):
        nv, ni = self.read(TEMP_NV, '<I')[0], self.read(TEMP_NI, '<I')[0]
        self.events.append(('M', 3, self.vertices(TEMP_VERTS, nv), list(self.read(TEMP_INDICES, f'<{ni}H'))))
        self.ret(uc, 0, 0)

    def player_coors(self, uc):
        out = self.arg(uc, 0)
        self.write(out, '<3f', *self.case['playerCoors'])
        self.ret(uc, out, 0)

    def water_level(self, uc):
        answer = self.case['water'].pop(0) if self.case['water'] else None
        if answer is None:
            self.ret(uc, 0, 0)
        else:
            self.write(self.arg(uc, 3), '<f', answer)
            self.ret(uc, 1, 0)

    def line_of_sight(self, uc):
        answer = self.case['los'].pop(0) if self.case['los'] else 1
        self.ret(uc, answer, 0)

    def camera(self, c):
        self.write(self.matrix, '<4f4f4f4f', *c['right'], 0, *c['fwd'], 0, *c['up'], 0, *c['cam'], 0)
        self.write(CAMERA_PLACEMENT, '<3f', *c['cam'])
        self.write(CAMERA_FORWARD, '<3f', *c['fwd'])

    def use(self, c, call):
        self.case = dict(c, **{k: list(v) if isinstance(v, list) else v for k, v in call.items()})

    # --- runs ---
    def clouds(self, c, calls):
        self.reset(c)
        self.write(CLOUD_ROT, '<f', 0.0)
        self.write(IND_ROT, '<i', 0)
        self.write(ROLL, '<f', 0.0)
        out = []
        for call in calls:
            self.use(c, call)
            self.events = []
            self.camera(call)
            self.write(CAMERA_ORIENTATION, '<f', call['orientation'])
            self.write(WIND, '<f', call['wind'])
            self.write(TIME_STEP, '<f', call['timeStep'])
            self.write(CLOCK_SECONDS, '<H', call['seconds'])
            self.write(CLOCK_MINUTES, '<B', call['minutes'])
            self.write(CLOCK_HOURS, '<B', call['hours'])
            self.write(CLOCK_DAYS, '<B', call['days'])
            self.write(TIME_MS, '<I', call['time'])
            self.write(CLOUD_COVER, '<f', call['cc'])
            self.write(FOGGY, '<f', call['fog'])
            self.write(EXTRA_SUNNY, '<f', call['es'])
            self.write(RAINBOW, '<f', call['rainbow'])
            self.write(OLD_W, '<h', call['old'])
            self.write(NEW_W, '<h', call['new'])
            self.write(LOW_CLOUDS, '<3H', *call['low'])
            self.write(MOON_SIZE, '<i', call['moon'])
            self.write(FAR_Z, '<f', call['far'])
            self.call(UPDATE)
            self.call(RENDER)
            state = (self.read(CLOUD_ROT, '<f')[0], self.read(IND_ROT, '<i')[0], self.read(ROLL, '<f')[0])
            out.append((call, state, list(self.events)))
        return out

    def bottom(self, c, calls):
        self.reset(c)
        self.write(WIND_SHIFT, '<f', 0.0)
        out = []
        for call in calls:
            self.use(c, call)
            self.events = []
            self.camera(call)
            self.write(WIND, '<f', call['wind'])
            self.write(TIME_STEP, '<f', call['timeStep'])
            self.write(FLUFFY, '<3H', *call['fluffy'])
            self.write(CLOUD_ALPHA, '<f', call['alpha'])
            self.call(BOTTOM)
            out.append((call, (self.read(WIND_SHIFT, '<f')[0],), list(self.events)))
        return out

    def volumetric(self, c, calls):
        self.reset(c)
        self.uc.mem_write(VC_BASE, bytes(VC_END - VC_BASE))
        self.uc.mem_write(VC_GLOBALS, bytes(0x24))
        self.write(0x8D5388, '<f', 1.0)
        self.call(VC_INIT)
        camera = self.alloc(0x100)
        self.write(SCENE_CAMERA, '<I', camera)
        vehicle = self.alloc(0x800)
        vmatrix = self.alloc(0x48)
        self.write(vehicle + 0x14, '<I', vmatrix)
        out = []
        for call in calls:
            self.use(c, call)
            self.events = []
            self.camera(call)
            self.write(camera + 0x84, '<f', call['far'])
            self.write(CURR_AREA, '<i', call['area'])
            self.write(self.player + 0x2F, '<B', call['playerArea'])
            self.write(TIME_STEP, '<f', call['timeStep'])
            self.write(WIND_DIR, '<3f', *call['windDir'])
            self.write(SKY_TOP, '<6H', *call['sky'])
            self.write(vmatrix + 0x10, '<3f', *call['vehFwd'])
            self.write(vmatrix + 0x30, '<3f', *call['vehPos'])
            self.vehicle = vehicle if call['inVehicle'] else 0
            self.call(VC_RENDER)
            used = self.read(VC_USED, '<180B')
            just = self.read(VC_JUST, '<180B')
            pos = self.read(VC_POS, '<540f')
            size = self.read(VC_SIZE, '<540f')
            alpha = self.read(VC_ALPHA, '<180i')
            fader, = self.read(0xC6E970, '<f')
            slots = [(i, just[i], pos[3 * i:3 * i + 3], size[3 * i:3 * i + 3], alpha[i]) for i in range(180) if used[i]]
            out.append((call, (self.read(VC_NUM, '<i')[0], self.read(VC_BASE, '<f')[0], fader, slots), list(self.events)))
        return out

    def birds(self, c, calls):
        self.reset(c)
        self.uc.mem_write(BIRDS, bytes(6 * 0x44))
        self.uc.mem_write(BIRD_SHOT_AT, bytes(12))
        self.call(BIRDS_INIT)
        out = []
        shot = self.alloc(0x20)
        for call in calls:
            self.use(c, call)
            self.events = []
            self.camera(call)
            self.write(CURR_AREA, '<i', call['area'])
            self.write(CLOCK_HOURS, '<B', call['hours'])
            self.write(FRAME, '<I', call['frame'])
            self.write(TIME_MS, '<I', call['time'])
            self.write(TIME_STEP, '<f', call['timeStep'])
            self.write(DIST_TO_WATER, '<f', call['water_dist'])
            self.write(REGION, '<h', call['region'])
            self.call(BIRDS_UPDATE)
            self.call(BIRDS_RENDER)
            if call['shot']:
                # Aim through a live bird where there is one, so the shot can hit.
                for i in range(6):
                    if self.read(BIRDS + 0x44 * i + 0x3F, '<B')[0]:
                        p = self.read(BIRDS + 0x44 * i, '<3f')
                        call['shotB'] = tuple(f32(2 * p[k] - call['shotA'][k]) for k in range(3))
                        break
                self.write(shot, '<3f3f', *call['shotA'], *call['shotB'])
                self.call(BIRDS_SHOT, shot, shot + 12)
            state = [self.read(BIRD_NUM, '<I')[0], self.read(BIRD_SHOT, '<B')[0]] + list(self.read(BIRD_SHOT_AT, '<3f'))
            for i in range(6):
                a = BIRDS + 0x44 * i
                v = self.read(a, '<9f f I I f f')
                bytes_ = self.read(a + 0x38, '<9B')
                state.append((v, bytes_))
            out.append((call, state, list(self.events)))
        return out


# --- case generation ---

def camera_axes(rng):
    heading = rng.uniform(-math.pi, math.pi)
    pitch = rng.uniform(-0.6, 0.6)
    roll = rng.choice([0.0, 0.0, rng.uniform(-0.4, 0.4), math.pi + rng.uniform(-0.2, 0.2)])
    fwd = (math.sin(heading) * math.cos(pitch), math.cos(heading) * math.cos(pitch), math.sin(pitch))
    right0 = (math.cos(heading), -math.sin(heading), 0.0)
    up0 = (right0[1] * fwd[2] - right0[2] * fwd[1], right0[2] * fwd[0] - right0[0] * fwd[2],
           right0[0] * fwd[1] - right0[1] * fwd[0])
    cr, sr = math.cos(roll), math.sin(roll)
    right = tuple(right0[k] * cr + up0[k] * sr for k in range(3))
    up = tuple(up0[k] * cr - right0[k] * sr for k in range(3))
    return (tuple(f32(v) for v in right), tuple(f32(v) for v in fwd), tuple(f32(v) for v in up),
            f32(math.atan2(fwd[0], fwd[1])))


def screens(rng, n):
    return [(int(rng.random() < 0.85), f32(rng.uniform(-50, 700)), f32(rng.uniform(-50, 500)),
             f32(rng.choice([rng.uniform(1, 900), 100.0, 800.0])), f32(rng.uniform(0.5, 300)), f32(rng.uniform(0.5, 300)))
            for _ in range(n)]


def base_call(rng, cam):
    right, fwd, up, orientation = camera_axes(rng)
    return {'cam': cam, 'right': right, 'fwd': fwd, 'up': up, 'orientation': orientation,
            'timeStep': f32(rng.choice([1.0, 1.0, 0.5, 2.0, rng.uniform(0.2, 3)])),
            'wind': f32(rng.choice([0.0, 0.25, 0.5, 1.0, 1.5, rng.uniform(0, 2)]))}


def cloud_calls(rng):
    cam = (f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-10, 400)))
    calls = []
    time = rng.randrange(0, 1 << 24)
    for _ in range(rng.randrange(4, 20)):
        call = base_call(rng, cam)
        call['outside'] = rng.random() < 0.95
        call['hours'] = rng.choice([0, 1, 3, 4, 5, 5, 6, 12, 21, 22, 22, 23, rng.randrange(24)])
        call['minutes'] = rng.choice([0, 0, 1, 30, 59, rng.randrange(60)])
        call['seconds'] = rng.randrange(60)
        call['days'] = rng.randrange(1, 32)
        call['time'] = time
        time += rng.choice([33, 100, rng.randrange(0, 9000)])
        call['cc'] = f32(rng.choice([0.0, 0.0, 0.5, 1.0, rng.uniform(0, 1)]))
        call['fog'] = f32(rng.choice([0.0, 0.0, 0.3, 1.0, rng.uniform(0, 1)]))
        call['es'] = f32(rng.choice([0.0, 0.0, 1.0, rng.uniform(0, 1)]))
        call['rainbow'] = f32(rng.choice([0.0, 0.0, 1.0, rng.uniform(0, 1)]))
        call['old'] = rng.choice([0, 2, 13, 6, 11, 17, 1, 8, rng.randrange(20)])
        call['new'] = rng.choice([0, 2, 13, 6, 11, 17, 1, 8, rng.randrange(20)])
        call['low'] = tuple(rng.randrange(0, 256) for _ in range(3))
        call['moon'] = rng.choice([3, 3, 0, 7, rng.randrange(0, 20)])
        call['far'] = f32(rng.choice([800.0, 1500.0, rng.uniform(100, 3000)]))
        call['screens'] = screens(rng, 40)
        calls.append(call)
    return calls


def bottom_calls(rng):
    cam = (f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-3000, 3000)), f32(rng.choice([-100.0, -90.0, 0.0, 150.0,
                                                                                             rng.uniform(-80, 600)])))
    calls = []
    for _ in range(rng.randrange(3, 12)):
        call = base_call(rng, cam)
        call['fluffy'] = tuple(rng.randrange(0, 256) for _ in range(3))
        call['alpha'] = f32(rng.choice([0.0, 255.0, 128.0, rng.uniform(0, 255)]))
        call['screens'] = screens(rng, 32)
        if rng.random() < 0.6:
            cam = tuple(f32(cam[k] + rng.uniform(-40, 40)) for k in range(3))
            call['cam'] = cam
        calls.append(call)
    return calls


def vol_calls(rng):
    cam = (f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-3000, 3000)), f32(rng.choice([300.0, 219.0, 400.0,
                                                                                             rng.uniform(150, 600)])))
    calls = []
    player = (f32(cam[0] + 3), f32(cam[1] - 4), f32(cam[2] - 2))
    for _ in range(rng.randrange(6, 30)):
        call = base_call(rng, cam)
        call['far'] = f32(rng.choice([600.0, 800.0, 400.0, rng.uniform(200, 1500)]))
        call['area'] = 0 if rng.random() < 0.95 else 1
        call['playerArea'] = 0 if rng.random() < 0.95 else 2
        call['quality'] = rng.choice([0, 1, 2, 3, 3])
        call['timeStep'] = f32(rng.choice([1.0, 1.0, 20.0, rng.uniform(0.2, 3)]))
        call['windDir'] = tuple(f32(rng.uniform(-1, 1)) for _ in range(3))
        call['sky'] = tuple(rng.randrange(0, 256) for _ in range(6))
        call['inVehicle'] = rng.random() < 0.3
        call['vehFwd'] = call['fwd']
        call['vehPos'] = tuple(f32(cam[k] + rng.uniform(-10, 10)) for k in range(3))
        if rng.random() < 0.7:
            cam = tuple(f32(cam[k] + rng.uniform(-80, 80)) for k in range(3))
            call['cam'] = cam
        if rng.random() < 0.3:
            player = tuple(f32(player[k] + rng.uniform(-3, 3)) for k in range(3))
        call['playerCoors'] = player
        calls.append(call)
    return calls


def bird_calls(rng):
    cam = (f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-3000, 3000)), f32(rng.choice([1.0, 5.0, 20.0, rng.uniform(-5, 100)])))
    calls = []
    frame = rng.randrange(0, 1 << 20) & ~0x1FF
    # From time 0 now and then: CBirds::Update moves a bird only after m_nUpdateAfterMS (0).
    time = 0 if rng.random() < 0.3 else rng.randrange(0, 1 << 24)
    region = rng.choice([0, 1, 2, 3, 4, 4])
    for _ in range(rng.randrange(10, 40)):
        call = base_call(rng, cam)
        call['area'] = 0 if rng.random() < 0.95 else 1
        call['hours'] = rng.choice([12, 12, 5, 6, 21, 22, rng.randrange(24)])
        call['frame'] = frame + (6 if rng.random() < 0.5 else rng.randrange(0, 512))
        frame += 512
        call['time'] = time
        time += rng.choice([33, 0, 1000, rng.randrange(0, 5000)])
        call['water_dist'] = f32(rng.choice([10.0, 30.0, 100.0, rng.uniform(0, 200)]))
        call['region'] = region
        call['water'] = [None if rng.random() < 0.6 else f32(cam[2] + rng.uniform(-10, 20)) for _ in range(2)]
        call['los'] = [int(rng.random() < 0.8) for _ in range(8)]
        call['screens'] = screens(rng, 8)
        call['shot'] = rng.random() < 0.15
        a = tuple(f32(cam[k] + rng.uniform(-5, 5)) for k in range(3))
        call['shotA'] = a
        call['shotB'] = tuple(f32(cam[k] + rng.uniform(-60, 60)) for k in range(3))
        if rng.random() < 0.5:
            cam = tuple(f32(cam[k] + rng.uniform(-6, 6)) for k in range(3))
            call['cam'] = cam
        calls.append(call)
    return calls


# --- output ---

def h(v):
    return fmt_f(v)


def vec(v):
    return ' '.join(fmt_f(x) for x in v)


def camera_words(call):
    return ' '.join([vec(call['cam']), vec(call['right']), vec(call['fwd']), vec(call['up']), h(call['orientation']),
                     h(call['timeStep']), h(call['wind'])])


def screen_words(call):
    return f"{len(call['screens'])} " + ' '.join(f'{s[0]} ' + ' '.join(h(v) for v in s[1:]) for s in call['screens'])


def event_words(events):
    words = [str(len(events))]
    for e in events:
        if e[0] == 'C':
            words += ['C', vec(e[1:4])]
        elif e[0] == 'S':
            words += ['S', str(e[1])] + [h(x) for x in e[2:7]] + [str(x) for x in e[7:11]] + [h(e[11]), h(e[12]), str(e[13])]
        elif e[0] == 'M':
            words += ['M', str(e[1]), str(len(e[2]))]
            for x, y, z, colour, uu, vv in e[2]:
                # A line's texture coordinates are not set: whatever the buffer held.
                words += [h(x), h(y), h(z), f'{colour:08x}'] + (['-', '-'] if e[1] == 2 else [h(uu), h(vv)])
            words += [str(len(e[3]))] + [str(i) for i in e[3]]
    return ' '.join(words)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--seed', type=int, default=20261119)
    parser.add_argument('--cases', type=int, default=60)
    args = parser.parse_args()
    oracle = Oracle(args.exe)
    rng = random.Random(args.seed)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    counts = {}

    def count(kind):
        counts[kind] = counts.get(kind, 0) + 1

    with args.fixture.open('w', newline='\n') as out:
        out.write(f'# sky oracle: exe sha256 {base.EXE_HASH}, unicorn {UNICORN_VERSION}, seed {args.seed}\n')
        for n in range(args.cases):
            seed = rng.randrange(0, 1 << 32)
            for call, state, events in oracle.clouds({'seed': seed}, cloud_calls(rng)):
                out.write(f"clouds {n} {seed} {camera_words(call)} {int(call['outside'])} {call['hours']} {call['minutes']} "
                          f"{call['seconds']} {call['days']} {call['time']} {h(call['cc'])} {h(call['fog'])} {h(call['es'])} "
                          f"{h(call['rainbow'])} {call['old']} {call['new']} {' '.join(str(v) for v in call['low'])} "
                          f"{call['moon']} {h(call['far'])} {screen_words(call)} = "
                          f"{h(state[0])} {state[1]} {h(state[2])} {event_words(events)}\n")
                count('clouds')
        for n in range(args.cases):
            seed = rng.randrange(0, 1 << 32)
            for call, state, events in oracle.bottom({'seed': seed}, bottom_calls(rng)):
                out.write(f"bottom {n} {seed} {camera_words(call)} {' '.join(str(v) for v in call['fluffy'])} "
                          f"{h(call['alpha'])} {screen_words(call)} = {h(state[0])} {event_words(events)}\n")
                count('bottom')
        for n in range(args.cases):
            seed = rng.randrange(0, 1 << 32)
            for call, state, events in oracle.volumetric({'seed': seed, 'screens': []}, vol_calls(rng)):
                slots = ' '.join(f'{s[0]} {s[1]} {vec(s[2])} {vec(s[3])} {s[4]}' for s in state[3])
                out.write(f"vol {n} {seed} {camera_words(call)} {h(call['far'])} {call['area']} {call['playerArea']} "
                          f"{call['quality']} {vec(call['windDir'])} {' '.join(str(v) for v in call['sky'])} "
                          f"{int(call['inVehicle'])} {vec(call['vehFwd'])} {vec(call['vehPos'])} {vec(call['playerCoors'])} = "
                          f"{state[0]} {h(state[1])} {h(state[2])} {len(state[3])} {slots} {event_words(events)}\n")
                count('vol')
        for n in range(args.cases):
            seed = rng.randrange(0, 1 << 32)
            for call, state, events in oracle.birds({'seed': seed}, bird_calls(rng)):
                water = ' '.join('-' if v is None else h(v) for v in call['water'])
                los = ' '.join(str(v) for v in call['los'])
                birds = ' '.join(' '.join(h(x) for x in v[:10]) + f' {v[10]} {v[11]} ' + h(v[12]) + ' ' + h(v[13]) + ' ' +
                                 ' '.join(str(x) for x in bb) for v, bb in state[5:])
                out.write(f"birds {n} {seed} {camera_words(call)} {call['area']} {call['hours']} {call['frame']} "
                          f"{call['time']} {h(call['water_dist'])} {call['region']} {water} {los} {screen_words(call)} "
                          f"{int(call['shot'])} {vec(call['shotA'])} {vec(call['shotB'])} = "
                          f"{state[0]} {state[1]} {vec(state[2:5])} {birds} {event_words(events)}\n")
                count('birds')
    print('sky oracle:', ', '.join(f'{k} {v}' for k, v in counts.items()), '->', args.fixture)


if __name__ == '__main__':
    main()
