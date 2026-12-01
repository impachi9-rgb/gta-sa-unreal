"""Run the 1.0 US automobile physics in Unicorn with a car in the player's own water.

The scenes are those of prepare_vehicle_oracle.py (the real map's buildings, a car from
content/vehicles, CAutomobile::ProcessControl 0x6B1880, the CWorld::Process collision passes and
the physics of PreRender), but the water of data/water.dat is loaded through the original
CWaterLevel loader and cBuoyancy::ProcessBuoyancy (0x6C3EF0) runs: each car starts above or in
the sea near a shore of Los Santos or San Fierro, falls in and is driven while it floats, fills
with water and sinks (CAutomobile::ProcessBuoyancy 0x6A8C00). The waves move with the scene's
clock, water time offset and wavyness.

Besides the car's state each frame records what the car asked of its occupants and of the
effects: CPlayerPed::HandlePlayerBreath and ResetPlayerBreath calls on the driver (replaced and
counted), the splash particles cBuoyancy::AddSplashParticles gave FxSystem_c::AddParticle and
its AudioEngine.ReportWaterSplash calls (replaced and recorded). rand() returns 0 as in
prepare_vehicle_oracle.py. Only generated fixture data is written.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import struct

import prepare_ped_objects_oracle as objects_oracle
import prepare_ped_physics_oracle as base
import prepare_vehicle_oracle as car_oracle
from prepare_boat_oracle import BoatOracle, CENTRES, WATER_TIME_OFFSET, WAVYNESS, BUOYANCY_WATER_LEVEL, \
    BUOYANCY_IMMERSION
from prepare_ped_physics_oracle import bits, f32
from prepare_vehicle_oracle import FLOAT_STUB, HANDLING, hexes, scene_inputs
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP
import vehicle_glb

HANDLE_PLAYER_BREATH = 0x60A8D0
RESET_PLAYER_BREATH = 0x60A8A0
ADD_PARTICLE = 0x4AA440
REPORT_WATER_SPLASH = 0x506F00

VEHICLES = ['admiral', 'greenwoo', 'sultan', 'glendale', 'stratum', 'blistac']


class CarWaterOracle(BoatOracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.breaths = []
        self.resets = 0
        self.particles = []
        self.reports = 0

    def install_water_hooks(self):
        def ret(uc, pop, value=0):
            sp = uc.reg_read(UC_X86_REG_ESP)
            address, = struct.unpack('<I', uc.mem_read(sp, 4))
            uc.reg_write(UC_X86_REG_EAX, value & 0xFFFFFFFF)
            uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
            uc.reg_write(UC_X86_REG_EIP, address)

        def stack(uc, count):
            sp = uc.reg_read(UC_X86_REG_ESP)
            return struct.unpack(f'<{count}I', uc.mem_read(sp + 4, 4 * count))

        def breath(uc):  # thiscall (bool decrease, float multiplier)
            decrease, multiplier = stack(uc, 2)
            self.breaths.append((decrease & 0xFF, multiplier))
            ret(uc, 8)

        def reset(uc):
            self.resets += 1
            ret(uc, 0)

        def particle(uc):  # thiscall (pos*, vel*, timeSince, mult*, rotZ, brightness, lightMult, local)
            position, velocity = stack(uc, 2)
            self.particles.append(self.read(position, '<3f') + self.read(velocity, '<3f'))
            ret(uc, 0x20)

        def report(uc):  # thiscall (entity, volume, force)
            self.reports += 1
            ret(uc, 0xC)

        for address, function in ((HANDLE_PLAYER_BREATH, breath), (RESET_PLAYER_BREATH, reset),
                                  (ADD_PARTICLE, particle), (REPORT_WATER_SPLASH, report)):
            self.uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, _, f=function: f(uc), begin=address, end=address)

    def wet(self):
        tokens = ['wet', str(len(self.breaths))]
        tokens += [f'{d} {m:08x}' for d, m in self.breaths]
        tokens += [str(self.resets), str(self.reports), str(len(self.particles))]
        tokens += [hexes(p) for p in self.particles]
        self.breaths, self.resets, self.particles, self.reports = [], 0, [], 0
        return ' '.join(tokens)


def prepare(args):
    entities, inputs = objects_oracle.load_world(args.content)
    buildings = [e for e in entities if e['info'] is None]
    grid = {}
    for entity in buildings:
        grid.setdefault((int(entity['centre'][0] // 50), int(entity['centre'][1] // 50)), []).append(entity)
    vehicles = {name: vehicle_glb.load_vehicle(args.content / 'vehicles' / f'{name}.glb') for name in VEHICLES}
    # cBuoyancy::ProcessBuoyancy is the subject here: it runs.
    del car_oracle.SKIPS[0x6C3EF0]
    oracle = CarWaterOracle(args.exe)
    oracle.run_static_initialisers(args.exe)
    oracle.load_surfaces(args.content / 'data')
    oracle.load_handling(args.content / 'data')
    oracle.load_water(args.content / 'data')
    oracle.install_hooks()
    oracle.install_water_hooks()
    rng = random.Random(0x57455443)
    mark = oracle.top
    frames = submerged = drowning = engine_off = splashes = 0
    modes = {}
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        for scene in range(args.scenes):
            oracle.top = mark
            oracle.clear_scene()
            wavyness = f32(rng.choice([0.0, 0.3, 0.6, 1.0, rng.uniform(0, 1)]))
            offset = rng.randrange(0, 1 << 20)
            time_ms = rng.randrange(0, 1 << 30)
            oracle.write(WAVYNESS, '<f', wavyness)
            oracle.write(WATER_TIME_OFFSET, '<I', offset)
            oracle.write(base.TIME_MS, '<I', time_ms)
            while True:
                cx, cy = rng.choice(CENTRES)
                x, y = f32(cx + rng.uniform(-150, 150)), f32(cy + rng.uniform(-150, 150))
                found, level = oracle.water_level(x, y, 0.0)
                if found and abs(level) < 5.0:
                    break
            heading = f32(rng.uniform(-math.pi, math.pi))
            chosen = []
            gx0, gy0 = int(x // 50), int(y // 50)
            for gx in range(gx0 - 4, gx0 + 5):
                for gy in range(gy0 - 4, gy0 + 5):
                    for e in grid.get((gx, gy), []):
                        if math.hypot(e['centre'][0] - x, e['centre'][1] - y) - e['col']['model']['sphereRadius'] \
                                < args.radius:
                            chosen.append(e)
            name = VEHICLES[scene % len(VEHICLES)]
            vehicle = vehicles[name]
            index = oracle.handling_index(vehicle['handling'])
            mode = ['straight', 'turns', 'random', 'idle', 'reverse', 'random'][scene % 6]
            modes[mode] = modes.get(mode, 0) + 1
            fat = f32(1.0)
            oracle.write(FLOAT_STUB + 0x10, '<f', fat)
            out.write(f'scene {scene} {name} {index} {mode} {bits(fat):08x} {len(chosen)}\n')
            out.write(f'water {bits(wavyness):08x} {offset}\n')
            m = vehicle['model']
            out.write(f"vehicle {vehicle['modelId']} " + hexes((vehicle['wheelSizeFront'], vehicle['wheelSizeRear'])) + ' ' +
                      ' '.join(hexes(w) for w in vehicle['wheels']) + ' ' +
                      hexes(m['boxMin'] + m['boxMax'] + m['sphereCentre'] + (m['sphereRadius'],)) +
                      f" {len(m['spheres'])} " + ' '.join(hexes(s['centre'] + (s['radius'],)) + ' ' +
                                                         ' '.join(map(str, s['surface'])) for s in m['spheres']) +
                      f" {len(m['vertices'])} " + ' '.join(' '.join(map(str, v)) for v in m['vertices']) +
                      f" {len(m['triangles'])} " + ' '.join(' '.join(map(str, f)) for f in m['triangles']) + '\n')
            out.write('handling ' + ' '.join(f'{w:08x}' for w in oracle.read(HANDLING + 20 + 224 * index, '<56I')) + '\n')
            oracle.uc.mem_write(0xC1CDAC, b'\0')
            oracle.uc.mem_write(0xC1BFF8, bytes(4 * 0x2C))
            oracle.uc.mem_write(base.NO_MORE_TORQUE, b'\0')
            oracle.write(BUOYANCY_WATER_LEVEL, '<f', 0.0)
            oracle.write(BUOYANCY_IMMERSION, '<f', 0.0)
            for e in chosen:
                oracle.add_building(e)
                out.write(f"building {e['col']['file']} {e['col']['name']} {int(e['uses'])} " +
                          ' '.join(f'{bits(v):08x}' for row in e['matrix'] for v in row) + '\n')
            drop = rng.choice([0.0, 0.5, 1.5, 3.0, rng.uniform(-1.0, 2.0)])
            position = (x, y, f32(level + drop))
            car = oracle.create_car(vehicle, index, position, heading)
            if scene % 3 == 1:
                speed = rng.uniform(0.2, 0.6)
                oracle.write(car + 0x44, '<3f', f32(-math.sin(heading) * speed), f32(math.cos(heading) * speed),
                             f32(-rng.uniform(0.0, 0.3)))
            out.write('car ' + hexes(position + (heading,)) + ' ' + hexes(oracle.read(car + 0x44, '<3f')) + '\n')
            out.write('setup ' + oracle.state(car) + '\n')
            out.write('lines ' + oracle.model_line(car) + '\n')
            oracle.wet()
            base_step = rng.choice([1.0, 1.0, 1.0, 0.5, 1.6666666, 2.0])
            program = scene_inputs(rng, 'random' if mode == 'idle' else mode, args.frames)
            for frame in range(args.frames):
                time_step = f32(base_step * (rng.uniform(0.8, 1.2) if frame % 7 == 3 else 1.0))
                time_ms = (time_ms + int(time_step * 20)) & 0xFFFFFFFF
                lr, ud, accelerate, brake, handbrake = (0, 0, 0, 0, 0) if mode == 'idle' else program[frame]
                pad = {'lr': lr & 0xFFFF, 'ud': ud & 0xFFFF, 'accelerate': accelerate, 'brake': brake,
                       'handbrake': handbrake}
                oracle.tracing = args.trace == f'{scene}:{frame}'
                oracle.frame(car, time_step, time_ms, frame, pad)
                frames += 1
                physical, = oracle.read(car + 0x40, '<I')
                upper, = oracle.read(car + 0x428, '<I')
                submerged += bool(physical & 0x100)
                drowning += bool(upper & 0x40000000)
                engine_off += not upper & 0x10
                splashes += len(oracle.particles)
                out.write(f'step {bits(time_step):08x} {time_ms} {lr} {ud} {accelerate} {brake} {handbrake} '
                          f'= {oracle.state(car)}\n')
                out.write(oracle.wet() + '\n')
    identity = {'executable_sha256': base.EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'scenes': args.scenes,
                'frames': frames, 'frames_submerged': submerged, 'frames_drowning': drowning,
                'frames_engine_off': engine_off, 'splash_particles': splashes, 'modes': modes,
                'rand_calls': oracle.rand_calls, 'vehicles': VEHICLES,
                'inputs_sha256': {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in inputs[:4]},
                'water_sha256': hashlib.sha256((args.content / 'data' / 'water.dat').read_bytes()).hexdigest(),
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original CWaterLevel loader, CAutomobile::ProcessControl with '
                          'cBuoyancy::ProcessBuoyancy, ProcessCollision, ProcessShift, SetupSuspensionLines and '
                          'the wheel parts of PreRender with every routine they reach; the breath, particle and '
                          'splash sound calls recorded, the other services of prepare_vehicle_oracle.SKIPS replaced'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{args.scenes} scenes, {frames} frames, {submerged} submerged, {drowning} drowning, '
          f'{engine_off} with the engine off, {splashes} splash particles, modes {modes}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--scenes', type=int, default=24)
    parser.add_argument('--frames', type=int, default=700)
    parser.add_argument('--radius', type=float, default=110.0)
    parser.add_argument('--trace', default='', help='scene:frame whose stages are printed')
    prepare(parser.parse_args())
