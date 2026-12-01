"""Run the 1.0 US traffic light display code in Unicorn.

The fixture holds records for tests/traffic_lights_comparison.cpp (docs/notes/traffic-lights.ru.md):

- ph: the phase functions for a time, the riots and the green lights cheat flag:
  CTrafficLights::LightForCars1 (0x49D2D0), LightForCars2 (0x49D310), LightForCars1_Visual
  (0x49D350), LightForCars2_Visual (0x49D3A0) and LightForPeds (0x49D400).
- or: FindOrientationForTrafficLightType (0x49D520, the float it leaves on the x87 stack) and
  FindTrafficLightType (0x49D580) for an entity matrix.
- dal: CTrafficLights::DisplayActualLight (0x49DAB0) for a generated entity of one of the traffic
  light models and its 2dfx effects. CCoronas::RegisterCorona (0x6FC580), CPointLights::AddLight
  (0x7000E0) and CShadows::StoreStaticShadow (0x70BA00) are recorded, not run;
  CBrightLights::RegisterOne and CShinyTexts::RegisterOne run, then CBrightLights::Render
  (0x7241C0, rand answered from the record) and CShinyTexts::Render (0x724890) run and the
  vertices and indices they give RwIm3DTransform / RwIm3DRenderIndexedPrimitive are recorded.
  CGameLogic::LaRiotsActiveHere answers from the record.

Only generated oracle data is written.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import struct

from prepare_collision_oracle import EXE_HASH, Oracle, bits, f32
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP

LIGHT_FOR_CARS1 = 0x49D2D0
LIGHT_FOR_CARS2 = 0x49D310
LIGHT_FOR_CARS1_VISUAL = 0x49D350
LIGHT_FOR_CARS2_VISUAL = 0x49D3A0
LIGHT_FOR_PEDS = 0x49D400
FIND_ORIENTATION = 0x49D520
FIND_TYPE = 0x49D580
DISPLAY_ACTUAL_LIGHT = 0x49DAB0
BRIGHT_RENDER = 0x7241C0
SHINY_RENDER = 0x724890

LA_RIOTS = 0x441C10
GET_2D_EFFECT = 0x4C4C70
REGISTER_CORONA_TYPE = 0x6FC580
ADD_LIGHT = 0x7000E0
STORE_STATIC_SHADOW = 0x70BA00
RAND = 0x821B1E
LITTLE_TEST = 0x541330
IM3D_TRANSFORM = 0x7EF450
IM3D_RENDER_INDEXED = 0x7EF550
IM3D_END = 0x7EF520

TIME_MS = 0xB7CB84
GREEN_LIGHTS = 0x96914E
CAMERA_MATRIX_PTR = 0xB6F03C
CAMERA_POSITION = 0xB6F02C
CAMERA_FORWARD = 0xB6F9AC
LOD_MULT = 0xB6F118
SPRITE_SIZE = 0xB7C4E0
SPRITE_BRIGHTNESS = 0xB7C4E4
LIGHTS_ON_GROUND = 0xB7C4F8
TRAFFIC_BRIGHTNESS = 0xC812A8
SHADOW_EXPLOSION_TEX = 0xC403F4
HAND_MAN_TEX = 0xC40404
MODEL_INFOS = 0xA9B0C8
RW_ENGINE = 0xC97B24
NUM_BRIGHT = 0xC7C6FC
NUM_SHINY = 0xC7C6F8

# The ModelIndices DisplayActualLight compares (0x8CD4F4..0x8CD514), in the port's Model order.
MODEL_GLOBALS = [0x8CD4F4, 0x8CD4F8, 0x8CD4FC, 0x8CD500, 0x8CD504, 0x8CD508, 0x8CD50C, 0x8CD510, 0x8CD514]
MODEL_IDS = [1283, 1284, 1315, 3516, 1350, 1351, 1352, 3855, 1263]
OTHER_MODEL = 3000


def fx(value):
    return f'{bits(f32(value)):08x}'


class TrafficOracle(Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        engine = self.alloc(bytes(0x100))
        self.render_state_stub = self.alloc(b'\xc3' * 16)
        self.write(engine + 0x20, '<I', self.render_state_stub)
        self.write(RW_ENGINE, '<I', engine)
        self.write(CAMERA_MATRIX_PTR, '<I', 0)
        self.write(SHADOW_EXPLOSION_TEX, '<I', 0xEE01)
        hand = self.alloc(struct.pack('<I', 0xEE02))
        self.write(HAND_MAN_TEX, '<I', hand)
        for address, model in zip(MODEL_GLOBALS, MODEL_IDS):
            self.write(address, '<h', model)
        self.riots = 0
        self.rand_queue = []
        self.effects = []
        self.coronas = []
        self.lights = []
        self.shadows = []
        self.im3d = []
        self.hook(LA_RIOTS, 0, 0, lambda a: self.riots)
        self.hook(GET_2D_EFFECT, 1, 4, lambda a: self.effects[a[0]])
        self.hook(REGISTER_CORONA_TYPE, 21, 0, self.register_corona)
        self.hook(ADD_LIGHT, 14, 0, lambda a: self.lights.append(a) or 0)
        self.hook(STORE_STATIC_SHADOW, 17, 0, lambda a: self.shadows.append((a, self.read(a[3], '<3I'))) or 1)
        self.hook(RAND, 0, 0, lambda a: self.rand_queue.pop(0))
        self.hook(LITTLE_TEST, 0, 0, lambda a: 0)
        self.hook(self.render_state_stub, 2, 0, lambda a: 1)
        self.hook(IM3D_TRANSFORM, 4, 0, self.transform)
        self.hook(IM3D_RENDER_INDEXED, 3, 0, self.render_indexed)
        self.hook(IM3D_END, 0, 0, lambda a: 1)
        # The orientation shim: push the entity, call 0x49D520, store ST0 to a float.
        self.orientation_out = self.alloc(bytes(16))
        shim = self.alloc(bytes(32))
        code = b'\xff\x74\x24\x04' + b'\xe8' + struct.pack('<i', FIND_ORIENTATION - (shim + 9))
        code += b'\x83\xc4\x04' + b'\xd9\x1d' + struct.pack('<I', self.orientation_out) + b'\xc3'
        self.uc.mem_write(shim, code)
        self.orientation_shim = shim
        # One entity, model info and effect slots, rewritten for every record.
        self.entity = self.alloc(bytes(0x200))
        self.matrix_address = self.alloc(bytes(0x48))
        self.write(self.entity + 0x14, '<I', self.matrix_address)
        self.info = self.alloc(bytes(0x60))
        self.effect_slots = [self.alloc(bytes(0x40)) for _ in range(12)]

    def write(self, address, fmt, *values):
        self.uc.mem_write(address, struct.pack(fmt, *values))

    def hook(self, address, nargs, cleanup, handler):
        def run(uc, _address, _size, _data):
            sp = uc.reg_read(UC_X86_REG_ESP)
            values = struct.unpack(f'<{nargs + 1}I', uc.mem_read(sp, 4 * (nargs + 1)))
            result = handler(values[1:])
            if result is not None:
                uc.reg_write(UC_X86_REG_EAX, result & 0xFFFFFFFF)
            uc.reg_write(UC_X86_REG_ESP, sp + 4 + cleanup)
            uc.reg_write(UC_X86_REG_EIP, values[0])
        self.uc.hook_add(UC_HOOK_CODE, run, begin=address, end=address)

    def register_corona(self, a):
        pos = self.read(a[6], '<3I')
        self.coronas.append([f'{(a[0] - self.entity) & 0xFFFFFFFF:x}', str(a[1])] +
                            [str(a[k] & 0xFF) for k in range(2, 6)] + [f'{v:08x}' for v in pos] +
                            [f'{a[7]:08x}', f'{a[8]:08x}'] + [str(a[k] & 0xFF) for k in range(9, 14)] +
                            [f'{a[14]:08x}', str(a[15] & 0xFF), f'{a[16]:08x}', str(a[17] & 0xFF),
                             f'{a[18]:08x}', str(a[19] & 0xFF), str(a[20] & 0xFF)])
        return 0

    def transform(self, a):
        vertices = []
        for i in range(a[1]):
            x, y, z = self.read(a[0] + i * 0x24, '<3I')
            colour, u, v = self.read(a[0] + i * 0x24 + 0x18, '<3I')
            vertices.append((x, y, z, colour, u, v))
        self.im3d.append(['V', vertices])
        return 1

    def render_indexed(self, a):
        self.im3d.append(['I', a[0], list(self.read(a[1], f'<{a[2]}H'))])
        return 1

    def set_matrix(self, m):
        self.write(self.matrix_address, '<4f4f4f4f', *m[0], 0, *m[1], 0, *m[2], 0, *m[3], 0)


def rnd_matrix(rng, position):
    a = rng.choice([rng.uniform(0, 2 * math.pi), rng.choice([0.0, 0.5, 1.0, 1.5]) * math.pi])
    c, s = math.cos(a), math.sin(a)
    tilt = rng.choice([0.0, 0.0, 0.0, rng.uniform(0.0, 0.45)])
    # right, forward (the heading), up tilted about right
    up = (0.0, f32(-math.sin(tilt)), f32(math.cos(tilt)))
    right = (f32(c), f32(s), 0.0)
    forward = (f32(-s * math.cos(tilt)), f32(c * math.cos(tilt)), f32(math.sin(tilt)))
    up = (f32(s * math.sin(tilt)), f32(-c * math.sin(tilt)), f32(math.cos(tilt)))
    return (right, forward, up, position)


def matrix_words(m):
    return ' '.join(fx(v) for row in m for v in row)


def phases(oracle, rng, out, count):
    for _ in range(count):
        time_ms = rng.choice([rng.randrange(1 << 32), rng.randrange(1 << 16), rng.randrange(33000) * 2 + rng.randrange(2)])
        oracle.riots = 1 if rng.random() < 0.2 else 0
        cheat = 1 if rng.random() < 0.2 else 0
        oracle.write(TIME_MS, '<I', time_ms)
        oracle.write(GREEN_LIGHTS, '<B', cheat)
        values = [oracle.call(f) & 0xFF for f in (LIGHT_FOR_CARS1, LIGHT_FOR_CARS2, LIGHT_FOR_CARS1_VISUAL,
                                                  LIGHT_FOR_CARS2_VISUAL, LIGHT_FOR_PEDS)]
        out.write(f'ph {time_ms} {oracle.riots} {cheat} = ' + ' '.join(str(v) for v in values) + '\n')


def orientations(oracle, rng, out, count):
    for _ in range(count):
        m = rnd_matrix(rng, (0.0, 0.0, 0.0))
        if rng.random() < 0.2:
            # a heading close to a boundary (60, 150, 240, 330 degrees)
            d = math.radians(rng.choice([60, 150, 240, 330]) + rng.choice([-1e-4, 0.0, 1e-4]) + 90.0)
            m = ((f32(math.cos(d - math.pi / 2)), f32(math.sin(d - math.pi / 2)), 0.0),
                 (f32(math.cos(d)), f32(math.sin(d)), 0.0), (0.0, 0.0, 1.0), (0.0, 0.0, 0.0))
        oracle.set_matrix(m)
        oracle.call(oracle.orientation_shim, oracle.entity)
        orientation, = oracle.read(oracle.orientation_out, '<I')
        kind = oracle.call(FIND_TYPE, oracle.entity)
        out.write(f'or {matrix_words(m)} = {orientation:08x} {kind}\n')


def displays(oracle, rng, out, count):
    for _ in range(count):
        model_index = rng.randrange(len(MODEL_IDS) + 1)
        model = MODEL_IDS[model_index] if model_index < len(MODEL_IDS) else OTHER_MODEL
        camera = (f32(rng.uniform(-2000, 2000)), f32(rng.uniform(-2000, 2000)), f32(rng.uniform(0, 60)))
        distance = rng.choice([rng.uniform(0, 30), rng.uniform(30, 75), rng.uniform(0, 8)])
        angle = rng.uniform(0, 2 * math.pi)
        position = (f32(camera[0] + distance * math.cos(angle)), f32(camera[1] + distance * math.sin(angle)),
                    f32(camera[2] + rng.uniform(-6, 6)))
        m = rnd_matrix(rng, position)
        oracle.set_matrix(m)
        damaged = 1 if rng.random() < 0.05 else 0
        oracle.write(oracle.entity + 0x1C, '<I', (damaged << 9) | (1 << 7))
        oracle.write(oracle.entity + 0x22, '<h', model)
        oracle.write(MODEL_INFOS + model * 4, '<I', oracle.info)
        effects = []
        oracle.effects = []
        palette = [(255, 0, 0), (255, 209, 51), (0, 255, 0), (255, 143, 0), (201, 101, 0), (200, 255, 0),
                   (255, 100, 0), (255, 255, 0)]
        for k in range(rng.randrange(0, 10)):
            pos = tuple(f32(rng.uniform(-4, 4)) for _ in range(3))
            if rng.random() < 0.1:
                pos = (pos[0], 0.0, pos[2])
            rgb = rng.choice(palette) if rng.random() < 0.8 else tuple(rng.randrange(256) for _ in range(3))
            kind = 0 if rng.random() < 0.9 else rng.choice([1, 3, 9])
            address = oracle.effect_slots[k]
            oracle.uc.mem_write(address, struct.pack('<3f B 3x 3B x', *pos, kind, *rgb))
            effects.append((pos, kind, rgb))
            oracle.effects.append(address)
        oracle.write(oracle.info + 0xD, '<B', len(effects))
        forward = tuple(f32(v) for v in (rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-0.5, 0.5)))
        lod = f32(rng.choice([1.0, 1.0, rng.uniform(0.6, 2.0)]))
        time_ms = rng.choice([rng.randrange(1 << 32), rng.randrange(33000) * 2 + rng.randrange(2)])
        oracle.riots = 1 if rng.random() < 0.1 else 0
        cheat = 1 if rng.random() < 0.1 else 0
        size = f32(rng.uniform(0, 10))
        brightness = f32(rng.uniform(0, 20))
        ground = f32(rng.uniform(0, 30))
        traffic = f32(rng.choice([0.0, 1.0, rng.uniform(0, 1), 0.5, 0.05]))
        oracle.write(CAMERA_POSITION, '<3f', *camera)
        oracle.write(CAMERA_FORWARD, '<3f', *forward)
        oracle.write(LOD_MULT, '<f', lod)
        oracle.write(TIME_MS, '<I', time_ms)
        oracle.write(GREEN_LIGHTS, '<B', cheat)
        oracle.write(SPRITE_SIZE, '<f', size)
        oracle.write(SPRITE_BRIGHTNESS, '<f', brightness)
        oracle.write(LIGHTS_ON_GROUND, '<f', ground)
        oracle.write(TRAFFIC_BRIGHTNESS, '<f', traffic)
        oracle.write(NUM_BRIGHT, '<I', 0)
        oracle.write(NUM_SHINY, '<I', 0)
        rands = [rng.randrange(32768) for _ in range(40)]
        oracle.rand_queue = list(rands)
        oracle.coronas, oracle.lights, oracle.shadows, oracle.im3d = [], [], [], []
        oracle.call(DISPLAY_ACTUAL_LIGHT, oracle.entity)
        oracle.call(BRIGHT_RENDER)
        bright = oracle.im3d
        oracle.im3d = []
        oracle.call(SHINY_RENDER)
        shiny = oracle.im3d
        used = len(rands) - len(oracle.rand_queue)
        words = [str(model_index), matrix_words(m), str(damaged)] + [fx(v) for v in camera + forward] + \
                [fx(lod), str(time_ms), str(oracle.riots), str(cheat), fx(size), fx(brightness), fx(ground),
                 fx(traffic), str(len(effects))]
        for pos, kind, rgb in effects:
            words += [fx(v) for v in pos] + [str(kind), str(rgb[0]), str(rgb[1])]
        words += [str(used)] + [str(v) for v in rands[:used]]
        result = [str(len(oracle.coronas))] + [' '.join(c) for c in oracle.coronas]
        result += ['|', str(len(oracle.lights))]
        for a in oracle.lights:
            result.append(' '.join([str(a[0] & 0xFF)] + [f'{v:08x}' for v in a[1:11]] +
                                   [str(a[11] & 0xFF), str(a[12] & 0xFF), str(a[13])]))
        result += ['|', str(len(oracle.shadows))]
        for a, pos in oracle.shadows:
            result.append(' '.join([f'{(a[0] - oracle.entity) & 0xFFFFFFFF:x}', str(a[1]), f'{a[2]:x}'] +
                                   [f'{v:08x}' for v in pos] + [f'{v:08x}' for v in a[4:8]] +
                                   [str(a[8] & 0xFFFF)] + [str(v & 0xFF) for v in a[9:12]] +
                                   [f'{v:08x}' for v in a[12:15]] + [str(a[15] & 0xFF), f'{a[16]:08x}']))
        for name, batches in (('bright', bright), ('shiny', shiny)):
            vertices = [v for b in batches if b[0] == 'V' for v in b[1]]
            indices = [i for b in batches if b[0] == 'I' for i in b[2]]
            result += ['|', str(len(vertices))]
            result += [' '.join(f'{x:08x}' for x in v) for v in vertices]
            result += [str(len(indices)), ' '.join(str(i) for i in indices)]
        out.write('dal ' + ' '.join(words) + ' = ' + ' '.join(result) + '\n')


def prepare(args):
    oracle = TrafficOracle(args.exe)
    rng = random.Random(0x5452464C)
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        phases(oracle, rng, out, args.records)
        orientations(oracle, rng, out, args.records)
        displays(oracle, rng, out, args.records * 4)
    counts = {'records': args.records}
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, **counts,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; the traffic light functions run as they are with the hooks the '
                          'module docstring lists'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(counts)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--records', type=int, default=1500)
    prepare(parser.parse_args())
