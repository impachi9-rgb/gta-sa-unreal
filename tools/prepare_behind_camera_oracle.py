"""Run the 1.0 US CStreaming::DeleteRwObjectsBehindCamera (0x40D7C0) in Unicorn and record its walk.

The sector list functions DeleteRwObjectsBehindCameraInSectorList (0x409940) and
DeleteRwObjectsNotInFrustumInSectorList (0x4099E0) are replaced by a recorder that frees
nothing, so the whole walk runs; CWorld::ClearScanCodes (0x563470), RemoveReferencedTxds
(0x40D2F0) and RemoveLeastUsedModel (0x40CFD0) are recorded too. The rest (the camera's sector,
the passes, the scan code at 0xB7CD78) runs unmodified with the x87 at PC=24.

Fixture lines (camera x y and forward x y as float bits in hex, the 16-bit scan code before the call):
    walk <cx> <cy> <fx> <fy> <scan> = <event> <event> ...
where an event is `B<list><index>@<scan>` (behind camera), `F<list><index>@<scan>` (not in the
frustum), `C` (ClearScanCodes), `T` (RemoveReferencedTxds) or `L` (RemoveLeastUsedModel); <list>
is b (buildings, 0xB7D0B8 + 8 i), d (dummies, 0xB7D0BC + 8 i) or r (repeat sectors, 0xB992C0 +
12 i). Only generated fixture data is written.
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
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP

DELETE_BEHIND_CAMERA = 0x40D7C0
IN_SECTOR_LIST = 0x409940
NOT_IN_FRUSTUM = 0x4099E0
CLEAR_SCAN_CODES = 0x563470
REMOVE_REFERENCED_TXDS = 0x40D2F0
REMOVE_LEAST_USED = 0x40CFD0
MEMORY_USED = 0x8E4CB4
SCAN_CODE = 0xB7CD78
CAMERA_MATRIX = 0xB6F03C
CAMERA_POSITION = 0xB6F02C
CAMERA_FORWARD = 0xB6F9AC
SECTORS, REPEAT_SECTORS = 0xB7D0B8, 0xB992C0


class WalkOracle(Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.events = []

        def ret(uc, value):
            sp = uc.reg_read(UC_X86_REG_ESP)
            uc.reg_write(UC_X86_REG_EAX, value)
            uc.reg_write(UC_X86_REG_ESP, sp + 4)
            uc.reg_write(UC_X86_REG_EIP, struct.unpack('<I', uc.mem_read(sp, 4))[0])

        def sector_list(kind):
            def hook(uc, *_):
                sp = uc.reg_read(UC_X86_REG_ESP)
                address, = struct.unpack('<I', uc.mem_read(sp + 4, 4))
                scan, = struct.unpack('<H', uc.mem_read(SCAN_CODE, 2))
                if address >= REPEAT_SECTORS:
                    name = f'r{(address - REPEAT_SECTORS) // 12}'
                elif (address - SECTORS) % 8 == 0:
                    name = f'b{(address - SECTORS) // 8}'
                else:
                    name = f'd{(address - SECTORS - 4) // 8}'
                self.events.append(f'{kind}{name}@{scan}')
                ret(uc, 0)
            return hook

        def mark(event, value):
            def hook(uc, *_):
                self.events.append(event)
                ret(uc, value)
            return hook

        for address, hook in ((IN_SECTOR_LIST, sector_list('B')), (NOT_IN_FRUSTUM, sector_list('F')),
                              (CLEAR_SCAN_CODES, mark('C', 0)), (REMOVE_REFERENCED_TXDS, mark('T', 0)),
                              (REMOVE_LEAST_USED, mark('L', 0))):
            self.uc.hook_add(UC_HOOK_CODE, hook, begin=address, end=address)

    def put(self, address, fmt, *values):
        self.uc.mem_write(address, struct.pack(fmt, *values))


def ulps_from(value, steps):
    """`steps` floats away from `value` along its bit pattern; from zero, the denormals either side
    (stepping the raw bits below 0.0 would give 0xFFFFFFFF, a NaN camera, whose floor (0x8219F0)
    takes the CRT's NaN error path into an unbound import and leaves the walk)."""
    raw = struct.unpack('<I', struct.pack('<f', value))[0]
    if raw == 0:
        raw = steps if steps > 0 else 0x80000000 | -steps
    else:
        raw = (raw + steps) & 0xFFFFFFFF
    return struct.unpack('<f', struct.pack('<I', raw))[0]


def coordinate(rng):
    """Inside the map mostly, on sector edges (a float or two either side of a multiple of 50,
    where x * 0.02 + 60 and x / 50 + 60 fall in different sectors), and off the grid."""
    if rng.random() < 0.15:
        return f32(ulps_from(50.0 * rng.randint(-70, 70), rng.choice([-2, -1, 1, 2])))
    return f32(rng.choice([rng.uniform(-3000.0, 3000.0), rng.uniform(-3000.0, 3000.0),
                           50.0 * rng.randint(-60, 60), 50.0 * rng.randint(-60, 60) + rng.choice([-1e-3, 1e-3]),
                           rng.uniform(-3600.0, -2900.0), rng.uniform(2900.0, 3600.0),
                           rng.uniform(-8000.0, 8000.0)]))


def direction(rng):
    angle = rng.choice([rng.uniform(-math.pi, math.pi), math.pi / 4 * rng.randint(-4, 4)])
    x, y = f32(math.cos(angle)), f32(math.sin(angle))
    if rng.random() < 0.05:
        x, y = rng.choice([(0.0, 0.0), (-0.0, 0.0), (0.5, -0.5), (float('nan'), 1.0), (1.0, float('nan'))])
    return f32(x), f32(y)


def sector(v):
    return math.floor(f32(f32(v * f32(0.02)) + 60.0))


def wraps(cx, cy, fx, fy):
    """Whether the passes from the front run through 2^32 rows in the executable (the camera far
    off the grid along the walk's axis): such cases are not run."""
    along_y = not (abs(fy) < abs(fx))  # FCOMPP, TEST AH,5, JP at 0x40D873: a NaN walks along y
    along = sector(cy) if along_y else sector(cx)
    facing = fy if along_y else fx
    low = lambda v: 0 if v < 1 else v
    high = lambda v: 0x77 if v > 0x76 else v
    if not (facing > 0.0):  # TEST AH,0x41, JNZ: a NaN faces backwards
        start, back, step = low(along - 10), high(along + 2), 1
    else:
        start, back, step = high(along + 10), low(along - 2), -1
    return (step > 0 and start > back) or (step < 0 and start < back)


def prepare(args):
    o = WalkOracle(args.exe)
    rng = random.Random(0x40D7C0)
    o.put(CAMERA_MATRIX, '<I', 0)
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        for _ in range(args.cases):
            cx, cy = coordinate(rng), coordinate(rng)
            fx, fy = direction(rng)
            while wraps(cx, cy, fx, fy):
                cx, cy = coordinate(rng), coordinate(rng)
            scan = rng.choice([7, rng.randint(1, 0xFFFF), 0xFFFF, 0xFFFE, 0x7FFF])
            o.put(CAMERA_POSITION, '<3f', cx, cy, 10.0)
            o.put(CAMERA_FORWARD, '<2f', fx, fy)
            o.put(SCAN_CODE, '<H', scan)
            o.put(MEMORY_USED, '<i', 1000)
            o.events = []
            o.call(DELETE_BEHIND_CAMERA, 1000)
            out.write(f"walk {bits(cx):08x} {bits(cy):08x} {bits(fx):08x} {bits(fy):08x} {scan} = "
                      f"{' '.join(o.events)}\n")
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'cases': args.cases,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original DeleteRwObjectsBehindCamera with its sector '
                          'list, scan code, TXD and least-used-model callees recorded'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{args.cases} walks')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--cases', type=int, default=4000)
    prepare(parser.parse_args())
