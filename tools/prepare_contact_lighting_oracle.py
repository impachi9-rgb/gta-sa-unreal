"""Run the 1.0 US contact surface brightness code in Unicorn against the player's own collision.

CPhysical::m_fContactSurfaceBrightness (+0x12C) is what CPhysical::GetLightingFromCol adds to
the ambient when peds and vehicles are lit. The fixture holds three kinds of records for
tests/contact_lighting_comparison.cpp:

- col: tColLighting::GetCurrentLighting (0x59F0C0) for lighting bytes, day/night balances
  (CCustomBuildingDNPipeline::m_fDNBalanceParam, 0x8D12C0) and scales;
- veh: CVehicle::CalculateLightingFromCollision (0x6D0CF0) on the four wheel lighting bytes;
- scene/building/ped/step: walking peds on real collision models as the ped physics oracle
  steps them (prepare_ped_physics_oracle.PedOracle: CPed::ProcessControl, the collision and
  shift passes), with a balance per scene; CPed::ProcessEntityCollision (0x5E2530) writes the
  brightness from the ground line's CColPoint::m_nLightingB. Each step records the brightness,
  the position and the standing flag.

Only generated oracle data is written.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import struct

import prepare_ped_physics_oracle as ped_oracle
from prepare_ped_physics_oracle import PedOracle, bits, f32, placement, transform
from prepare_collision_oracle import load_models
from unicorn import __version__ as UNICORN_VERSION

EXE_HASH = ped_oracle.EXE_HASH
GET_CURRENT_LIGHTING = 0x59F0C0
CALCULATE_LIGHTING_FROM_COLLISION = 0x6D0CF0
DN_BALANCE = 0x8D12C0
BRIGHTNESS = 0x12C


class LightingOracle(PedOracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.result = self.alloc(bytes(16))
        self.vehicle = self.alloc(bytes(0x600))
        self.code = self.alloc(bytes(64))
        # push dword [scale]; push dword [lighting]; call GetCurrentLighting; add esp, 8;
        # fstp dword [result]; ret. Written once: Unicorn keeps translated blocks of rewritten code.
        call = GET_CURRENT_LIGHTING - (self.code + 17)
        self.uc.mem_write(self.code, bytes.fromhex('ff35') + struct.pack('<I', self.result + 8) +
                          bytes.fromhex('ff35') + struct.pack('<I', self.result + 4) +
                          bytes.fromhex('e8') + struct.pack('<i', call) + bytes.fromhex('83c408') +
                          bytes.fromhex('d91d') + struct.pack('<I', self.result) + bytes.fromhex('c3'))

    def current_lighting(self, lighting, balance, scale):
        """GetCurrentLighting(lighting, scale) (cdecl, result in ST0) through the trampoline."""
        self.write(DN_BALANCE, '<f', balance)
        self.write(self.result + 4, '<If', lighting, scale)
        self.call(self.code)
        return self.read(self.result, '<f')[0]

    def vehicle_lighting(self, wheels, balance):
        self.write(DN_BALANCE, '<f', balance)
        self.uc.mem_write(self.vehicle + 0x574, bytes(wheels))
        self.write(self.vehicle + BRIGHTNESS, '<f', -1.0)
        self.call(CALCULATE_LIGHTING_FROM_COLLISION, ecx=self.vehicle)
        return self.read(self.vehicle + BRIGHTNESS, '<f')[0]


def balances(rng):
    return [0.0, 1.0, 0.5] + [f32(rng.uniform(0, 1)) for _ in range(5)]


def prepare(args):
    oracle = LightingOracle(args.exe)
    rng = random.Random(0x4C494748)
    records = {'col': 0, 'veh': 0}
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        for lighting in range(256):
            for balance in balances(rng):
                for scale in (0.5, 0.5, f32(rng.uniform(0, 2))):
                    value = oracle.current_lighting(lighting, f32(balance), f32(scale))
                    out.write(f'col {lighting} {bits(f32(balance)):08x} {bits(f32(scale)):08x} {bits(value):08x}\n')
                    records['col'] += 1
        for _ in range(args.vehicles):
            wheels = [rng.randrange(256) for _ in range(4)]
            balance = f32(rng.choice([0.0, 1.0, rng.uniform(0, 1)]))
            value = oracle.vehicle_lighting(wheels, balance)
            out.write(f"veh {' '.join(map(str, wheels))} {bits(balance):08x} {bits(value):08x}\n")
            records['veh'] += 1

        oracle.load_surfaces(args.content / 'data')
        oracle.install_physics_hooks()
        oracle.ped_col_model()
        models = [m for m in load_models(args.content / 'collision', None)
                  if 40 <= len(m['model']['triangles']) <= 2500 and not m['model']['spheres']]
        models = [m for m in models
                  if 6 <= max(m['model']['boxMax'][i] - m['model']['boxMin'][i] for i in range(2)) <= 80]
        # Models whose triangles carry more than one lighting value: the brightness changes underfoot.
        varied = [m for m in models if len({t[4] for t in m['model']['triangles']}) > 3]
        mark = oracle.top
        frames = 0
        landed = 0
        for scene in range(args.scenes):
            oracle.top = mark
            oracle.buildings = []
            oracle.clear_sectors()
            centre = (f32(50 * rng.randrange(-50, 50) + rng.uniform(-3, 3)),
                      f32(50 * rng.randrange(-50, 50) + rng.uniform(-3, 3)))
            base_z = f32(rng.uniform(0, 60))
            chosen = [rng.choice(varied)] + rng.sample(models, args.buildings - 1)
            placements = []
            for index, entry in enumerate(chosen):
                m = entry['model']
                heading = rng.choice([0.0, math.pi / 2, math.pi, -math.pi / 2, rng.uniform(-math.pi, math.pi)])
                spread = 0 if index == 0 else rng.uniform(2, 12)
                angle = rng.uniform(-math.pi, math.pi)
                where = (centre[0] + spread * math.cos(angle), centre[1] + spread * math.sin(angle))
                z = base_z + (0 if index == 0 else rng.uniform(-3, 3))
                matrix = placement(rng, m, where, heading, z)
                oracle.add_building(m, matrix)
                placements.append((entry, matrix))
            ped_type = rng.choice([0, 0, 1, 7])
            balance = f32(rng.choice([0.0, 1.0, rng.uniform(0, 1), rng.uniform(0, 1)]))
            oracle.write(DN_BALANCE, '<f', balance)
            first = chosen[0]['model']
            top = transform(placements[0][1], (0.0, 0.0, first['boxMax'][2]))[2]
            height = f32(max(top, base_z) + rng.uniform(1.2, 3.0))
            start = (f32(centre[0] + rng.uniform(-2, 2)), f32(centre[1] + rng.uniform(-2, 2)), height)
            heading = f32(rng.uniform(-math.pi, math.pi))
            ped = oracle.create_ped(ped_type, start, heading)
            brightness = f32(rng.choice([1.0, rng.uniform(0, 1)]))
            oracle.write(ped + BRIGHTNESS, '<f', brightness)
            out.write(f'scene {scene} {len(placements)} {ped_type} {bits(balance):08x} {bits(brightness):08x}\n')
            for entry, matrix in placements:
                out.write(f"building {entry['file']} {entry['name']} " +
                          ' '.join(f'{bits(v):08x}' for row in matrix for v in row) + '\n')
            out.write('ped ' + oracle.state(ped) + '\n')
            base_step = rng.choice([1.0, 1.0, 0.5, 1.6666666, 2.5, 0.3333333])
            time_ms = rng.randrange(0, 1 << 30)
            speed = 0.0
            turn = 0.0
            for frame in range(args.frames):
                if frame % 20 == 0:
                    speed = rng.choice([0.0, 0.035, 0.09, 0.14, 0.25])
                    turn = rng.uniform(-0.06, 0.06)
                time_step = f32(base_step * (rng.uniform(0.8, 1.2) if frame % 7 == 3 else 1.0))
                heading = f32(heading + turn * time_step)
                if heading > math.pi:
                    heading = f32(heading - 2 * math.pi)
                elif heading < -math.pi:
                    heading = f32(heading + 2 * math.pi)
                distance = f32(speed * time_step)
                root = (f32(-math.sin(heading) * distance), f32(math.cos(heading) * distance))
                time_ms = (time_ms + int(time_step * 20)) & 0xFFFFFFFF
                oracle.frame(ped, time_step, time_ms, root, heading, (0, 0), frame)
                value, = oracle.read(ped + BRIGHTNESS, '<f')
                mat, = oracle.read(ped + 0x14, '<I')
                pos = oracle.read(mat + 0x30, '<3f')
                standing = oracle.read(ped + 0x46C, '<I')[0] & 1
                frames += 1
                landed += value != brightness
                out.write(f'step {bits(time_step):08x} {time_ms} {bits(root[0]):08x} {bits(root[1]):08x} '
                          f'{bits(heading):08x} = {bits(value):08x} ' +
                          ' '.join(f'{bits(v):08x}' for v in pos) + f' {standing}\n')
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'scenes': args.scenes,
                'frames': frames, 'frames_with_changed_brightness': landed, **records,
                'surface_data_sha256': {n: hashlib.sha256((args.content / 'data' / n).read_bytes()).hexdigest()
                                        for n in ('surface.dat', 'surfinfo.dat')},
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original GetCurrentLighting, CalculateLightingFromCollision and '
                          'the ped physics frame of prepare_ped_physics_oracle.py'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f"{records['col']} col, {records['veh']} veh, {args.scenes} scenes, {frames} frames, "
          f'{landed} with a changed brightness')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--scenes', type=int, default=60)
    parser.add_argument('--frames', type=int, default=80)
    parser.add_argument('--buildings', type=int, default=3)
    parser.add_argument('--vehicles', type=int, default=2000)
    prepare(parser.parse_args())
