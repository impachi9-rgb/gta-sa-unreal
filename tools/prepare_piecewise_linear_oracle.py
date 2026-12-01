"""Run the 1.0 US CAEAudioUtility::GetPiecewiseLinear (0x4D9D90) in Unicorn.

The audio code reads its volume and frequency curves through this function (the vehicle idle
frequency 0x8CC164, the wind of CAEWeatherAudioEntity 0x8CC2D0 and 0x8CC2E8). The cases are
those stored curves and random increasing curves of 2..8 points, each read at its knots, just
beside them, inside, below and above the range and at +-0. NaN is left out: the executable walks
past the end of the curve for it. Denormal x are left out too: the x87 keeps the differences with
its wide exponent and rounds only the result, so they differ from float arithmetic in the last
bits of a denormal result (74 of 1288 such cases); the game feeds ratios, never denormals.
The fixture lines are

    curve <count> <x0 y0 x1 y1 ...> at <x> = <result>

with every float as its bits in hex. Only generated fixture data is written.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import struct

from prepare_collision_oracle import Oracle
from prepare_ped_physics_oracle import EXE_HASH, bits, f32
from unicorn import __version__ as UNICORN_VERSION

GET_PIECEWISE_LINEAR = 0x4D9D90
STORED_CURVES = ((0x8CC164, 5), (0x8CC2D0, 3), (0x8CC2E8, 3))


def neighbours(value):
    """The floats just below and just above value."""
    b = bits(value)
    if value == 0.0:
        return [struct.unpack('<f', struct.pack('<I', 0x80000001))[0], struct.unpack('<f', struct.pack('<I', 1))[0]]
    down, up = (b - 1, b + 1) if value > 0 else (b + 1, b - 1)
    return [struct.unpack('<f', struct.pack('<I', down))[0], struct.unpack('<f', struct.pack('<I', up))[0]]


def random_curve(rng):
    count = rng.randrange(2, 9)
    x = rng.choice([0.0, rng.uniform(-2.0, 1.0), rng.uniform(-500.0, 500.0)])
    points = []
    for _ in range(count):
        points.append((f32(x), f32(rng.choice([rng.uniform(-100.0, 100.0), rng.uniform(0.0, 2.0), 0.0]))))
        x = f32(x + rng.choice([rng.uniform(0.001, 0.2), rng.uniform(0.1, 3.0), rng.uniform(1.0, 200.0)]))
    return points


def probes(rng, points):
    xs = [p[0] for p in points]
    out = [0.0, -0.0]
    for x in xs:
        out.append(x)
        out.extend(neighbours(x))
    for a, b in zip(xs, xs[1:]):
        out.extend(f32(rng.uniform(a, b)) for _ in range(3))
    span = xs[-1] - xs[0] + 1.0
    out += [f32(xs[0] - rng.uniform(0.0, span)), f32(xs[-1] + rng.uniform(0.0, span)), 1.0, -1.0]
    return [x for x in out if not math.isnan(x) and (x == 0.0 or abs(x) >= 1.1754943508222875e-38)]


def prepare(args):
    oracle = Oracle(args.exe)
    result = oracle.alloc(bytes(4))
    # fstp dword ptr [result]: the float the function left on the x87 stack.
    store = oracle.alloc(b'\xd9\x1d' + struct.pack('<I', result) + b'\x90\x90')
    rng = random.Random(0x4D9D90)
    curves = [list(zip(*[iter(oracle.read(address, f'<{2 * n}f'))] * 2)) for address, n in STORED_CURVES]
    curves += [random_curve(rng) for _ in range(args.curves)]
    lines = 0
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        for points in curves:
            data = oracle.alloc(struct.pack(f'<{2 * len(points)}f', *(v for p in points for v in p)))
            head = f'curve {len(points)} ' + ' '.join(f'{bits(v):08x}' for p in points for v in p)
            for x in probes(rng, points):
                oracle.call(GET_PIECEWISE_LINEAR, bits(x), len(points), data)
                oracle.uc.emu_start(store, store + 6)
                value, = oracle.read(result, '<I')
                out.write(f'{head} at {bits(x):08x} = {value:08x}\n')
                lines += 1
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'curves': len(curves),
                'cases': lines, 'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original CAEAudioUtility::GetPiecewiseLinear'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{len(curves)} curves, {lines} cases')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--curves', type=int, default=2000)
    prepare(parser.parse_args())
