"""Run the 1.0 US vehicle reflection and specular pipeline in Unicorn.

CCustomCarEnvMapPipeline::CustomPipeRenderCB (0x5D9900) is called on one-mesh atomics with the
Direct3D wrappers of RenderWare replaced by recorders, so the fixture holds what the callback
hands to Direct3D for tests/car_envmap_comparison.cpp:

- pack: 0x5D8BE0, the env map plugin's floats cut to bytes;
- flags: CustomPipeMaterialSetup (0x5DA560);
- light: CCustomCarEnvMapPipeline::PreRenderUpdate (0x5D8870), g_GameLight;
- mesh: the callback itself: D3DRS_SPECULARENABLE and light 1, the D3DMATERIAL9 (0x5DA790),
  the stage 1 operation, D3DTS_TEXTURE1, D3DRS_TEXTUREFACTOR, and the wave's atomic data and
  the material's render frame after the call.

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

RENDER_CB = 0x5D9900
MATERIAL_SETUP = 0x5DA560
PACK_MATERIAL = 0x5D8BE0
PRE_RENDER_UPDATE = 0x5D8870
GAME_LIGHT = 0xC02CB0
SPEC_INTENSITY = 0x8D12D0
ENV_MAT_OFFSET = 0x8D12C4
ENV_ATM_OFFSET = 0x8D12C8
SPEC_MAT_OFFSET = 0x8D12CC
ATOMIC_ID_OFFSET = 0x8D608C
RW_ENGINE = 0xC97B24
FX = 0xA9AE00
DIRECT_LIGHT = 0xC886EC
AMBIENT_SATURATED = 0x8E2418

# RenderWare's Direct3D wrappers and the draw calls (cdecl).
GET_RENDER_STATE = 0x7FC320
SET_RENDER_STATE = 0x7FC2D0
SET_STAGE_STATE = 0x7FC340
SET_TRANSFORM = 0x7FA390
SET_LIGHT = 0x7FA660
ENABLE_LIGHT = 0x7FA860
SET_MATERIAL = 0x7FC430
FRAME_GET_LTM = 0x7F0990
MATFX_GET_EFFECTS = 0x812140
DRAW = (0x5DA6A0, 0x5DA640)
IGNORED = (0x756D90, 0x7FDE70, 0x7FA1C0, 0x7FA090, 0x7F9F70, 0x7FE0A0, 0x5DAAC0)


class CarEnvMapOracle(Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.lighting = 1
        self.ltm = self.alloc(bytes(0x40))
        self.states = {}
        self.stage = {}
        self.transform = None
        self.light = {}
        self.material_set = None
        stub = self.alloc(b'\xc3' * 16)
        engine = self.alloc(bytes(0x100))
        self.engine = engine
        self.write(RW_ENGINE, '<I', engine)
        self.write(engine + 0x20, '<I', stub)  # RwRenderStateSet
        self.write(ENV_MAT_OFFSET, '<I', 0x20)
        self.write(SPEC_MAT_OFFSET, '<I', 0x24)
        self.write(ENV_ATM_OFFSET, '<I', 0x80)
        self.write(ATOMIC_ID_OFFSET, '<I', 0x90)
        for address in IGNORED:
            self.hook(address, lambda args: 0)
        for address in DRAW:
            self.hook(address, self.draw)
        self.hook(GET_RENDER_STATE, self.get_render_state)
        self.hook(SET_RENDER_STATE, lambda args: self.states.__setitem__(args[0], args[1]))
        self.hook(SET_STAGE_STATE, lambda args: self.stage.__setitem__((args[0], args[1]), args[2]))
        self.hook(SET_TRANSFORM, self.set_transform)
        self.hook(SET_LIGHT, lambda args: self.light.__setitem__('set', args[:2]))
        self.hook(ENABLE_LIGHT, lambda args: self.light.setdefault('enable', []).append(args[:2]))
        self.hook(SET_MATERIAL, self.set_material)
        self.hook(FRAME_GET_LTM, lambda args: self.ltm)
        self.hook(MATFX_GET_EFFECTS, lambda args: 0)
        # One atomic of one mesh, its geometry, clump frame, material and plugin data.
        self.geometry = self.alloc(bytes(0x40))
        self.frame = self.alloc(bytes(0x40))
        self.atomic = self.alloc(bytes(0x100))
        self.atomic_data = self.alloc(bytes(16))
        self.material = self.alloc(bytes(0x40))
        self.env_data = self.alloc(bytes(16))
        self.spec_data = self.alloc(bytes(16))
        self.texture = self.alloc(bytes(0x60))
        self.entry = self.alloc(bytes(0x18 + 0x40 + 0x24))
        self.out = self.alloc(bytes(16))
        self.write(self.atomic + 4, '<I', self.frame)
        self.write(self.atomic + 0x18, '<I', self.geometry)
        self.write(self.atomic + 0x80, '<I', self.atomic_data)
        self.write(self.entry + 0x18 + 4, '<I', 1)
        self.write(self.entry + 0x18 + 0x40 + 8, '<I', self.material)
        self.light_frame = self.alloc(bytes(0x60))
        light = self.alloc(bytes(0x40))
        self.write(light + 4, '<I', self.light_frame)
        self.write(DIRECT_LIGHT, '<I', light)

    def write(self, address, fmt, *values):
        self.uc.mem_write(address, struct.pack(fmt, *values))

    def hook(self, address, handler):
        def run(uc, _address, _size, _data):
            sp = uc.reg_read(UC_X86_REG_ESP)
            args = struct.unpack('<5I', uc.mem_read(sp, 20))
            result = handler(args[1:])
            if isinstance(result, int):
                uc.reg_write(UC_X86_REG_EAX, result)
            uc.reg_write(UC_X86_REG_ESP, sp + 4)
            uc.reg_write(UC_X86_REG_EIP, args[0])
        self.uc.hook_add(UC_HOOK_CODE, run, begin=address, end=address)

    def get_render_state(self, args):
        if args[0] != 0x89:
            raise RuntimeError(f'unexpected render state query {args[0]:#x}')
        self.write(args[1], '<I', self.lighting)

    def draw(self, args):
        """The mesh is drawn: what Direct3D holds at this moment is what the mesh is drawn with."""
        self.drawn = (dict(self.states), dict(self.stage), self.transform, list(self.light.get('enable', [])))

    def set_transform(self, args):
        if args[0] != 0x11:
            raise RuntimeError(f'unexpected transform {args[0]:#x}')
        self.transform = self.read(args[1], '<16I')

    def set_material(self, args):
        self.material_set = self.read(args[0], '<17I')

    def pack(self, values):
        source = self.alloc(struct.pack('<5fI', *values, 0))
        self.call(PACK_MATERIAL, source, self.out)
        packed = self.read(self.out, '<4bB')
        self.top = source
        return packed

    def flags(self, shininess, env_texture, name, specularity, spec_texture):
        self.write(self.material + 0x10, '<I', 0xFFFFFFFF)
        self.write(self.env_data, '<4bBxHI', 8, 8, 8, 8, shininess, 0, self.texture if env_texture else 0)
        self.uc.mem_write(self.texture + 0x10, name.encode('ascii') + b'\0')
        self.write(self.spec_data, '<fI', specularity, self.texture if spec_texture else 0)
        self.write(self.material + 0x20, '<II', self.env_data, self.spec_data)
        self.call(MATERIAL_SETUP, self.material, 0)
        return self.read(self.material + 0x10, '<I')[0]

    def game_light(self, at):
        self.write(self.light_frame + 0x30, '<3f', *at)
        self.call(PRE_RENDER_UPDATE)
        return self.read(GAME_LIGHT, '<26I')

    def mesh(self, r):
        self.states.clear()
        self.stage.clear()
        self.light.clear()
        self.transform = None
        self.material_set = None
        self.lighting = r['lighting']
        self.write(SPEC_INTENSITY, '<f', r['intensity'])
        self.write(FX + 0x54, '<I', r['quality'])
        self.write(self.engine + 8, '<H', r['frame'])
        self.write(self.ltm, '<3f4x3f4x3f4x3f4x', *r['ltm'])
        self.write(self.geometry + 8, '<I', r['geometry'])
        self.write(self.atomic + 0x3C, '<I', 0)
        self.write(self.atomic + 0x90 + 2, '<H', r['atomic'])
        self.write(self.atomic_data, '<3f', *r['wave'])
        self.write(self.material, '<I4BI3f', 0, *r['colour'], 0, r['surface'][0], 0.0, r['surface'][1])
        self.write(self.material + 0x10, '<I', r['flags'])
        self.write(self.env_data, '<4bBxHI', *r['data'], r['material_frame'], self.texture)
        self.write(self.spec_data, '<fI', r['specularity'], self.texture)
        self.write(self.material + 0x20, '<II', self.env_data, self.spec_data)
        self.write(AMBIENT_SATURATED, '<3f', *r['ambient'])
        self.call(RENDER_CB, self.entry, self.atomic, 1, r['geometry'])
        states, stage, transform, enables = self.drawn
        operation = stage.get((1, 1))
        cam = operation == 0x19
        wave = operation == 0x0E
        if operation not in (0x19, 0x0E, 1):
            raise RuntimeError(f'unexpected stage 1 operation {operation}')
        material = self.material_set or (0,) * 17
        transform = transform or (0,) * 16
        factor = states.get(0x3C, 0) if cam or wave else 0
        enabled = [e for e in enables if e[0] == 1]
        if bool(enabled) != bool(states.get(0x1D)):
            raise RuntimeError('light 1 and D3DRS_SPECULARENABLE disagree')
        return {
            'specular': int(bool(enabled) and enabled[0][1] == 1),
            'material': int(self.material_set is not None),
            'd3d': material,
            'cam': int(cam), 'wave': int(wave),
            'transform': (transform[0], transform[5], transform[8], transform[9]),
            'factor': factor,
            'wave_after': self.read(self.atomic_data, '<3I'),
            'frame_after': self.read(self.env_data + 6, '<H')[0],
        }


def random_ltm(rng, position):
    heading = rng.uniform(-math.pi, math.pi)
    pitch = rng.choice([0.0, 0.0, rng.uniform(-0.6, 0.6), rng.uniform(-math.pi, math.pi)])
    roll = rng.choice([0.0, 0.0, rng.uniform(-0.6, 0.6), rng.uniform(-math.pi, math.pi)])
    ch, sh, cp, sp, cr, sr = (math.cos(heading), math.sin(heading), math.cos(pitch), math.sin(pitch),
                              math.cos(roll), math.sin(roll))
    cross = lambda a, b: (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])
    forward = (-sh * cp, ch * cp, sp)
    level = cross((ch, sh, 0.0), forward)
    right = tuple(r * cr + u * sr for r, u in zip((ch, sh, 0.0), level))
    up = cross(right, forward)
    scale = rng.choice([1.0, 1.0, 1.0, rng.uniform(0.5, 2.0)])
    return [f32(v * scale) for v in right + forward + up] + list(position)


def prepare(args):
    oracle = CarEnvMapOracle(args.exe)
    rng = random.Random(0x454E564D)
    counts = {'pack': 0, 'flags': 0, 'light': 0, 'mesh': 0, 'cam': 0, 'wave': 0, 'specular': 0}
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        samples = [(1.0, 1.0, 1.0, 1.0, 0.09), (1.0, 1.0, 4.0, 4.0, 0.5), (1.0, 1.0, 1.0, 1.0, 0.0)]
        samples += [tuple(f32(rng.choice([0.05, 0.08, 0.1, 0.13, 0.15, 0.999, rng.uniform(-3, 3), rng.uniform(0, 1)]))
                          for _ in range(5)) for _ in range(400)]
        for values in samples:
            packed = oracle.pack(values)
            out.write('pack ' + ' '.join(f'{bits(f32(v)):08x}' for v in values) + ' = ' +
                      ' '.join(map(str, packed)) + '\n')
            counts['pack'] += 1
        for shininess in (0, 1, 22, 255):
            for env_texture in (0, 1):
                for name in ('xvehicleenv128', 'vehicleenvmap128', 'Xenv'):
                    for specularity in (0.0, 0.18, -0.5):
                        for spec_texture in (0, 1):
                            flags = oracle.flags(shininess, env_texture, name, f32(specularity), spec_texture)
                            out.write(f"flags {shininess} {env_texture} {int(name[0] == 'x')} "
                                      f'{bits(f32(specularity)):08x} {spec_texture} = {flags:08x}\n')
                            counts['flags'] += 1
        for _ in range(200):
            at = [f32(rng.uniform(-1, 1) * rng.choice([1.0, 1.0, 0.0, 3.0])) for _ in range(3)]
            light = oracle.game_light(at)
            out.write('light ' + ' '.join(f'{bits(v):08x}' for v in at) + ' = ' +
                      ' '.join(f'{v:08x}' for v in light) + '\n')
            counts['light'] += 1
        frame = 0
        for _ in range(args.meshes):
            position = [f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-10, 300))]
            if rng.random() < 0.05:
                position[rng.randrange(2)] = f32(rng.choice([0.0, 50.0, -50.0, 100.0, 12.5]))
            ltm = random_ltm(rng, position)
            forward = ltm[3:6]
            kind = rng.random()
            if kind < 0.1:
                previous = [0.0, 0.0]
            elif kind < 0.2:
                previous = position[:2]
            else:
                # Mostly along the vehicle's axis, forwards or in reverse, as a frame's movement.
                step = rng.uniform(-3, 3)
                side = rng.uniform(-0.5, 0.5) * rng.choice([0, 0, 1, 20])
                previous = [f32(position[0] - forward[0] * step + side), f32(position[1] - forward[1] * step - side)]
            frame = (frame + rng.choice([0, 1, 1, 3])) & 0xFFFF
            trans = lambda: rng.choice([8, 8, 8, 32, 32, rng.choice([1, 2, 5, 16, 127, -8, -128, -3])])
            record = {
                'flags': rng.choice([0, 1, 2, 4, 5, 6, 5, 6, 3, 7]) | rng.choice([0, 0, 0xFFFFFFF8, 0x3F800000 & ~7]),
                'data': (rng.choice([8, 8, 4, 16, -8, 127]), rng.choice([8, 8, 4, 16, -8, -128]), trans(), trans(),
                         rng.choice([22, 20, 25, 33, 38, 12, 127, 255, 0, rng.randrange(256)])),
                'material_frame': frame if rng.random() < 0.3 else (frame - 1) & 0xFFFF,
                'specularity': f32(rng.choice([0.3, 0.2, 0.1, 0.15, 0.25, 0.18, 1.0, 0.0, rng.uniform(0, 2)])),
                'wave': (f32(rng.choice([0.0, rng.uniform(0, 1), rng.uniform(0, 1), 0.999999])), *previous),
                'ltm': ltm,
                'frame': frame,
                'atomic': rng.choice([0, 0, 0, 0x2000, 0x4000, 0x6000, 0x0001, 0x9FFF]),
                'geometry': rng.choice([0xF5, 0xF5, 0x75, 0xB5, 0x35, 0xFD, 0xF5]),
                'lighting': rng.choice([1, 1, 1, 1, 0]),
                'quality': rng.choice([0, 1, 2, 3]),
                'intensity': f32(rng.choice([1.0, rng.uniform(0, 1.2), rng.uniform(0, 1.2), 0.0, 5.0, 12.0])),
                'colour': rng.choice([(255, 255, 255, 255), (60, 255, 0, 255), (255, 255, 255, 128),
                                      tuple(rng.randrange(256) for _ in range(4))]),
                'surface': (f32(rng.choice([0.5, 0.4, 0.3, 1.0, 0.0, rng.uniform(0, 1)])),
                            f32(rng.choice([1.0, 1.0, rng.uniform(0, 1)]))),
                'ambient': tuple(f32(rng.uniform(0, 1.3)) for _ in range(3)),
            }
            result = oracle.mesh(record)
            fields = [f"{record['flags']:08x}", *map(str, record['data']), str(record['material_frame']),
                      f"{bits(record['specularity']):08x}", *(f'{bits(v):08x}' for v in record['wave']),
                      *(f'{bits(v):08x}' for v in record['ltm']), str(record['frame']), f"{record['atomic']:04x}",
                      f"{record['geometry']:02x}", str(record['lighting']), str(record['quality']),
                      f"{bits(record['intensity']):08x}", *map(str, record['colour']),
                      *(f'{bits(v):08x}' for v in record['surface']), *(f'{bits(v):08x}' for v in record['ambient'])]
            results = [str(result['specular']), str(result['material']), *(f'{v:08x}' for v in result['d3d']),
                       str(result['cam']), str(result['wave']), *(f'{v:08x}' for v in result['transform']),
                       f"{result['factor']:08x}", *(f'{v:08x}' for v in result['wave_after']),
                       str(result['frame_after'])]
            out.write('mesh ' + ' '.join(fields) + ' = ' + ' '.join(results) + '\n')
            counts['mesh'] += 1
            counts['cam'] += result['cam']
            counts['wave'] += result['wave']
            counts['specular'] += result['specular']
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, **counts,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original CustomPipeRenderCB (0x5D9900), CustomPipeMaterialSetup '
                          '(0x5DA560), 0x5D8BE0 and PreRenderUpdate (0x5D8870) with the RenderWare Direct3D '
                          'wrappers recorded'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(', '.join(f'{count} {name}' for name, count in counts.items()))


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--meshes', type=int, default=6000)
    prepare(parser.parse_args())
