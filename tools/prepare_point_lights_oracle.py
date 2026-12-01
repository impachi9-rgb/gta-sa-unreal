"""Run CPointLights of gta_sa.exe 1.0 US in Unicorn for tests/point_lights_comparison.cpp.

Two kinds of records:

- add: CPointLights::AddLight (0x7000E0) called a few times from a starting light count, the
  camera at TheCamera's placement (0xB6F02C, no matrix); the list (count and every entry added)
  after the calls;
- gen: CPointLights::GenerateLightsAffectingObject (0x6FFBB0) on a generated list (written into
  aLights, 0xC3F0E0) for an object position and entity, with or without m_fDynamicLighting, from a
  generated state of the extra directional lights, outdoors or in an interior (CGame::currArea,
  0xB72914). Light::AddAnExtraDirectionalLight (0x735840) and RpLightSetColor (0x751A90) run as
  they are; RwMatrixUpdate (0x7F18A0) and RwFrameUpdateObjects (0x7F0910) are skipped (they only
  mark the frame dirty). Recorded: the return, the dynamic lighting, NumExtraDirLightsInWorld
  (0xC88708) and for each of the six lights its flags byte, colour, frame at vector and the
  intensity array entry (0xC8867C).

Only generated oracle data is written.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random
import struct

from prepare_collision_oracle import EXE_HASH, Oracle, bits, f32
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EIP, UC_X86_REG_ESP

ADD_LIGHT = 0x7000E0
GENERATE = 0x6FFBB0
MATRIX_UPDATE = 0x7F18A0
FRAME_UPDATE_OBJECTS = 0x7F0910
NUM_LIGHTS = 0xC3F0D0
LIGHTS = 0xC3F0E0
CAMERA_MATRIX = 0xB6F03C
CAMERA_PLACEMENT = 0xB6F02C
CURR_AREA = 0xB72914
EXTRA_LIGHTS = 0xC886F0
EXTRA_INTENSITY = 0xC8867C
EXTRA_COUNT = 0xC88708


class PointLightsOracle(Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.extra = []
        for slot in range(6):
            light = self.alloc(bytes(0x40))
            frame = self.alloc(bytes(0x100))
            self.write(light + 4, '<I', frame)
            self.write(EXTRA_LIGHTS + 4 * slot, '<I', light)
            self.extra.append((light, frame))
        self.write(CAMERA_MATRIX, '<I', 0)
        for address in (MATRIX_UPDATE, FRAME_UPDATE_OBJECTS):
            self.skip(address)
        self.args = self.alloc(bytes(16))
        self.dynamic = self.alloc(bytes(16))
        self.position = self.alloc(bytes(16))
        # push [args + 12]; push [args + 8]; push [args + 4]; call Generate; add esp, 12;
        # fstp dword [args]; ret. Written once: Unicorn keeps translated blocks of rewritten code.
        self.code = self.alloc(bytes(64))
        call = GENERATE - (self.code + 18 + 5)
        self.uc.mem_write(self.code, bytes.fromhex('ff35') + struct.pack('<I', self.args + 12) +
                          bytes.fromhex('ff35') + struct.pack('<I', self.args + 8) +
                          bytes.fromhex('ff35') + struct.pack('<I', self.args + 4) +
                          bytes.fromhex('e8') + struct.pack('<i', call) + bytes.fromhex('83c40c') +
                          bytes.fromhex('d91d') + struct.pack('<I', self.args) + bytes.fromhex('c3'))

    def write(self, address, fmt, *values):
        self.uc.mem_write(address, struct.pack(fmt, *values))

    def skip(self, address):
        def run(uc, _address, _size, _data):
            sp = uc.reg_read(UC_X86_REG_ESP)
            uc.reg_write(UC_X86_REG_ESP, sp + 4)
            uc.reg_write(UC_X86_REG_EIP, struct.unpack('<I', uc.mem_read(sp, 4))[0])
        self.uc.hook_add(UC_HOOK_CODE, run, begin=address, end=address)

    def add(self, camera, start, calls):
        self.write(CAMERA_PLACEMENT, '<3f', *camera)
        self.write(NUM_LIGHTS, '<i', start)
        self.uc.mem_write(LIGHTS, bytes(0x30 * 32))
        for c in calls:
            words = struct.unpack('<14I', struct.pack('<I3f3f4fIII', c['type'], *c['pos'], *c['dir'], c['range'],
                                                      *c['rgb'], c['fog'], c['shadows'], c['entity']))
            self.call(ADD_LIGHT, *words)
        count, = self.read(NUM_LIGHTS, '<i')
        entries = [self.read(LIGHTS + 0x30 * i, '<11I3B') for i in range(start, count)]
        return count, entries

    def generate(self, lights, position, entity, dynamic, interior, state):
        self.write(NUM_LIGHTS, '<i', len(lights))
        for i, l in enumerate(lights):
            self.write(LIGHTS + 0x30 * i, '<3f3f4fi3B', *l['pos'], *l['dir'], l['range'], *l['rgb'], l['entity'],
                       l['type'], l['fog'], l['shadows'])
        self.write(CURR_AREA, '<i', 1 if interior else 0)
        for slot, (light, frame) in enumerate(self.extra):
            s = state['slots'][slot]
            self.write(light + 2, '<B', s['on'])
            self.write(light + 0x18, '<4f', *s['rgb'], 1.0)
            self.write(frame + 0x30, '<3f', *s['at'])
            self.write(EXTRA_INTENSITY + 4 * slot, '<f', s['intensity'])
        self.write(EXTRA_COUNT, '<i', state['count'])
        self.write(self.position, '<3f', *position)
        self.write(self.dynamic, '<f', 0.0 if dynamic is None else dynamic)
        self.write(self.args + 4, '<III', self.position, 0 if dynamic is None else self.dynamic, entity)
        self.call(self.code)
        result = list(self.read(self.args, '<I')) + list(self.read(self.dynamic, '<I'))
        result += list(self.read(EXTRA_COUNT, '<I'))
        for slot, (light, frame) in enumerate(self.extra):
            result += list(self.read(light + 2, '<B')) + list(self.read(light + 0x18, '<3I')) + \
                list(self.read(frame + 0x30, '<3I')) + list(self.read(EXTRA_INTENSITY + 4 * slot, '<I'))
        return result


def unit(rng):
    while True:
        v = [rng.uniform(-1, 1) for _ in range(3)]
        n = sum(c * c for c in v) ** 0.5
        if 0.1 < n <= 1:
            return [f32(c / n) for c in v]


def colour(rng):
    return [f32(rng.choice([0.0, 1.0, rng.uniform(0, 1), rng.randrange(256) / 256.0])) for _ in range(3)]


def near(rng, centre, spread):
    return [f32(c + rng.uniform(-spread, spread)) for c in centre]


def light(rng, centre, entities):
    kind = rng.choice([0, 0, 0, 1, 1, 2, 3, 4])
    spread = rng.choice([5.0, 20.0, 40.0])
    r = {'type': kind, 'pos': near(rng, centre, spread), 'dir': unit(rng) if kind == 1 else [0.0, 0.0, 0.0],
         'range': f32(rng.choice([12.0, 20.0, 10.0, 8.0, 0.0, rng.uniform(1, 40)])), 'rgb': colour(rng),
         'fog': rng.choice([0, 0, 1, 2]), 'shadows': rng.choice([0, 1]), 'entity': rng.choice(entities)}
    if rng.random() < 0.05:
        r['pos'] = list(centre)  # the light at the object: distance 0
    if rng.random() < 0.05:
        r['dir'] = [float('nan'), 0.0, 0.0]
    return r


def edge(rng, centre, reach):
    """A position at exactly reach on one axis or in 3D from centre (the strict comparisons)."""
    d = unit(rng)
    choice = rng.randrange(3)
    if choice == 0:
        return [f32(centre[0] + reach), centre[1], centre[2]]
    if choice == 1:
        return [centre[0], f32(centre[1] - reach), centre[2]]
    return [f32(centre[k] + d[k] * reach) for k in range(3)]


def words(values):
    return ' '.join(f'{bits(v):08x}' for v in values)


def light_words(l):
    return f"{l['type']} {words(l['pos'])} {words(l['dir'])} {bits(l['range']):08x} {words(l['rgb'])} " \
           f"{l['fog']} {l['shadows']} {l['entity']}"


def prepare(args):
    oracle = PointLightsOracle(args.exe)
    rng = random.Random(0x504C4954)
    counts = {'add': 0, 'gen': 0}
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        for _ in range(args.records):
            camera = [f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-3000, 3000)), f32(rng.uniform(0, 200))]
            if rng.random() < 0.3:
                camera = [float(round(c)) for c in camera]  # edges exact: whole metres
            start = rng.choice([0, 0, 0, 5, 28, 31, 32])
            calls = []
            for _ in range(rng.randrange(1, 8)):
                c = light(rng, camera, [0, 0, 0x1000])
                reach = f32(c['range'] + 15.0)
                if rng.random() < 0.2:
                    c['pos'] = edge(rng, camera, reach)
                elif rng.random() < 0.2:
                    c['pos'] = edge(rng, camera, f32(reach * 0.75))
                calls.append(c)
            count, entries = oracle.add(camera, start, calls)
            out.write(f'add {words(camera)} {start} {len(calls)} ' + ' '.join(light_words(c) for c in calls) +
                      f' = {count} ' + ' '.join(' '.join(f'{v:x}' for v in e) for e in entries) + '\n')
            counts['add'] += 1
        for _ in range(args.records):
            position = [f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-3000, 3000)), f32(rng.uniform(0, 200))]
            if rng.random() < 0.3:
                position = [float(round(c)) for c in position]
            entity = rng.choice([0x1000, 0x2000])
            lights = []
            for _ in range(rng.choice([0, 1, 2, 3, 5, 8, 12, 32])):
                l = light(rng, position, [0, 0x1000, 0x2000])
                if rng.random() < 0.1:
                    l['pos'] = edge(rng, position, l['range'])
                elif rng.random() < 0.1:
                    l['pos'] = edge(rng, position, f32(l['range'] * 0.5))
                lights.append(l)
            dynamic = rng.choice([None, 0.0, 0.0, f32(rng.uniform(0, 2))])
            interior = rng.random() < 0.3
            slots = []
            for _ in range(6):
                slots.append({'on': rng.choice([0, 1]), 'rgb': colour(rng), 'at': unit(rng),
                              'intensity': f32(rng.choice([0.0, 1.0, rng.uniform(0, 1)]))})
            state = {'count': rng.choice([0, 0, 0, 1, 3, 4, 6]), 'slots': slots}
            result = oracle.generate(lights, position, entity, dynamic, interior, state)
            out.write(f'gen {words(position)} {entity} ' +
                      ('- ' if dynamic is None else f'{bits(dynamic):08x} ') + f'{int(interior)} {state["count"]} ' +
                      ' '.join(f"{s['on']} {words(s['rgb'])} {words(s['at'])} {bits(s['intensity']):08x}" for s in slots) +
                      f' {len(lights)} ' + ' '.join(light_words(l) for l in lights) + ' = ' +
                      ' '.join(f'{v:x}' for v in result) + '\n')
            counts['gen'] += 1
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, **counts,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original AddLight, GenerateLightsAffectingObject, '
                          'AddAnExtraDirectionalLight and RpLightSetColor; RwMatrixUpdate and '
                          'RwFrameUpdateObjects skipped'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f"{counts['add']} add, {counts['gen']} gen")


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--records', type=int, default=3000)
    prepare(parser.parse_args())
