"""Run the 1.0 US CCarCtrl::SteerAICarWithPhysicsFollowPath (0x434900) for MISSION_GOTOCOORDINATES.

As prepare_traffic_follow_oracle.py (the original CPathFind on the player's content/paths, a real
CAutomobile joined to the roads by CCarCtrl::JoinCarWithRoadSystem), but the car's mission is
GOTOCOORDINATES (8) or GOTOCOORDINATES_ACCURATE (12) with a destination near another car node, so
that PickNextNodeAccordingStrategy takes PickNextNodeToFollowPath: CPathFind::DoPathSearch fills
the route of 8 nodes, the car steps along it and, at its end, the mission becomes 9 or 13 and the
car heads straight for the destination (SteerAICarWithPhysicsHeadingForTarget). Each case runs
several calls in a row with the car moved by the harness along its heading. The fixture records
the car, its CAutoPilot (with the route, its count and the curve time) before and after and the
controls. Only generated fixture data is written.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import struct

import prepare_ped_physics_oracle as base
import prepare_ped_vehicles_oracle as pv
import prepare_traffic_follow_oracle as follow
import prepare_vehicle_oracle as vehicle_oracle
from prepare_ped_physics_oracle import f32
from prepare_ped_vehicles_oracle import hexes
from unicorn import __version__ as UNICORN_VERSION

VEHICLES = follow.VEHICLES
AREAS = follow.AREAS


class RouteOracle(follow.FollowOracle):
    def pilot(self, car):
        r = self.read
        route = r(car + 0x3F8, '<16H') + r(car + 0x418, '<h') + r(car + 0x39C, '<2I')
        return super().pilot(car) + ' ' + ' '.join(map(str, route))


def prepare(args):
    points = vehicle_oracle.vehicle_nodes(args.content, AREAS)
    vehicles = {name: pv.vehicle_glb.load_vehicle(args.content / 'vehicles' / f'{name}.glb') for name in VEHICLES}
    oracle = RouteOracle(args.exe)
    oracle.run_static_initialisers(args.exe)
    oracle.load_surfaces(args.content / 'data')
    oracle.load_handling(args.content / 'data')
    oracle.install_physics_hooks()
    oracle.install_path_hooks()
    oracle.load_paths(args.content)
    rng = random.Random(0x524F5554)
    outputs = oracle.alloc(bytes(16))
    cases = calls = stepped = ended = searched = 0
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        mark = oracle.top
        for case in range(args.cases):
            oracle.top = mark
            oracle.clear_scene()
            name = VEHICLES[case % len(VEHICLES)]
            vehicle = vehicles[name]
            x, y, z, heading = rng.choice(points)
            heading = heading + rng.choice([0.0, 0.0, math.pi]) + rng.uniform(-0.4, 0.4)
            car = oracle.create_car(vehicle, oracle.handling_index(vehicle['handling']), (f32(x), f32(y), f32(z + 1.0)),
                                    f32(heading))
            oracle.uc.mem_write(car + 0x36, bytes([2 | 3 << 3]))     # a vehicle, STATUS_PHYSICS
            mat, = oracle.read(car + 0x14, '<I')
            info, = oracle.read(base.MODEL_INFO_PTRS + 4 * vehicle['modelId'], '<I')
            colmodel, = oracle.read(info + 0x14, '<I')
            oracle.seed = rng.getrandbits(32)
            oracle.call(follow.JOIN_CAR_WITH_ROAD_SYSTEM, car)
            if oracle.read(car + 0x3A4, '<H')[0] == 0xFFFF or oracle.read(car + 0x3A6, '<H')[0] == 0xFFFF:
                continue
            # The destination: near another car node, mostly within a few hundred metres.
            if rng.random() < 0.1:
                dx, dy, dz = x + rng.uniform(-20, 20), y + rng.uniform(-20, 20), z
            else:
                near = [p for p in points if 30.0 < math.hypot(p[0] - x, p[1] - y) < rng.choice([60.0, 100.0, 200.0, 500.0])]
                dx, dy, dz, _ = rng.choice(near) if near else (x, y, z, 0.0)
                dx, dy = dx + rng.uniform(-6, 6), dy + rng.uniform(-6, 6)
            oracle.write(car + 0x3EC, '<3f', f32(dx), f32(dy), f32(dz))
            oracle.write(car + 0x418, '<h', 0)
            cruise = rng.randrange(8, 28)
            oracle.uc.mem_write(car + 0x3D0, bytes([cruise]))
            oracle.write(car + 0x3D4, '<f', 1.0)
            oracle.uc.mem_write(car + 0x3B9, bytes([rng.choice([0, 1, 2, 4])]))
            mission = rng.choice([8, 8, 12])
            oracle.uc.mem_write(car + 0x3BA, bytes([mission]))
            oracle.uc.mem_write(car + 0x3BB, bytes([0]))
            flags, = oracle.read(car + 0x3DB, '<B')
            if rng.random() < 0.3:
                flags |= 0x40                                          # bCantGoAgainstTraffic
            if rng.random() < 0.15:
                flags |= rng.choice([0x08, 0x10])                      # fast or slow lane
            oracle.uc.mem_write(car + 0x3DB, bytes([flags]))
            time_ms = rng.randrange(20000, 1 << 30)
            speed = rng.uniform(0.3, 1.0) * cruise / 60.0
            steps = rng.choice([1, 120, 240])
            out.write(f"car {vehicle['modelId']} {steps} " + hexes(oracle.read(colmodel, '<6f')) + ' ' +
                      hexes((f32(dx), f32(dy), f32(dz))) + '\n')
            for step in range(steps):
                forward = oracle.read(mat + 0x10, '<3f')
                oracle.write(car + 0x44, '<3f', f32(forward[0] * speed), f32(forward[1] * speed), 0.0)
                oracle.write(base.TIME_MS, '<I', time_ms)
                seed = oracle.seed
                before = oracle.pilot(car)
                state = hexes(forward + oracle.read(mat + 0x30, '<3f') + oracle.read(car + 0x44, '<3f'))
                oracle.write(outputs, '<4I', 0, 0, 0, 0)
                oracle.call(follow.FOLLOW_PATH, car, outputs, outputs + 4, outputs + 8, outputs + 12)
                steer, gas, brake = oracle.read(outputs, '<3f')
                handbrake, = oracle.read(outputs + 12, '<B')
                after = oracle.pilot(car)
                calls += 1
                stepped += before.split()[:9] != after.split()[:9]
                searched += before.split()[-2] == '0' and after.split()[-2] != '0'
                mission_after, = oracle.read(car + 0x3BA, '<B')
                ended += mission_after in (9, 13) and mission_after != mission
                out.write(f'call {time_ms} {seed} {state} ; {before} = {hexes((steer, gas, brake))} {handbrake} ; '
                          f'{after}\n')
                if mission_after != mission:
                    break                                              # the route has ended
                heading_now = math.atan2(-forward[0], forward[1]) + steer * 0.15
                c, s = f32(math.cos(heading_now)), f32(math.sin(heading_now))
                position = oracle.read(mat + 0x30, '<3f')
                speed = max(0.0, min(cruise / 50.0, speed + (gas - brake) * 0.01))
                oracle.uc.mem_write(mat, struct.pack('<16f', c, s, 0, 0, -s, c, 0, 0, 0, 0, 1, 0,
                                                     f32(position[0] - s * speed * 1.6667),
                                                     f32(position[1] + c * speed * 1.6667), position[2], 0))
                time_ms += 33
            cases += 1
    identity = {'executable_sha256': base.EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'cases': cases, 'calls': calls,
                'calls_that_changed_the_nodes': stepped, 'calls_that_searched': searched, 'routes_ended': ended,
                'vehicles': VEHICLES, 'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original CPathFind::LoadPathFindData, '
                          'CCarCtrl::JoinCarWithRoadSystem and SteerAICarWithPhysicsFollowPath for missions 8 and 12 '
                          'with every routine they reach (DoPathSearch, PickNextNodeToFollowPath, '
                          'SteerAICarWithPhysicsHeadingForTarget); rand replaced by the CRT sequence; no other vehicles'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{cases} cases, {calls} calls, {stepped} that changed the nodes, {searched} searches, {ended} routes ended')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--cases', type=int, default=300)
    prepare(parser.parse_args())
