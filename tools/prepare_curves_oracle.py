"""Run the 1.0 US CCurves::CalcCurvePoint (0x43C900) and CalcSpeedScaleFactor (0x43C710) in Unicorn.

Random pairs of lane points with directions as CCarCtrl::UpdateCarOnRails makes them (unit
vectors in the plane, a few with a z or not normalised): bends where the two rays cross, where
they do not, straight and reversed pieces, times inside and outside 0..1. The fixture records
the inputs, the point, the speed and the scale factor. Only generated fixture data is written.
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
from prepare_ped_physics_oracle import bits, f32
from prepare_ped_vehicles_oracle import hexes
from unicorn import __version__ as UNICORN_VERSION

CALC_CURVE_POINT = 0x43C900
CALC_SPEED_SCALE_FACTOR = 0x43C710


def prepare(args):
    oracle = cc.CarCarOracle(args.exe)
    oracle.run_static_initialisers(args.exe)
    rng = random.Random(0x43555256)
    vectors = oracle.alloc(bytes(6 * 12))
    result = oracle.alloc(bytes(4))
    # fstp dword ptr [result]: the float a function left on the x87 stack.
    store = oracle.alloc(b'\xd9\x1d' + struct.pack('<I', result) + b'\x90\x90')
    crossing = 0
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        for case in range(args.cases):
            x, y = rng.uniform(-3000.0, 3000.0), rng.uniform(-3000.0, 3000.0)
            heading = rng.uniform(-math.pi, math.pi)
            turn = rng.choice([0.0, rng.uniform(-0.2, 0.2), rng.uniform(-1.7, 1.7), rng.uniform(-math.pi, math.pi)])
            length = rng.choice([0.0, rng.uniform(0.5, 6.0), rng.uniform(6.0, 60.0), rng.uniform(6.0, 60.0)])
            bearing = heading + turn * rng.uniform(0.2, 0.8) + rng.choice([0.0, 0.0, rng.uniform(-0.5, 0.5)])
            start = (f32(x), f32(y), f32(rng.choice([0.0, 0.0, 12.5])))
            end = (f32(x + math.cos(bearing) * length), f32(y + math.sin(bearing) * length), start[2])

            def direction(angle):
                scale = rng.choice([1.0, 1.0, 1.0, rng.uniform(0.5, 1.5)])
                return (f32(math.cos(angle) * scale), f32(math.sin(angle) * scale), f32(rng.choice([0.0, 0.0, 0.0, 0.1])))
            start_dir, end_dir = direction(heading), direction(heading + turn)
            time = f32(rng.choice([rng.uniform(0.0, 1.0), rng.uniform(0.0, 1.0), rng.uniform(-0.2, 1.3), 0.0, 1.0]))
            millis = rng.choice([rng.randrange(100, 9000), rng.randrange(100, 9000), 1])
            oracle.write(vectors, '<12f', *start, *end, *start_dir, *end_dir)
            oracle.call(CALC_CURVE_POINT, vectors, vectors + 12, vectors + 24, vectors + 36, bits(time), millis,
                        vectors + 48, vectors + 60)
            point_speed = oracle.read(vectors + 48, '<6f')
            oracle.call(CALC_SPEED_SCALE_FACTOR, vectors, vectors + 12, bits(start_dir[0]), bits(start_dir[1]),
                        bits(end_dir[0]), bits(end_dir[1]))
            oracle.uc.emu_start(store, store + 6)
            scale, = oracle.read(result, '<f')
            crossing += 1
            out.write('curve ' + hexes(start + end + start_dir + end_dir + (time,)) + f' {millis} = ' +
                      hexes(point_speed + (scale,)) + '\n')
    identity = {'executable_sha256': base.EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'cases': args.cases,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original CCurves::CalcCurvePoint and CalcSpeedScaleFactor'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{args.cases} curves')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--cases', type=int, default=20000)
    prepare(parser.parse_args())
