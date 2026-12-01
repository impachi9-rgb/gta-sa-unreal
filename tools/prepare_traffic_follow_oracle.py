"""Run the 1.0 US CCarCtrl::SteerAICarWithPhysicsFollowPath (0x434900) in Unicorn on the player's own roads.

The original CPathFind loads every nodes*.dat of content/paths (CPathFind::LoadPathFindData through
its own stream reads). A real CAutomobile from content/vehicles is put near a car node with a
random offset, heading and speed, the original CCarCtrl::JoinCarWithRoadSystem (0x42F5A0) gives
it its CAutoPilot, and the original path follower runs with every routine it reaches: the lane
points of the two links, the step to the next node (CCarCtrl::PickNextNodeAccordingStrategy with
rand replaced by the CRT sequence from a recorded seed), the steering angle, the speed for the
bend, the traffic (none is in the world) and the lights, the pedals. Some cases run several calls
in a row with the car moved by the harness along its heading, so that it steps from node to node.
The fixture records the car, its CAutoPilot before and after and the controls. Only generated
fixture data is written.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import struct

import prepare_car_car_oracle as cc
import prepare_ped_physics_oracle as base
import prepare_ped_vehicles_oracle as pv
import prepare_vehicle_oracle as vehicle_oracle
from prepare_ped_physics_oracle import bits, f32
from prepare_ped_vehicles_oracle import hexes
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP

VEHICLES = ['greenwoo', 'admiral', 'sultan', 'patriot', 'mule', 'benson']
AREAS = [13, 14, 15, 21, 22, 23]
PATHS = 0x96F050
PATHS_INIT = 0x44D080
LOAD_PATH_DATA = 0x4529F0
STREAM_READ = 0x7EC9D0
RAND = 0x821B1E
JOIN_CAR_WITH_ROAD_SYSTEM = 0x42F5A0
FOLLOW_PATH = 0x434900


class FollowOracle(cc.CarCarOracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.seed = 1
        self.rand_calls = 0
        self.stream = b''
        self.stream_at = 0

    def install_path_hooks(self):
        # An obfuscated stub in CPathFind's code: a balanced push/pop of ss.
        self.uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, _: uc.reg_write(UC_X86_REG_EIP, a + 2), begin=0xCB73F2,
                         end=0xCB73F2)

        def read(uc, address, size, _):
            sp = uc.reg_read(UC_X86_REG_ESP)
            _stream, target, count = struct.unpack('<3I', uc.mem_read(sp + 4, 12))
            if self.stream_at + count > len(self.stream):
                raise ValueError('truncated nodes stream')
            uc.mem_write(target, self.stream[self.stream_at:self.stream_at + count])
            self.stream_at += count
            ret, = struct.unpack('<I', uc.mem_read(sp, 4))
            uc.reg_write(UC_X86_REG_EAX, count)
            uc.reg_write(UC_X86_REG_ESP, sp + 4)
            uc.reg_write(UC_X86_REG_EIP, ret)
        self.uc.hook_add(UC_HOOK_CODE, read, begin=STREAM_READ, end=STREAM_READ)

        def rand(uc, address, size, _):
            # After the base class's stub has returned 0 from rand: the CRT sequence instead.
            self.seed = (self.seed * 214013 + 2531011) & 0xFFFFFFFF
            self.rand_calls += 1
            uc.reg_write(UC_X86_REG_EAX, (self.seed >> 16) & 0x7FFF)
        self.uc.hook_add(UC_HOOK_CODE, rand, begin=RAND, end=RAND)

    def load_paths(self, content):
        self.call(PATHS_INIT, ecx=PATHS)
        for area in range(64):
            self.stream = (content / 'paths' / f'nodes{area}.dat').read_bytes()
            self.stream_at = 0
            self.call(LOAD_PATH_DATA, 1, area, ecx=PATHS)

    def pilot(self, car):
        r = self.read
        nodes = r(car + 0x390, '<6H')
        return ' '.join(map(str, nodes + r(car + 0x3A4, '<3H') + r(car + 0x3B4, '<5b') + r(car + 0x3B9, '<3B') +
                                 r(car + 0x3BC, '<I') + r(car + 0x3AC, '<2I') + r(car + 0x3D0, '<B') +
                                 r(car + 0x3DB, '<B') + r(car + 0x3E0, '<B'))) + ' ' + hexes(r(car + 0x3D4, '<f'))


def prepare(args):
    points = vehicle_oracle.vehicle_nodes(args.content, AREAS)
    vehicles = {name: pv.vehicle_glb.load_vehicle(args.content / 'vehicles' / f'{name}.glb') for name in VEHICLES}
    oracle = FollowOracle(args.exe)
    oracle.run_static_initialisers(args.exe)
    oracle.load_surfaces(args.content / 'data')
    oracle.load_handling(args.content / 'data')
    oracle.install_physics_hooks()
    oracle.install_path_hooks()
    oracle.load_paths(args.content)
    rng = random.Random(0x464F4C4C)
    outputs = oracle.alloc(bytes(16))
    cases = calls = stepped = braking = joined = 0
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        mark = oracle.top
        for case in range(args.cases):
            oracle.top = mark
            oracle.clear_scene()
            name = VEHICLES[case % len(VEHICLES)]
            vehicle = vehicles[name]
            x, y, z, heading = rng.choice(points)
            heading = heading + rng.choice([0.0, 0.0, math.pi]) + rng.uniform(-0.6, 0.6)
            side, along = rng.uniform(-6.0, 6.0), rng.uniform(-8.0, 8.0)
            x += -math.sin(heading) * along + math.cos(heading) * side
            y += math.cos(heading) * along + math.sin(heading) * side
            car = oracle.create_car(vehicle, oracle.handling_index(vehicle['handling']), (f32(x), f32(y), f32(z + 1.0)),
                                    f32(heading))
            oracle.uc.mem_write(car + 0x36, bytes([2 | 3 << 3]))     # a vehicle, STATUS_PHYSICS
            mat, = oracle.read(car + 0x14, '<I')
            info, = oracle.read(base.MODEL_INFO_PTRS + 4 * vehicle['modelId'], '<I')
            colmodel, = oracle.read(info + 0x14, '<I')
            oracle.seed = rng.getrandbits(32)
            oracle.call(JOIN_CAR_WITH_ROAD_SYSTEM, car)
            if oracle.read(car + 0x3A4, '<H')[0] == 0xFFFF or oracle.read(car + 0x3A6, '<H')[0] == 0xFFFF:
                continue
            joined += 1
            cruise = rng.randrange(8, 28)
            oracle.uc.mem_write(car + 0x3D0, bytes([cruise]))
            oracle.write(car + 0x3D4, '<f', 1.0)
            oracle.uc.mem_write(car + 0x3B9, bytes([rng.choice([0, 0, 0, 1, 4])]))
            oracle.uc.mem_write(car + 0x3BA, bytes([1]))               # MISSION_CRUISE
            oracle.uc.mem_write(car + 0x3BB, bytes([0]))
            time_ms = rng.randrange(20000, 1 << 30)
            speed = rng.uniform(0.0, 1.2) * cruise / 60.0
            steps = rng.choice([1, 1, 1, 40])
            out.write(f"car {vehicle['modelId']} {steps} " + hexes(oracle.read(colmodel, '<6f')) + '\n')
            for step in range(steps):
                forward = oracle.read(mat + 0x10, '<3f')
                oracle.write(car + 0x44, '<3f', f32(forward[0] * speed), f32(forward[1] * speed), 0.0)
                oracle.write(base.TIME_MS, '<I', time_ms)
                seed = oracle.seed
                before = oracle.pilot(car)
                state = hexes(forward + oracle.read(mat + 0x30, '<3f') + oracle.read(car + 0x44, '<3f'))
                oracle.write(outputs, '<4I', 0, 0, 0, 0)
                oracle.call(FOLLOW_PATH, car, outputs, outputs + 4, outputs + 8, outputs + 12)
                steer, gas, brake = oracle.read(outputs, '<3f')
                handbrake, = oracle.read(outputs + 12, '<B')
                after = oracle.pilot(car)
                calls += 1
                stepped += before.split()[:9] != after.split()[:9]
                braking += brake > 0.0
                out.write(f'call {time_ms} {seed} {state} ; {before} = {hexes((steer, gas, brake))} {handbrake} ; '
                          f'{after}\n')
                # The harness's car: turns by the steering angle and moves along its heading.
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
                'calls_that_changed_the_nodes': stepped, 'calls_that_brake': braking, 'vehicles': VEHICLES,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original CPathFind::LoadPathFindData, '
                          'CCarCtrl::JoinCarWithRoadSystem and SteerAICarWithPhysicsFollowPath with every routine '
                          'they reach; rand replaced by the CRT sequence; no other vehicles or peds'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{cases} cases, {calls} calls, {stepped} that changed the nodes, {braking} that brake')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--cases', type=int, default=600)
    prepare(parser.parse_args())
