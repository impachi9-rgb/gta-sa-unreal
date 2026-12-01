"""Run the 1.0 US CCarCtrl::SlowCarDownForOtherCar (0x42D0E0) in Unicorn on two real CAutomobiles.

The cars are automobiles from content/vehicles (their compiled collision gives the bounding boxes
the routine reads through the model info), placed on a plane at random distances, headings and
speeds around each other: one ahead of the other, crossing its path, coming towards it or beside
it. The original routine runs with everything it reaches: the normalised directions, the relative
speed against the cruise speed, CCarCtrl::TestCollisionBetween2MovingRects_OnlyFrontBumper
(0x425F70) and TestCollisionBetween2MovingRects (0x425B30), the speed limit by the time to the
collision and the rule for two cars that have stood nose to nose for 15 s. Bug 8 adds script cars:
one coming down the car's own lane the wrong way and one passing fast in the oncoming lane, and the
statuses of both cars (the car on rails, STATUS_SIMPLE, which the rule puts under real physics at
0x42D4C1; the other under physics, on rails, played back from a recording or the player's). The
fixture records the inputs, the speed limit it leaves, the driving style and temporary action time
of the car, its status before and after and its CAutoPilot +0x3B0 after.
Only generated fixture data is written.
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
from prepare_ped_physics_oracle import bits, f32
from prepare_ped_vehicles_oracle import hexes
from unicorn import __version__ as UNICORN_VERSION

VEHICLES = ['greenwoo', 'admiral', 'sultan', 'patriot', 'mule', 'benson']
SLOW_CAR_DOWN_FOR_OTHER_CAR = 0x42D0E0
SWITCH_TO_REAL_PHYSICS = 0x423FC0
KINDS = ['ahead', 'ahead', 'crossing', 'oncoming', 'beside', 'ahead', 'crossing', 'jam', 'wrong_way', 'oncoming_lane',
         'jam']
# m_nStatus: 0 STATUS_PLAYER, 1 STATUS_PLAYER_PLAYBACKFROMBUFFER, 2 STATUS_SIMPLE, 3 STATUS_PHYSICS.
CAR_STATUSES = [3, 3, 2]
OTHER_STATUSES = [3, 3, 2, 1, 0]


def place(oracle, car, x, y, z, heading, speed, sideways):
    mat, = oracle.read(car + 0x14, '<I')
    c, s = f32(math.cos(heading)), f32(math.sin(heading))
    oracle.uc.mem_write(mat, struct.pack('<16f', c, s, 0, 0, -s, c, 0, 0, 0, 0, 1, 0, f32(x), f32(y), f32(z), 0))
    oracle.write(car + 0x44, '<3f', f32(-s * speed + c * sideways), f32(c * speed + s * sideways), 0.0)


def describe(oracle, car):
    mat, = oracle.read(car + 0x14, '<I')
    info, = oracle.read(base.MODEL_INFO_PTRS + 4 * oracle.read(car + 0x22, '<h')[0], '<I')
    colmodel, = oracle.read(info + 0x14, '<I')
    return (hexes(oracle.read(mat + 0x10, '<3f') + oracle.read(mat + 0x30, '<3f') + oracle.read(car + 0x44, '<3f') +
                  oracle.read(colmodel, '<6f')) + f" {oracle.read(car + 0x3B0, '<I')[0]}")


def prepare(args):
    vehicles = {name: pv.vehicle_glb.load_vehicle(args.content / 'vehicles' / f'{name}.glb') for name in VEHICLES}
    oracle = cc.CarCarOracle(args.exe)
    oracle.run_static_initialisers(args.exe)
    oracle.load_surfaces(args.content / 'data')
    oracle.load_handling(args.content / 'data')
    # The physics oracles only record CCarCtrl::SwitchVehicleToRealPhysics (0x423FC0); here the
    # original runs (its body at 0x1569420: STATUS_PHYSICS, no temporary action, the times).
    add_hook = oracle.uc.hook_add
    oracle.uc.hook_add = lambda kind, callback, *rest, begin=1, end=0, **named: (
        None if begin == SWITCH_TO_REAL_PHYSICS else add_hook(kind, callback, *rest, begin=begin, end=end, **named))
    oracle.install_physics_hooks()
    oracle.uc.hook_add = add_hook
    rng = random.Random(0x534C4F57)
    limit = oracle.alloc(bytes(4))
    cases = limited = stopped = avoiding = off_rails = 0
    kinds = {}
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        mark = oracle.top
        for pair in range(args.pairs):
            oracle.top = mark
            oracle.clear_scene()
            names = rng.sample(VEHICLES, 2)
            cars = []
            for name in names:
                vehicle = vehicles[name]
                car = oracle.create_car(vehicle, oracle.handling_index(vehicle['handling']), (0.0, 0.0, 10.0), 0.0)
                oracle.uc.mem_write(car + 0x36, bytes([2 | 3 << 3]))     # a vehicle, STATUS_PHYSICS
                cars.append(car)
            # The car that drives is the first created or the second: the nose-to-nose rule
            # lets the one at the lower address give way.
            for case in range(args.cases):
                first = rng.random() < 0.5
                car, other = (cars[0], cars[1]) if first else (cars[1], cars[0])
                kind = KINDS[case % len(KINDS)]
                kinds[kind] = kinds.get(kind, 0) + 1
                heading = rng.uniform(-math.pi, math.pi)
                forward = (-math.sin(heading), math.cos(heading))
                x, y = rng.uniform(-3000.0, 3000.0), rng.uniform(-3000.0, 3000.0)
                cruise = f32(rng.randrange(8, 28) * rng.choice([1.0, 1.0, 0.75, 1.3]))
                speed = rng.uniform(0.0, 1.1) * cruise / 60.0
                other_speed = rng.choice([0.0, 0.0, rng.uniform(0.0, 0.45)])
                if kind == 'ahead':
                    ahead, side, turn = rng.uniform(4.0, 30.0), rng.uniform(-3.5, 3.5), rng.uniform(-0.4, 0.4)
                elif kind == 'crossing':
                    ahead, side = rng.uniform(4.0, 22.0), rng.uniform(-14.0, 14.0)
                    turn = rng.choice([-1, 1]) * math.pi / 2 + rng.uniform(-0.5, 0.5)
                elif kind == 'oncoming':
                    ahead, side, turn = rng.uniform(5.0, 35.0), rng.uniform(-6.0, 6.0), math.pi + rng.uniform(-0.4, 0.4)
                elif kind == 'beside':
                    ahead, side, turn = rng.uniform(-6.0, 8.0), rng.choice([-1, 1]) * rng.uniform(2.0, 6.0), rng.uniform(-0.3, 0.3)
                elif kind == 'wrong_way':
                    # A script car down this car's lane the wrong way, fast (bug 8).
                    ahead, side, turn = rng.uniform(5.0, 30.0), rng.uniform(-1.5, 1.5), math.pi + rng.uniform(-0.15, 0.15)
                    other_speed = rng.uniform(0.1, 0.5)
                elif kind == 'oncoming_lane':
                    # One passing in the next lane, 5.4 m to the left or right, cutting in a little.
                    ahead, side = rng.uniform(5.0, 30.0), rng.choice([-1, 1]) * rng.uniform(3.6, 7.0)
                    turn, other_speed = math.pi + rng.uniform(-0.25, 0.25), rng.uniform(0.1, 0.5)
                else:
                    # Nose to nose, close and slow.
                    ahead, side, turn = rng.uniform(4.5, 9.0), rng.uniform(-1.0, 1.0), math.pi + rng.uniform(-0.5, 0.5)
                    speed, other_speed = rng.uniform(0.0, 0.02), rng.choice([0.0, 0.01])
                place(oracle, car, x, y, 10.0, heading, speed, rng.choice([0.0, 0.0, rng.uniform(-0.03, 0.03)]))
                place(oracle, other, x + forward[0] * ahead + forward[1] * side, y + forward[1] * ahead - forward[0] * side,
                      10.0 + rng.choice([0.0, 0.0, 0.4]), heading + turn, other_speed,
                      rng.choice([0.0, 0.0, rng.uniform(-0.03, 0.03)]))
                car_status, other_status = rng.choice(CAR_STATUSES), rng.choice(OTHER_STATUSES)
                oracle.uc.mem_write(car + 0x36, bytes([2 | car_status << 3]))
                oracle.uc.mem_write(other + 0x36, bytes([2 | other_status << 3]))
                time_ms = rng.randrange(20000, 1 << 30)
                for vehicle in (car, other):
                    oracle.write(vehicle + 0x3B0, '<I', time_ms - rng.choice([0, 100, 4000, 14000, 16000, 40000]))
                    oracle.uc.mem_write(vehicle + 0x3B9, bytes([0]))
                    oracle.write(vehicle + 0x3BC, '<I', 0)
                oracle.write(base.TIME_MS, '<I', time_ms)
                oracle.write(limit, '<f', cruise)
                before = describe(oracle, car) + ' ; ' + describe(oracle, other)
                oracle.call(SLOW_CAR_DOWN_FOR_OTHER_CAR, other, car, limit, bits(cruise))
                result, = oracle.read(limit, '<f')
                style, = oracle.read(car + 0x3B9, '<B')
                action_time, = oracle.read(car + 0x3BC, '<I')
                status_after = oracle.read(car + 0x36, '<B')[0] >> 3
                moved_after, = oracle.read(car + 0x3B0, '<I')
                off_rails += car_status == 2 and status_after == 3
                cases += 1
                limited += result != cruise
                stopped += result == 0.0
                avoiding += style == 2
                out.write(f'case {bits(cruise):08x} {time_ms} {int(car < other)} ; {before} = {bits(result):08x} {style} '
                          f'{action_time} {car_status} {other_status} {status_after} {moved_after}\n')
    identity = {'executable_sha256': base.EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'cases': cases,
                'cases_with_a_lower_limit': limited, 'cases_stopped': stopped, 'cases_that_start_avoiding': avoiding,
                'cases_off_the_rails': off_rails,
                'kinds': kinds, 'vehicles': VEHICLES,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original CCarCtrl::SlowCarDownForOtherCar with '
                          'TestCollisionBetween2MovingRects and its front bumper variant on two CAutomobiles'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{cases} cases, {limited} with a lower limit, {stopped} stopped, {avoiding} that start avoiding, '
          f'{off_rails} off the rails, kinds {kinds}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--pairs', type=int, default=30)
    parser.add_argument('--cases', type=int, default=400)
    prepare(parser.parse_args())
