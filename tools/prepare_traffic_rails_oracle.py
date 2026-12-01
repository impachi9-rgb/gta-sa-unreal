"""Run the 1.0 US CCarCtrl::UpdateCarOnRails (0x436540) in Unicorn on the player's own roads and map.

The original CPathFind loads every nodes*.dat of content/paths and the buildings of the map around
a car node are placed in the sectors (as tools/prepare_car_car_oracle.py does). A real CAutomobile
from content/vehicles is put near the node, the original CCarCtrl::JoinCarWithRoadSystem gives
it its CAutoPilot, it is made STATUS_SIMPLE with a speed on rails (the original
CAutoPilot::ModifySpeed sets the time of its curve), and the original UpdateCarOnRails runs frame
after frame with every routine it reaches: SlowCarOnRailsDownForTrafficAndLights,
PickNextNodeAccordingStrategy (rand replaced by the CRT sequence from a recorded seed),
CCurves::CalcCurvePoint, CCarCtrl::DragCarToPoint with CCollision::ProcessLineSphere,
IsStoredPolyStillValidVerticalLine and CWorld::ProcessVerticalLine. Now and then the harness
changes the speed limit the traffic gave, makes the car wait or loses the road under it. The
fixture records the car before and after every call. Only generated fixture data is written.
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
import prepare_ped_vehicles_oracle as pv
import prepare_traffic_follow_oracle as follow
import prepare_vehicle_oracle as vehicle_oracle
from prepare_ped_physics_oracle import bits, f32
from prepare_ped_vehicles_oracle import hexes
from unicorn import __version__ as UNICORN_VERSION

VEHICLES = ['greenwoo', 'admiral', 'sultan', 'patriot', 'mule', 'benson']
AREAS = [13, 14, 15, 21, 22, 23]
UPDATE_CAR_ON_RAILS = 0x436540
MODIFY_SPEED = 0x41B980


class RailsOracle(follow.FollowOracle):
    def poly(self, address):
        return hexes(self.read(address, '<9f')) + f" {self.read(address + 0x24, '<B')[0]} {self.read(address + 0x28, '<B')[0]}"

    def state(self, car):
        r = self.read
        mat, = r(car + 0x14, '<I')
        return ' '.join([hexes(r(mat, '<3f4x3f4x3f4x3f') + r(car + 0x44, '<3f')), self.pilot(car),
                         ' '.join(map(str, r(car + 0x39C, '<2I'))), hexes(r(car + 0x3C8, '<2f')),
                         str(r(car + 0x3E1, '<B')[0]), str(r(car + 0x36, '<B')[0] >> 3),
                         hexes(r(car + 0x4E4, '<2f') + r(car + 0x494, '<f')), self.poly(car + 0x51C),
                         self.poly(car + 0x548), str(self.entity_index(r(car + 0x48C, '<I')[0])),
                         ' '.join(map(str, r(car + 0x574, '<4B')))])


def prepare(args):
    entities, inputs = objects_oracle.load_world(args.content)
    buildings = [e for e in entities if e['info'] is None]
    grid = {}
    for entity in buildings:
        grid.setdefault((int(entity['centre'][0] // 50), int(entity['centre'][1] // 50)), []).append(entity)
    points = vehicle_oracle.vehicle_nodes(args.content, AREAS)
    vehicles = {name: pv.vehicle_glb.load_vehicle(args.content / 'vehicles' / f'{name}.glb') for name in VEHICLES}
    oracle = RailsOracle(args.exe)
    oracle.run_static_initialisers(args.exe)
    oracle.load_surfaces(args.content / 'data')
    oracle.load_handling(args.content / 'data')
    oracle.install_physics_hooks()
    oracle.install_path_hooks()
    oracle.load_paths(args.content)
    rng = random.Random(0x5241494C)
    cases = calls = stepped = left = waited = 0
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        mark = oracle.top
        for case in range(args.cases):
            oracle.top = mark
            oracle.clear_scene()
            name = VEHICLES[case % len(VEHICLES)]
            vehicle = vehicles[name]
            x, y, z, heading = rng.choice(points)
            chosen = []
            cx, cy = int(x // 50), int(y // 50)
            for gx in range(cx - 2, cx + 3):
                for gy in range(cy - 2, cy + 3):
                    for e in grid.get((gx, gy), []):
                        if math.hypot(e['centre'][0] - x, e['centre'][1] - y) - e['col']['model']['sphereRadius'] \
                                < args.radius:
                            chosen.append(e)
            if len(chosen) > args.max_entities:
                chosen = sorted(chosen, key=lambda e: math.hypot(e['centre'][0] - x, e['centre'][1] - y))
                chosen = chosen[:args.max_entities]
            heading = heading + rng.choice([0.0, 0.0, math.pi]) + rng.uniform(-0.3, 0.3)
            car = oracle.create_car(vehicle, oracle.handling_index(vehicle['handling']),
                                    (f32(x + rng.uniform(-2.0, 2.0)), f32(y + rng.uniform(-2.0, 2.0)), f32(z + 1.0)),
                                    f32(heading))
            oracle.seed = rng.getrandbits(32)
            oracle.call(follow.JOIN_CAR_WITH_ROAD_SYSTEM, car)
            if oracle.read(car + 0x3A4, '<H')[0] == 0xFFFF or oracle.read(car + 0x3A6, '<H')[0] == 0xFFFF:
                continue
            info, = oracle.read(base.MODEL_INFO_PTRS + 4 * vehicle['modelId'], '<I')
            colmodel, = oracle.read(info + 0x14, '<I')
            out.write(f'scene {case} {len(chosen)}\n')
            for e in chosen:
                oracle.add_entity(e, -1)
                out.write(f"building {e['col']['file']} {e['col']['name']} {int(e['uses'])} " +
                          ' '.join(f'{bits(v):08x}' for row in e['matrix'] for v in row) + '\n')
            cruise = rng.randrange(8, 28)
            seed = rng.randrange(0, 65536)
            time_ms = rng.randrange(20000, 1 << 24)
            oracle.write(base.TIME_MS, '<I', time_ms)
            oracle.uc.mem_write(car + 0x36, bytes([2 | 2 << 3]))       # a vehicle, STATUS_SIMPLE
            oracle.write(car + 0x20, '<H', seed)
            oracle.uc.mem_write(car + 0x3D0, bytes([cruise]))
            oracle.write(car + 0x3D4, '<f', 1.0)
            oracle.uc.mem_write(car + 0x3B9, bytes([rng.choice([0, 0, 0, 1, 4])]))
            oracle.uc.mem_write(car + 0x3BA, bytes([1]))               # MISSION_CRUISE
            oracle.uc.mem_write(car + 0x3BB, bytes([0]))
            # The time of the first curve from the speed, and a place somewhere along it.
            oracle.write(car + 0x39C, '<2I', time_ms, 1000)
            speed = f32(rng.uniform(0.0, 1.0) * cruise)
            oracle.call(MODIFY_SPEED, bits(speed), ecx=car + 0x390)
            to_spend, = oracle.read(car + 0x3A0, '<I')
            oracle.write(car + 0x39C, '<I', (time_ms - int(rng.uniform(0.0, 0.9) * to_spend)) & 0xFFFFFFFF)
            oracle.write(car + 0x3CC, '<f', f32(cruise))
            out.write(f"car {vehicle['modelId']} {seed} " + hexes(oracle.read(colmodel, '<6f') +
                                                                  oracle.read(car + 0x898, '<f')) + '\n')
            frame = rng.randrange(0, 1 << 20)
            for step in range(args.steps):
                event = rng.random()
                if event < 0.03:
                    oracle.write(car + 0x3CC, '<f', f32(rng.choice([0.0, 0.0, 2.0, cruise * 0.615, cruise])))
                elif event < 0.04:
                    oracle.uc.mem_write(car + 0x3BB, bytes([rng.choice([1, 1, 12])]))
                    oracle.write(car + 0x3BC, '<I', time_ms + rng.choice([200, 600]))
                    waited += 1
                elif event < 0.05:
                    # The road is lost for a while: the stored triangles go and the car is high up.
                    oracle.uc.mem_write(car + 0x51C + 0x24, b'\0')
                    oracle.uc.mem_write(car + 0x548 + 0x24, b'\0')
                    mat, = oracle.read(car + 0x14, '<I')
                    oracle.write(mat + 0x38, '<f', f32(oracle.read(mat + 0x38, '<f')[0] + rng.choice([6.0, 40.0])))
                oracle.write(base.TIME_MS, '<I', time_ms)
                oracle.write(base.FRAME_COUNTER, '<I', frame)
                time_step = f32(rng.choice([1.0, 1.6666666, 1.6666666, 2.5]))
                oracle.write(base.TIME_STEP, '<f', time_step)
                rand_seed = oracle.seed
                before = oracle.state(car)
                oracle.call(UPDATE_CAR_ON_RAILS, car)
                after = oracle.state(car)
                calls += 1
                stepped += before.split()[15:24] != after.split()[15:24]
                out.write(f'call {time_ms} {frame} {bits(time_step):08x} {rand_seed} ; {before} = {after}\n')
                if oracle.read(car + 0x36, '<B')[0] >> 3 != 2:
                    left += 1
                    break
                time_ms += int(time_step * 20)
                frame += 1
            cases += 1
    identity = {'executable_sha256': base.EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'cases': cases, 'calls': calls,
                'calls_that_changed_the_nodes': stepped, 'cars_that_left_the_rails': left, 'waits': waited,
                'vehicles': VEHICLES,
                'inputs_sha256': {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in inputs[:4]},
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original CPathFind::LoadPathFindData, '
                          'CCarCtrl::JoinCarWithRoadSystem, CAutoPilot::ModifySpeed and CCarCtrl::UpdateCarOnRails with '
                          'every routine they reach; rand replaced by the CRT sequence; no other vehicles or peds'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{cases} cases, {calls} calls, {stepped} that changed the nodes, {left} cars that left the rails, {waited} waits')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--cases', type=int, default=150)
    parser.add_argument('--steps', type=int, default=80)
    parser.add_argument('--radius', type=float, default=70.0)
    parser.add_argument('--max-entities', type=int, default=300)
    prepare(parser.parse_args())
