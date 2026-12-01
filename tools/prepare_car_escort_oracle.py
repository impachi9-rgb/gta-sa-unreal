"""Run the 1.0 US CCarCtrl::SteerAICarWithPhysics_OnlyMission (0x436A90) for the escort missions.

Two real CAutomobiles from content/vehicles: the escort and its target (CAutoPilot::m_TargetEntity),
at random places within 60 m of each other with random matrices (some tilted) and speeds. The
escort's mission is ESCORT_LEFT / RIGHT / REAR / FRONT (29..32), so the original dispatch works out
the offset from the two collision models and calls SteerAICarTowardsPointInEscort (0x4336D0),
which runs FindAngleToWeaveThroughTraffic in an empty world; some cases instead take a mission that
heads straight for the destination (9, 13) or stops (0, 10, 11). The fixture records both cars,
the mission and the four controls. Only generated fixture data is written.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random

import prepare_car_car_oracle as cc
import prepare_ped_physics_oracle as base
import prepare_ped_vehicles_oracle as pv
from prepare_ped_physics_oracle import f32
from prepare_ped_vehicles_oracle import hexes
from unicorn import __version__ as UNICORN_VERSION

VEHICLES = ['greenwoo', 'admiral', 'sultan', 'patriot', 'mule', 'voodoo']
ONLY_MISSION = 0x436A90


def tilt(oracle, mat, rng, heading):
    pitch, roll = rng.uniform(-0.3, 0.3), rng.uniform(-0.3, 0.3)
    cp, sp, cr, sr = math.cos(pitch), math.sin(pitch), math.cos(roll), math.sin(roll)
    ch, sh = math.cos(heading), math.sin(heading)
    forward = (-sh * cp, ch * cp, sp)
    right = (ch * cr + sh * sp * sr, sh * cr - ch * sp * sr, cp * sr)
    up = (forward[1] * right[2] - forward[2] * right[1], forward[2] * right[0] - forward[0] * right[2],
          forward[0] * right[1] - forward[1] * right[0])
    oracle.write(mat, '<12f', *map(f32, right), 0, *map(f32, forward), 0, *map(f32, up), 0)


def prepare(args):
    names = [n for n in VEHICLES if (args.content / 'vehicles' / f'{n}.glb').exists()]
    vehicles = {name: pv.vehicle_glb.load_vehicle(args.content / 'vehicles' / f'{name}.glb') for name in names}
    oracle = cc.CarCarOracle(args.exe)
    oracle.run_static_initialisers(args.exe)
    oracle.load_surfaces(args.content / 'data')
    oracle.load_handling(args.content / 'data')
    oracle.install_physics_hooks()
    rng = random.Random(0x45534352)
    outputs = oracle.alloc(bytes(16))
    counts = {}
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        mark = oracle.top
        for case in range(args.cases):
            oracle.top = mark
            oracle.clear_scene()
            cars = []
            for role in range(2):
                vehicle = vehicles[rng.choice(names)]
                x, y, z = rng.uniform(-2000, 2000), rng.uniform(-2000, 2000), rng.uniform(0, 40)
                if role == 1:
                    distance, angle = rng.choice([rng.uniform(0, 20), rng.uniform(0, 60)]), rng.uniform(-math.pi, math.pi)
                    x, y, z = cars[0][3][0] + math.cos(angle) * distance, cars[0][3][1] + math.sin(angle) * distance, cars[0][3][2]
                heading = rng.uniform(-math.pi, math.pi)
                car = oracle.create_car(vehicle, oracle.handling_index(vehicle['handling']), (f32(x), f32(y), f32(z)),
                                        f32(heading))
                oracle.uc.mem_write(car + 0x36, bytes([2 | 3 << 3]))
                mat, = oracle.read(car + 0x14, '<I')
                if rng.random() < 0.3:
                    tilt(oracle, mat, rng, heading)
                speed, direction = rng.choice([0.0, rng.uniform(0, 0.4), rng.uniform(0, 1.0)]), rng.uniform(-math.pi, math.pi)
                oracle.write(car + 0x44, '<3f', f32(math.cos(direction) * speed), f32(math.sin(direction) * speed),
                             f32(rng.uniform(-0.02, 0.02)))
                info, = oracle.read(base.MODEL_INFO_PTRS + 4 * vehicle['modelId'], '<I')
                colmodel, = oracle.read(info + 0x14, '<I')
                cars.append((car, mat, colmodel, (f32(x), f32(y), f32(z))))
            car, mat, colmodel, _ = cars[0]
            target, tmat, tcolmodel, _ = cars[1]
            mission = rng.choice([29, 29, 30, 31, 32, 29, 9, 13, 0, 10, 11])
            counts[mission] = counts.get(mission, 0) + 1
            destination = (f32(rng.uniform(-2000, 2000)), f32(rng.uniform(-2000, 2000)), 0.0)
            oracle.write(car + 0x3EC, '<3f', *destination)
            oracle.uc.mem_write(car + 0x3BA, bytes([mission]))
            oracle.uc.mem_write(car + 0x3B9, bytes([rng.randrange(7)]))
            oracle.uc.mem_write(car + 0x3D0, bytes([rng.choice([5, 10, 15, 20, 30, 60])]))
            oracle.write(car + 0x41C, '<I', target)
            oracle.write(outputs, '<4I', 0xDEADBEEF, 0xDEADBEEF, 0xDEADBEEF, 0xEE)
            oracle.call(ONLY_MISSION, car, outputs, outputs + 4, outputs + 8, outputs + 12)
            steer, gas, brake = oracle.read(outputs, '<3f')
            handbrake, = oracle.read(outputs + 12, '<B')
            style, = oracle.read(car + 0x3B9, '<B')
            cruise, = oracle.read(car + 0x3D0, '<B')
            out.write(f'call {mission} {style} {cruise} ' +
                      hexes(oracle.read(colmodel + 0xC, '<3f') + oracle.read(mat, '<3f') + oracle.read(mat + 0x10, '<3f') +
                            oracle.read(mat + 0x30, '<3f') + oracle.read(car + 0x44, '<3f') + destination) + ' | ' +
                      hexes(oracle.read(tcolmodel + 0xC, '<3f') + oracle.read(tmat, '<3f') + oracle.read(tmat + 0x10, '<3f') +
                            oracle.read(tmat + 0x20, '<3f') + oracle.read(tmat + 0x30, '<3f') + oracle.read(target + 0x44, '<3f')) +
                      ' ; ' + hexes((steer, gas, brake)) + f' {handbrake}\n')
    identity = {'executable_sha256': base.EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'cases': args.cases,
                'missions': {str(k): v for k, v in sorted(counts.items())}, 'vehicles': names,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original CCarCtrl::SteerAICarWithPhysics_OnlyMission with every '
                          'routine it reaches (SteerAICarTowardsPointInEscort, SteerAICarWithPhysicsHeadingForTarget, '
                          'FindAngleToWeaveThroughTraffic in an empty world)'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{args.cases} cases: {counts}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--cases', type=int, default=6000)
    prepare(parser.parse_args())
