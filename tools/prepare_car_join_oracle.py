"""Run how the 1.0 US joins a mission car to the road system, in Unicorn on the player's car nodes.

The original CPathFind loads every nodes*.dat of content/paths. A real CAutomobile from
content/vehicles is put at a random place near a car node (some far from any, some upright) with
a random CAutoPilot (mission, destination, flags), and one of the original routines runs:
CCarCtrl::JoinCarWithRoadSystem (0x42F5A0), CCarCtrl::JoinCarWithRoadSystemGotoCoors (0x42F870,
through its protection stub), CCarAI::GetCarToGoToCoors (0x41CE30) or GetCarToGoToCoorsAccurate
(0x41D0E0) towards a random point. rand is the CRT sequence from a recorded seed. The fixture
records the car, the routine, its arguments, the return value of the joins and the CAutoPilot
before and after (nodes, links, directions, lanes, mission, style, route of 8 nodes, its count and
the destination). Only generated fixture data is written.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random

import prepare_ped_physics_oracle as base
import prepare_ped_vehicles_oracle as pv
import prepare_traffic_follow_oracle as follow
import prepare_vehicle_oracle as vehicle_oracle
from prepare_ped_physics_oracle import bits, f32
from prepare_ped_vehicles_oracle import hexes
from unicorn import __version__ as UNICORN_VERSION

VEHICLES = follow.VEHICLES
AREAS = follow.AREAS
JOIN = 0x42F5A0
JOIN_GOTO = 0x42F870
GOTO = 0x41CE30
GOTO_ACCURATE = 0x41D0E0
ROUTINES = {'join': JOIN, 'joingoto': JOIN_GOTO, 'goto': GOTO, 'accurate': GOTO_ACCURATE}


class JoinOracle(follow.FollowOracle):
    def pilot(self, car):
        r = self.read
        return (super().pilot(car) + ' ' + ' '.join(map(str, r(car + 0x3F8, '<16H') + r(car + 0x418, '<h'))) + ' ' +
                hexes(r(car + 0x3EC, '<3f')))


def prepare(args):
    points = vehicle_oracle.vehicle_nodes(args.content, AREAS)
    vehicles = {name: pv.vehicle_glb.load_vehicle(args.content / 'vehicles' / f'{name}.glb') for name in VEHICLES}
    oracle = JoinOracle(args.exe)
    oracle.run_static_initialisers(args.exe)
    oracle.load_surfaces(args.content / 'data')
    oracle.load_handling(args.content / 'data')
    oracle.install_physics_hooks()
    oracle.install_path_hooks()
    oracle.load_paths(args.content)
    rng = random.Random(0x4A4F494E)
    point = oracle.alloc(bytes(12))
    counts = {}
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        mark = oracle.top
        for case in range(args.cases):
            oracle.top = mark
            oracle.clear_scene()
            vehicle = vehicles[VEHICLES[case % len(VEHICLES)]]
            x, y, z, heading = rng.choice(points)
            spread = rng.choice([3.0, 12.0, 40.0])
            x, y = x + rng.uniform(-spread, spread), y + rng.uniform(-spread, spread)
            heading = heading + rng.choice([0.0, math.pi, rng.uniform(-math.pi, math.pi)])
            car = oracle.create_car(vehicle, oracle.handling_index(vehicle['handling']), (f32(x), f32(y), f32(z + 1.0)),
                                    f32(heading))
            oracle.uc.mem_write(car + 0x36, bytes([2 | 3 << 3]))
            mat, = oracle.read(car + 0x14, '<I')
            if rng.random() < 0.03:
                oracle.write(mat + 0x10, '<3f', 0.0, 0.0, 1.0)            # forward straight up
            info, = oracle.read(base.MODEL_INFO_PTRS + 4 * vehicle['modelId'], '<I')
            colmodel, = oracle.read(info + 0x14, '<I')
            routine = rng.choice(['join', 'joingoto', 'joingoto', 'goto', 'goto', 'accurate'])
            counts[routine] = counts.get(routine, 0) + 1
            # A CAutoPilot as a previous task may leave it.
            oracle.seed = rng.getrandbits(32)
            if rng.random() < 0.5:
                oracle.call(follow.JOIN_CAR_WITH_ROAD_SYSTEM, car)
            mission = rng.choice([0, 0, 1, 8, 9, 12, 13, 45])
            oracle.uc.mem_write(car + 0x3BA, bytes([mission]))
            oracle.uc.mem_write(car + 0x3B9, bytes([rng.randrange(7)]))
            oracle.uc.mem_write(car + 0x3BB, bytes([rng.choice([0, 0, 1, 3])]))
            oracle.uc.mem_write(car + 0x3D0, bytes([rng.choice([0, 10, 25])]))
            flags = rng.choice([0, 0, 0x40, 0x08, 0x10])
            oracle.uc.mem_write(car + 0x3DB, bytes([flags]))
            near, far = rng.choice(points), rng.choice(points)
            target = rng.choice([(near[0] + rng.uniform(-60, 60), near[1] + rng.uniform(-60, 60), near[2]),
                                 (far[0], far[1], far[2]), (x + rng.uniform(-4, 4), y + rng.uniform(-4, 4), z)])
            target = tuple(f32(v) for v in target)
            old = rng.choice([target, (f32(target[0] + rng.uniform(-6, 6)), f32(target[1] + rng.uniform(-6, 6)), target[2]),
                              (f32(near[0]), f32(near[1]), f32(near[2]))])
            oracle.write(car + 0x3EC, '<3f', *old)
            oracle.write(point, '<3f', *target)
            style = rng.randrange(7)
            cruise_flag = rng.choice([0, 1])
            time_ms = rng.randrange(20000, 1 << 30)
            oracle.write(base.TIME_MS, '<I', time_ms)
            seed = rng.getrandbits(32)
            oracle.seed = seed
            before = oracle.pilot(car)
            state = hexes(oracle.read(mat + 0x10, '<3f') + oracle.read(mat + 0x30, '<3f'))
            if routine == 'join':
                result = oracle.call(JOIN, car)
            elif routine == 'joingoto':
                result = oracle.call(JOIN_GOTO, car, point, 0, 0)
            else:
                result = oracle.call(ROUTINES[routine], car, point, style, cruise_flag)
            after = oracle.pilot(car)
            out.write(f"call {routine} {vehicle['modelId']} {time_ms} {seed} {style} {cruise_flag} {result & 0xFF} {state} "
                      f"{hexes(target)} ; {before} ; {after}\n")
    identity = {'executable_sha256': base.EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'cases': args.cases,
                'routines': counts, 'vehicles': VEHICLES,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original CPathFind::LoadPathFindData, CCarCtrl::JoinCarWithRoadSystem, '
                          'JoinCarWithRoadSystemGotoCoors and CCarAI::GetCarToGoToCoors(Accurate) with every routine '
                          'they reach; rand replaced by the CRT sequence'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{args.cases} cases: {counts}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--cases', type=int, default=3000)
    prepare(parser.parse_args())
