"""Run CPathFind::GeneratePedCreationCoors (0x44E790) of gta_sa.exe 1.0 US in Unicorn (bug 290).

The 64 nodes files are loaded by the executable's own CPathFind::LoadPathFindData (through
prepare_pathfind_oracle.Oracle). Only the host services are replaced: rand() (0x821B1E, the
MSVC LCG), CCamera::IsSphereVisible through 0x420D40 and CWorld::FindGroundZFor3DCoord
(0x5696C0). Both answers are pure functions of the bits of the point the executable passes, so
the port's test computes the same answers from its own points: a point that differs by one bit
changes the answers and the rand() stream.

Each line: the inputs, then the return value, the point, both node addresses, the fraction, the
number of visibility and ground calls and the rand() state after the call.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random
import struct

from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EIP, UC_X86_REG_EAX, UC_X86_REG_ECX

from prepare_pathfind_oracle import Oracle, OBJECT, EXE_HASH, bits

STUB = 0x3000200        # FLD dword [STUB_VALUE]; RET: a float returned in ST0
STUB_VALUE = 0x3000300
OUT = 0x3020000         # CVector, two CNodeAddress, float
DISTANCES = [(42.5, 50.5, 15.0, 25.0), (10.0, 50.5, 10.0, 50.5), (72.5, 80.5, 15.0, 25.0),
             (53.125, 63.125, 21.25, 31.25), (0.0, 30.0, 0.0, 30.0), (42.5, 50.5, 0.0, 200.0)]
DELTAS = [-2.0, -4.9, 1.5, -5.0, -6.0, 0.5]


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


def point_hash(xb, yb, zb):
    return (xb ^ ((yb * 0x9E3779B1) & 0xffffffff) ^ ((zb * 0x85EBCA77) & 0xffffffff)) & 0xffffffff


class CoorsOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.uc.mem_write(STUB, b'\xd9\x05' + struct.pack('<I', STUB_VALUE) + b'\xc3')
        for address in (0x821b1e, 0x420d40, 0x5696c0):
            self.uc.hook_add(UC_HOOK_CODE, self.host, begin=address, end=address)
        self.seed = 1
        self.case = {}

    def host(self, uc, address, size, user):
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda n: self.read(sp + 4 + 4 * n, '<I')[0]
        ret, = self.read(sp, '<I')
        pop = 0
        if address == 0x821b1e:
            self.seed = (self.seed * 214013 + 2531011) & 0xffffffff
            result = (self.seed >> 16) & 0x7fff
        elif address == 0x420d40:
            # thiscall (TheCamera, const CVector&, float radius)
            self.case['visible_calls'] += 1
            xb, yb, zb = self.read(arg(0), '<3I')
            mode = self.case['visible']
            result = 1 if mode == 1 else 0 if mode == 0 else (point_hash(xb, yb, zb) >> 11) & 1
            pop = 8
        else:
            # cdecl FindGroundZFor3DCoord(x, y, z, bool* found, CEntity** out)
            self.case['ground_calls'] += 1
            xb, yb, zb = arg(0), arg(1), arg(2)
            mode = self.case['ground']
            found = 1 if mode == 1 else 0 if mode == 0 else (point_hash(xb, yb, zb) >> 13) & 1
            if arg(3):
                self.write(arg(3), '<B', found)
            z, = struct.unpack('<f', struct.pack('<I', zb))
            self.write(STUB_VALUE, '<f', f32(z + self.case['delta']) if found else 0.0)
            uc.reg_write(UC_X86_REG_EIP, STUB)
            return
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def generate(self, x, y, distances, allow):
        self.write(OUT, '<3I', 0, 0, 0)
        self.write(OUT + 12, '<2I', 0xffffffff, 0xffffffff)
        self.write(OUT + 20, '<I', 0)
        return self.call(0x44e790, bits(x), bits(y), *map(bits, distances), OUT, OUT + 12, OUT + 16,
                         OUT + 20, allow, 0) & 255


def prepare(args):
    o = CoorsOracle(args.exe)
    data_hashes, addresses = {}, []
    for area in range(64):
        path = args.data / f'nodes{area}.dat'
        data = path.read_bytes()
        data_hashes[path.name] = hashlib.sha256(data).hexdigest()
        o.load(area, data)
        count, = o.read(OBJECT + 0xfa4 + area * 4, '<I')
        vehicles, = o.read(OBJECT + 0x10c4 + area * 4, '<I')
        addresses.extend(area | (n << 16) for n in range(vehicles, count))
    rng = random.Random(0x50454443)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    successes = 0
    with args.output.open('w', encoding='ascii', newline='\n') as stream:
        for index in range(args.cases):
            px, py, _ = o.position(rng.choice(addresses))
            x, y = f32(px + rng.uniform(-60, 60)), f32(py + rng.uniform(-60, 60))
            distances = rng.choice(DISTANCES)
            allow = int(rng.random() < 0.3)
            visible, ground = rng.choice([0, 1, 2, 2]), rng.choice([0, 1, 1, 2, 2])
            delta = f32(rng.choice(DELTAS))
            seed = rng.getrandbits(32)
            o.seed = seed
            o.case = {'visible': visible, 'ground': ground, 'delta': delta, 'visible_calls': 0, 'ground_calls': 0}
            result = o.generate(x, y, distances, allow)
            successes += result != 0
            point = o.read(OUT, '<3I') if result else (0, 0, 0)
            nodes = o.read(OUT + 12, '<2I') if result else (0, 0)
            fraction = o.read(OUT + 20, '<I')[0] if result else 0
            stream.write(' '.join(map(str, [bits(x), bits(y), *map(bits, distances), allow, visible, ground,
                                            bits(delta), seed, result, *point, *nodes, fraction,
                                            o.case['visible_calls'], o.case['ground_calls'], o.seed])) + '\n')
    identity = {'executable_sha256': EXE_HASH, 'data_sha256': data_hashes, 'cases': args.cases,
                'successes': successes,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Original x86 instructions of 0x44E790 over nodes loaded by 0x4529F0; rand, '
                          'IsSphereVisible (0x420D40) and FindGroundZFor3DCoord (0x5696C0) replaced by '
                          'functions of the point bits'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('data', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--cases', type=int, default=3000)
    prepare(parser.parse_args())
