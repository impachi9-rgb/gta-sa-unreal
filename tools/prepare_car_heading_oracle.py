"""Run the 1.0 US CCarCtrl::SteerAICarWithPhysicsHeadingForTarget (0x433280) in Unicorn.

A real CAutomobile from content/vehicles is created with a random matrix (some cars upright with
a forward vector straight up, whose flattened heading has no length), a random move speed, cruise
speed and driving style, and the original function steers it at a random target point (some
exactly at the car, some straight ahead or behind). FindAngleToWeaveThroughTraffic runs for
styles 2, 5 and 6 with an empty world. Some cases mark the car as a BMX (vehicle type 10 at
+0x594) with a random CBmx::m_fControlPedaling (+0x818), which the function may set. The fixture
records the inputs, the four controls and the pedalling after the call. Only generated fixture
data is written.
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
from prepare_ped_physics_oracle import bits, f32
from prepare_ped_vehicles_oracle import hexes
from unicorn import __version__ as UNICORN_VERSION

VEHICLES = ['greenwoo', 'admiral', 'sultan', 'patriot', 'mule', 'benson']
HEADING_FOR_TARGET = 0x433280


def prepare(args):
    vehicles = {name: pv.vehicle_glb.load_vehicle(args.content / 'vehicles' / f'{name}.glb') for name in VEHICLES}
    oracle = cc.CarCarOracle(args.exe)
    oracle.run_static_initialisers(args.exe)
    oracle.load_surfaces(args.content / 'data')
    oracle.load_handling(args.content / 'data')
    oracle.install_physics_hooks()
    rng = random.Random(0x48454144)
    outputs = oracle.alloc(bytes(16))
    handbrakes = brakes = bmx_set = 0
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        mark = oracle.top
        for case in range(args.cases):
            oracle.top = mark
            oracle.clear_scene()
            vehicle = vehicles[VEHICLES[case % len(VEHICLES)]]
            x, y, z = rng.uniform(-2500, 2500), rng.uniform(-2500, 2500), rng.uniform(0, 60)
            heading = rng.uniform(-math.pi, math.pi)
            car = oracle.create_car(vehicle, oracle.handling_index(vehicle['handling']), (f32(x), f32(y), f32(z)),
                                    f32(heading))
            oracle.uc.mem_write(car + 0x36, bytes([2 | 3 << 3]))     # a vehicle, STATUS_PHYSICS
            mat, = oracle.read(car + 0x14, '<I')
            kind = rng.random()
            if kind < 0.05:
                # Upright: forward straight up, right and up in the plane.
                c, s = f32(math.cos(heading)), f32(math.sin(heading))
                oracle.write(mat, '<12f', c, s, 0, 0, 0, 0, 1, 0, -s, c, 0, 0)
            elif kind < 0.4:
                # Tilted: a pitch and a roll.
                pitch, roll = rng.uniform(-0.8, 0.8), rng.uniform(-0.8, 0.8)
                cp, sp, cr, sr = math.cos(pitch), math.sin(pitch), math.cos(roll), math.sin(roll)
                ch, sh = math.cos(heading), math.sin(heading)
                forward = (-sh * cp, ch * cp, sp)
                right = (ch * cr + sh * sp * sr, sh * cr - ch * sp * sr, cp * sr)
                up = (forward[1] * right[2] - forward[2] * right[1], forward[2] * right[0] - forward[0] * right[2],
                      forward[0] * right[1] - forward[1] * right[0])
                oracle.write(mat, '<12f', *map(f32, right), 0, *map(f32, forward), 0, *map(f32, up), 0)
            forward = oracle.read(mat + 0x10, '<3f')
            position = oracle.read(mat + 0x30, '<3f')
            cruise = rng.choice([0, 1, 5, 8, 10, 12, 15, 20, 25, 30, 40, 60, 100, 255, rng.randrange(256)])
            style = rng.randrange(7)
            speed = rng.choice([0.0, rng.uniform(0.0, 0.3), rng.uniform(0.0, 1.5), 0.3, 25.0 / 60.0,
                                rng.uniform(23.0, 27.0) / 60.0])
            direction = rng.uniform(-math.pi, math.pi)
            move = (f32(math.cos(direction) * speed), f32(math.sin(direction) * speed), f32(rng.uniform(-0.05, 0.05)))
            oracle.write(car + 0x44, '<3f', *move)
            where = rng.random()
            if where < 0.03:
                tx, ty = position[0], position[1]
            elif where < 0.1:
                ahead = rng.choice([-1.0, 1.0]) * rng.uniform(1.0, 50.0)
                tx, ty = f32(position[0] + forward[0] * ahead), f32(position[1] + forward[1] * ahead)
            else:
                distance = rng.choice([rng.uniform(0.0, 5.0), rng.uniform(0.0, 80.0), rng.uniform(0.0, 600.0)])
                angle = rng.uniform(-math.pi, math.pi)
                tx, ty = f32(position[0] + math.cos(angle) * distance), f32(position[1] + math.sin(angle) * distance)
            bmx = rng.random() < 0.3
            pedalling = 0.0
            if bmx:
                pedalling = rng.choice([0.0, -0.0, 4.9, 10.0, -1.0, rng.uniform(-1.0, 1.0)])
                oracle.write(car + 0x594, '<I', 10)
                oracle.write(car + 0x818, '<f', f32(pedalling))
            oracle.uc.mem_write(car + 0x3B9, bytes([style]))
            oracle.uc.mem_write(car + 0x3D0, bytes([cruise]))
            oracle.write(outputs, '<4I', 0xDEADBEEF, 0xDEADBEEF, 0xDEADBEEF, 0xEE)
            oracle.call(HEADING_FOR_TARGET, car, 0, bits(f32(tx)), bits(f32(ty)), outputs, outputs + 4, outputs + 8,
                        outputs + 12)
            steer, gas, brake = oracle.read(outputs, '<3f')
            handbrake, = oracle.read(outputs + 12, '<B')
            after, = oracle.read(car + 0x818, '<f')
            handbrakes += handbrake != 0
            brakes += brake > 0.0
            bmx_set += bmx and after != f32(pedalling)
            out.write(f'call {style} {cruise} {int(bmx)} ' + hexes((pedalling,) + forward + position + move +
                                                                  (f32(tx), f32(ty))) +
                      ' ; ' + hexes((steer, gas, brake)) + f' {handbrake} ' + hexes((after if bmx else 0.0,)) + '\n')
    identity = {'executable_sha256': base.EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'cases': args.cases,
                'cases_with_handbrake': handbrakes, 'cases_that_brake': brakes, 'bmx_pedalling_set': bmx_set,
                'vehicles': VEHICLES, 'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original CCarCtrl::SteerAICarWithPhysicsHeadingForTarget with '
                          'every routine it reaches (FindAngleToWeaveThroughTraffic in an empty world)'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{args.cases} cases, {handbrakes} with the handbrake, {brakes} that brake, {bmx_set} BMX pedalling set')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--cases', type=int, default=6000)
    prepare(parser.parse_args())
