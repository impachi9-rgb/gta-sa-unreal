"""Run the 1.0 US CCarCtrl::SteerAICarWithPhysicsFollowPath (0x434900) for the missions that chase.

As prepare_car_route_oracle.py (the original CPathFind on the player's content/paths, a real
CAutomobile joined to the roads by CCarCtrl::JoinCarWithRoadSystem), but the car's mission is one
that PickNextNodeAccordingStrategy (0x432B10) sends to CCarCtrl::PickNextNodeToChaseCar (0x426EF0):
after the player (2, 4, 43; CWorld::FindPlayerCoors answers a point the harness moves) or after
CAutoPilot::m_TargetEntity (15, 17, 52, 54, 61, 65..68; an entity without a matrix whose position
the harness moves). CWeather::WeatherRegion (0xC81314) is set per case, so that both the 50 m
search of the countryside and desert and the unbounded one run. Each case runs several calls in a
row with the car moved by the harness along its heading; at the end of the chase (the mission
changes) the case stops. The fixture records the car, the target, the region, the CAutoPilot
before and after and the controls. Only generated fixture data is written.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import struct

import prepare_car_route_oracle as route
import prepare_ped_physics_oracle as base
import prepare_ped_vehicles_oracle as pv
import prepare_traffic_follow_oracle as follow
import prepare_vehicle_oracle as vehicle_oracle
from prepare_ped_physics_oracle import f32
from prepare_ped_vehicles_oracle import hexes
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP

VEHICLES = follow.VEHICLES
AREAS = follow.AREAS
FIND_PLAYER_COORS = 0x56E010
FIND_PLAYER_VEHICLE = 0x56E0D0
WEATHER_REGION = 0xC81314
PLAYER_MISSIONS = [2, 4, 43]
TARGET_MISSIONS = [15, 17, 52, 54, 61, 65, 66, 67, 68]


class ChaseOracle(route.RouteOracle):
    player = (0.0, 0.0, 0.0)

    def install_player_hooks(self):
        def coors(uc, address, size, _):
            sp = uc.reg_read(UC_X86_REG_ESP)
            ret, out = struct.unpack('<2I', uc.mem_read(sp, 8))
            uc.mem_write(out, struct.pack('<3f', *self.player))
            uc.reg_write(UC_X86_REG_EAX, out)
            uc.reg_write(UC_X86_REG_ESP, sp + 4)
            uc.reg_write(UC_X86_REG_EIP, ret)
        self.uc.hook_add(UC_HOOK_CODE, coors, begin=FIND_PLAYER_COORS, end=FIND_PLAYER_COORS)

        def vehicle(uc, address, size, _):
            sp = uc.reg_read(UC_X86_REG_ESP)
            ret, = struct.unpack('<I', uc.mem_read(sp, 4))
            uc.reg_write(UC_X86_REG_EAX, 0)
            uc.reg_write(UC_X86_REG_ESP, sp + 4)
            uc.reg_write(UC_X86_REG_EIP, ret)
        self.uc.hook_add(UC_HOOK_CODE, vehicle, begin=FIND_PLAYER_VEHICLE, end=FIND_PLAYER_VEHICLE)


def prepare(args):
    points = vehicle_oracle.vehicle_nodes(args.content, AREAS)
    vehicles = {name: pv.vehicle_glb.load_vehicle(args.content / 'vehicles' / f'{name}.glb') for name in VEHICLES}
    oracle = ChaseOracle(args.exe)
    oracle.run_static_initialisers(args.exe)
    oracle.load_surfaces(args.content / 'data')
    oracle.load_handling(args.content / 'data')
    oracle.install_physics_hooks()
    oracle.install_path_hooks()
    oracle.install_player_hooks()
    oracle.load_paths(args.content)
    rng = random.Random(0x43484153)
    outputs = oracle.alloc(bytes(16))
    cases = calls = stepped = ended = linked = 0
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
            # The target: near a car node at some distance, sometimes off the roads; it drives on.
            kind = rng.random()
            if kind < 0.15:
                tx, ty, tz = x + rng.uniform(-30, 30), y + rng.uniform(-30, 30), z
            elif kind < 0.3:
                # Far from the roads, beyond the 50 m search of the countryside.
                angle, far = rng.uniform(-math.pi, math.pi), rng.uniform(60.0, 300.0)
                tx, ty, tz = x + math.cos(angle) * far, y + math.sin(angle) * far, z + rng.uniform(-5, 30)
            else:
                near = [p for p in points
                        if 10.0 < math.hypot(p[0] - x, p[1] - y) < rng.choice([40.0, 80.0, 150.0, 400.0])]
                tx, ty, tz, _ = rng.choice(near) if near else (x, y, z, 0.0)
                tx, ty = tx + rng.uniform(-5, 5), ty + rng.uniform(-5, 5)
            target_heading = rng.uniform(-math.pi, math.pi)
            target_speed = rng.choice([0.0, 0.1, 0.25])
            mission = rng.choice(PLAYER_MISSIONS + TARGET_MISSIONS + [65, 66, 67, 68])
            region = rng.choice([0, 1, 1, 2, 3, 4])
            oracle.write(WEATHER_REGION, '<h', region)
            entity = oracle.alloc(bytes(0x40))                         # no matrix: the position at +4
            oracle.write(car + 0x41C, '<I', entity if mission in TARGET_MISSIONS else 0)
            oracle.write(car + 0x418, '<h', 0)
            cruise = rng.randrange(8, 28)
            oracle.uc.mem_write(car + 0x3D0, bytes([cruise]))
            oracle.write(car + 0x3D4, '<f', 1.0)
            oracle.uc.mem_write(car + 0x3B9, bytes([rng.choice([0, 1, 2, 4])]))
            oracle.uc.mem_write(car + 0x3BA, bytes([mission]))
            oracle.uc.mem_write(car + 0x3BB, bytes([0]))
            oracle.uc.mem_write(car + 0x3E0, bytes([rng.randrange(1, 9)]))
            oracle.write(car + 0x39C, '<2I', rng.randrange(0, 1 << 30), rng.randrange(0, 3000))  # the curve times
            flags, = oracle.read(car + 0x3DB, '<B')
            if rng.random() < 0.2:
                flags |= rng.choice([0x08, 0x10])                      # fast or slow lane
            oracle.uc.mem_write(car + 0x3DB, bytes([flags]))
            time_ms = rng.randrange(20000, 1 << 30)
            speed = rng.uniform(0.3, 1.0) * cruise / 60.0
            steps = rng.choice([1, 60, 240])
            out.write(f"car {vehicle['modelId']} {steps} {region} " + hexes(oracle.read(colmodel, '<6f')) + '\n')
            for step in range(steps):
                target = (f32(tx), f32(ty), f32(tz))
                oracle.write(entity + 4, '<3f', *target)
                oracle.player = target
                forward = oracle.read(mat + 0x10, '<3f')
                oracle.write(car + 0x44, '<3f', f32(forward[0] * speed), f32(forward[1] * speed), 0.0)
                oracle.write(base.TIME_MS, '<I', time_ms)
                seed = oracle.seed
                before = oracle.pilot(car)
                state = hexes(forward + oracle.read(mat + 0x30, '<3f') + oracle.read(car + 0x44, '<3f') + target)
                oracle.write(outputs, '<4I', 0, 0, 0, 0)
                oracle.call(follow.FOLLOW_PATH, car, outputs, outputs + 4, outputs + 8, outputs + 12)
                steer, gas, brake = oracle.read(outputs, '<3f')
                handbrake, = oracle.read(outputs + 12, '<B')
                after = oracle.pilot(car)
                calls += 1
                changed = before.split()[:9] != after.split()[:9]
                stepped += changed
                mission_after, = oracle.read(car + 0x3BA, '<B')
                ended += mission_after != mission
                out.write(f'call {time_ms} {seed} {mission} {state} ; {before} = {hexes((steer, gas, brake))} '
                          f'{handbrake} ; {after}\n')
                if mission_after != mission:
                    break                                              # heads straight for the target now
                heading_now = math.atan2(-forward[0], forward[1]) + steer * 0.15
                c, s = f32(math.cos(heading_now)), f32(math.sin(heading_now))
                position = oracle.read(mat + 0x30, '<3f')
                speed = max(0.0, min(cruise / 50.0, speed + (gas - brake) * 0.01))
                oracle.uc.mem_write(mat, struct.pack('<16f', c, s, 0, 0, -s, c, 0, 0, 0, 0, 1, 0,
                                                     f32(position[0] - s * speed * 1.6667),
                                                     f32(position[1] + c * speed * 1.6667), position[2], 0))
                tx -= math.sin(target_heading) * target_speed * 1.6667
                ty += math.cos(target_heading) * target_speed * 1.6667
                time_ms += 33
            cases += 1
    identity = {'executable_sha256': base.EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'cases': cases, 'calls': calls,
                'calls_that_changed_the_nodes': stepped, 'chases_ended': ended, 'vehicles': VEHICLES,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original CPathFind::LoadPathFindData, '
                          'CCarCtrl::JoinCarWithRoadSystem and SteerAICarWithPhysicsFollowPath for missions 2, 4, '
                          '15, 17, 43, 52, 54, 61, 65..68 with every routine they reach (PickNextNodeToChaseCar, '
                          'DoPathSearch, StopCarIfNodesAreInvalid, SteerAICarWithPhysicsHeadingForTarget); '
                          'CWorld::FindPlayerCoors answers the harness point, FindPlayerVehicle none; rand replaced '
                          'by the CRT sequence; no other vehicles'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{cases} cases, {calls} calls, {stepped} that changed the nodes, {ended} chases ended')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--cases', type=int, default=400)
    prepare(parser.parse_args())
