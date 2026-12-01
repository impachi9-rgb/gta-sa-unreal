"""Run the 1.0 US CPed::ShoulderBoneRotation (0x5DF560) in Unicorn on random bone matrices.

The function copies each upper arm's matrix (bone tags 32 and 22) to its breast bone (302, 301)
and turns it so that its X angle relative to the clavicle (31, 21) is halved: CMatrix::Invert,
operator* (0x59BE30), ConvertToEulerAngles / ConvertFromEulerAngles with ORDER_ZYX | SWAP_XZ and
UpdateRW, all run unmodified with the CRT's SSE2 maths (as on SSE2 machines, 0xC9C400 = 1) and the
x87 at PC=24. Replaced: GetAnimHierarchyFromSkinClump (0x734A40), RpHAnimIDGetIndex (0x7C51A0)
and RpHAnimHierarchyGetMatrixArray (0x7C5120), which hand out an array of six RwMatrix.

Fixture lines: `shoulder <upper arm> <clavicle> = <breast>` for the right side, then the left,
each matrix as its 16 dwords (right, flags, up, pad, at, pad, pos, pad) in hex. Only generated
fixture data is written.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import struct

from prepare_collision_oracle import Oracle
from prepare_ped_physics_oracle import EXE_HASH
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_MXCSR

SHOULDER_BONE_ROTATION = 0x5DF560
GET_HIERARCHY = 0x734A40
GET_INDEX = 0x7C51A0
GET_MATRIX_ARRAY = 0x7C5120
SSE2_AVAILABLE = 0xC9C400
# Bone tag -> index into the array the stub hands out.
SLOTS = {302: 0, 32: 1, 31: 2, 301: 3, 22: 4, 21: 5}
SIDES = ((32, 31, 302), (22, 21, 301))   # upper arm, clavicle, breast


class ShoulderOracle(Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.matrices = self.alloc(bytes(64 * len(SLOTS)))
        self.put(SSE2_AVAILABLE, '<I', 1)

        def ret(uc, value):
            sp = uc.reg_read(UC_X86_REG_ESP)
            uc.reg_write(UC_X86_REG_EAX, value)
            uc.reg_write(UC_X86_REG_ESP, sp + 4)
            uc.reg_write(UC_X86_REG_EIP, struct.unpack('<I', uc.mem_read(sp, 4))[0])

        def index(uc, *_):
            sp = uc.reg_read(UC_X86_REG_ESP)
            tag, = struct.unpack('<i', uc.mem_read(sp + 8, 4))
            ret(uc, SLOTS[tag])

        self.uc.hook_add(UC_HOOK_CODE, lambda uc, *_: ret(uc, 0x1234), begin=GET_HIERARCHY, end=GET_HIERARCHY)
        self.uc.hook_add(UC_HOOK_CODE, index, begin=GET_INDEX, end=GET_INDEX)
        self.uc.hook_add(UC_HOOK_CODE, lambda uc, *_: ret(uc, self.matrices), begin=GET_MATRIX_ARRAY,
                         end=GET_MATRIX_ARRAY)

    def put(self, address, fmt, *values):
        self.uc.mem_write(address, struct.pack(fmt, *values))

    def call(self, address, *args, ecx=None, count=50_000_000):
        self.uc.reg_write(UC_X86_REG_MXCSR, 0x1F80)
        return super().call(address, *args, ecx=ecx, count=count)


def rotation(rng):
    """A rotation matrix from random Euler angles, sometimes scaled or skewed a little, as blended
    bone matrices are."""
    a, b, c = (rng.uniform(-math.pi, math.pi) for _ in range(3))
    ca, sa, cb, sb, cc, sc = math.cos(a), math.sin(a), math.cos(b), math.sin(b), math.cos(c), math.sin(c)
    rows = [[cb * cc, cb * sc, -sb], [sa * sb * cc - ca * sc, sa * sb * sc + ca * cc, sa * cb],
            [ca * sb * cc + sa * sc, ca * sb * sc - sa * cc, ca * cb]]
    kind = rng.random()
    if kind < 0.2:
        scale = rng.uniform(0.9, 1.1)
        rows = [[v * scale for v in r] for r in rows]
    elif kind < 0.35:
        rows = [[v + rng.uniform(-0.02, 0.02) for v in r] for r in rows]
    elif kind < 0.4:  # a gimbal-locked pitch
        rows[0] = [0.0, 0.0, rng.choice([1.0, -1.0])]
    return rows


def related(rng, base):
    """An upper arm near its clavicle: the clavicle's rotation turned a little more."""
    kind = rng.random()
    turn = rotation(rng) if kind < 0.3 else None
    if 0.3 <= kind < 0.4:
        # The relative turn at or near the gimbal lock of ConvertToEulerAngles: its first axis along
        # +-z, the other two with a z of about the 2^-19 threshold (0x866D90) or none.
        t, sign = rng.uniform(-math.pi, math.pi), rng.choice([1.0, -1.0])
        eps = rng.choice([0.0, 0.0, 1e-7, 1.5e-6, 1.9073486e-6, 2.5e-6, 1e-5])
        turn = [[0.0, 0.0, sign], [math.cos(t), math.sin(t), eps], [-sign * math.sin(t), sign * math.cos(t), eps]]
    elif turn is None:
        x = rng.uniform(-1.2, 1.2)
        c, s = math.cos(x), math.sin(x)
        turn = [[1.0, 0.0, 0.0], [0.0, c, s], [0.0, -s, c]]
    return [[sum(turn[i][k] * base[k][j] for k in range(3)) for j in range(3)] for i in range(3)]


def matrix_bytes(rows, pos, flags):
    return struct.pack('<3fI3fI3fI3fI', *rows[0], flags, *rows[1], 0, *rows[2], 0, *pos, 0)


def words(data):
    return ' '.join(f'{w:08x}' for w in struct.unpack('<16I', data))


def prepare(args):
    o = ShoulderOracle(args.exe)
    rng = random.Random(0x5DF560)
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        for _ in range(args.cases):
            inputs = {}
            for arm, clavicle, breast in SIDES:
                c = rotation(rng)
                inputs[clavicle] = matrix_bytes(c, [rng.uniform(-3000, 3000) for _ in range(3)],
                                                rng.choice([0, 3, 0x20003]))
                u = related(rng, c)
                inputs[arm] = matrix_bytes(u, [rng.uniform(-3000, 3000) for _ in range(3)],
                                           rng.choice([0, 3, 0x20003, rng.getrandbits(32)]))
                inputs[breast] = matrix_bytes(rotation(rng), [0.0, 0.0, 0.0], 0)
            for tag, data in inputs.items():
                o.uc.mem_write(o.matrices + 64 * SLOTS[tag], data)
            o.call(SHOULDER_BONE_ROTATION, 0x2000)
            for arm, clavicle, breast in SIDES:
                result = bytes(o.uc.mem_read(o.matrices + 64 * SLOTS[breast], 64))
                out.write(f'shoulder {words(inputs[arm])} {words(inputs[clavicle])} = {words(result)}\n')
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'cases': args.cases * 2,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24, CRT SSE2 maths; original CPed::ShoulderBoneRotation, '
                          'RpHAnim lookups answered by the oracle'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{args.cases * 2} shoulders')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--cases', type=int, default=5000)
    prepare(parser.parse_args())
