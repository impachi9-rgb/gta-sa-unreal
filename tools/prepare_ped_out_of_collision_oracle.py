"""Run the executable's CTaskSimpleCarSetPedOut::PositionPedOutOfCollision (0x6479B0) and
CPed::PositionPedOutOfCollision (0x5E0820) on generated cases (bug 317). The world tests
(CPhysical::CheckCollision, CWorld::GetIsLineOfSightClear, TestSphereAgainstWorld,
CPathFind::FindNodeClosestToCoors, CPedPlacement::FindZCoorForPed) and the door positions are host
services that return the case's answers and record what was asked; the arithmetic runs unmodified."""
import argparse
import math
from pathlib import Path
import random

from population_oracle import PopulationOracle
from surfaces_handling_oracle import bits, identity, f32
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

PED, VEH, VEH_MATRIX, COL, PED_MATRIX, NODES = 0x4010000, 0x4001000, 0x4002000, 0x4003000, 0x4017000, 0x4004000
ATTACHED, OTHER = 0x4020000, 0x4021000
PATH_AREAS = 0x96f854


class OutOfCollisionOracle(PopulationOracle):
    def __init__(self, exe):
        super().__init__(exe)
        for address in [0x535300, 0x64e740, 0x54d920, 0x56a490, 0x569e20, 0x44f460, 0x420a10, 0x616920]:
            self.uc.hook_add(UC_HOOK_CODE, self.services, begin=address, end=address)

    def ret(self, uc, sp, result, pop):
        uc.reg_write(UC_X86_REG_EAX, result & 0xffffffff)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
        uc.reg_write(UC_X86_REG_EIP, self.read(sp, '<I')[0])

    def services(self, uc, address, size, user):
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda n: self.read(sp + 4 + 4 * n, '<I')[0]
        this = uc.reg_read(UC_X86_REG_ECX)
        if address == 0x535300:  # CEntity::GetColModel
            return self.ret(uc, sp, COL, 0)
        if address == 0x64e740:  # GetPositionToOpenCarDoor(out, vehicle, door), cdecl
            door = arg(2)
            self.asked.append(('D', door))
            self.write(arg(0), '<3f', *self.doors[door])
            return self.ret(uc, sp, arg(0), 0)
        if address == 0x54d920:  # CPhysical::CheckCollision
            self.asked.append(('C', *self.read(PED_MATRIX + 0x30, '<3I'), self.read(PED + 0x1c, '<I')[0] & 1,
                               (self.read(PED + 0x40, '<I')[0] >> 16) & 1))
            return self.ret(uc, sp, self.checks.pop(0) if self.checks else 1, 0)
        if address == 0x56a490:  # GetIsLineOfSightClear(from, to, ...), cdecl
            flags = [arg(i) & 0xff for i in range(2, 9)]
            if flags != [1, 0, 0, 1, 0, 0, 0]:
                raise RuntimeError(f'line flags {flags}')
            self.asked.append(('L', *self.read(arg(0), '<3I'), *self.read(arg(1), '<3I')))
            return self.ret(uc, sp, self.lines.pop(0) if self.lines else 0, 0)
        if address == 0x569e20:  # TestSphereAgainstWorld(centre by value, radius, ignore, ...), cdecl
            if arg(4) != VEH or [arg(i) & 0xff for i in range(5, 11)] != [1, 1, 0, 0, 0, 0]:
                raise RuntimeError('sphere arguments')
            self.asked.append(('S', arg(0), arg(1), arg(2), arg(3)))
            answer = self.spheres.pop(0) if self.spheres else 0
            return self.ret(uc, sp, [0, ATTACHED, OTHER, VEH][answer], 0)
        if address == 0x44f460:  # CPathFind::FindNodeClosestToCoors(out, point, type, distance, ...)
            ped_nodes = arg(4) == 1
            if arg(5) != 0x497423fe or any(arg(i) for i in range(6, 11)):
                raise RuntimeError('node arguments')
            self.asked.append(('N', arg(1), arg(2), arg(3), int(ped_nodes)))
            found = self.nodes[0 if ped_nodes else 1]
            self.write(arg(0), '<HH', 0 if found else 0xffff, 0 if ped_nodes else 1)
            return self.ret(uc, sp, arg(0), 44)
        if address == 0x420a10:  # CPathNode::GetPosition(out), thiscall
            index = (this - NODES) // 0x1c
            self.write(arg(0), '<3f', *self.node_positions[index])
            return self.ret(uc, sp, arg(0), 4)
        if address == 0x616920:  # CPedPlacement::FindZCoorForPed(point), cdecl
            self.asked.append(('Z', *self.read(arg(0), '<3I')))
            x, y, z = self.read(arg(0), '<3f')
            self.write(arg(0) + 8, '<f', f32(z + self.ground))
            return self.ret(uc, sp, 1, 0)
        raise RuntimeError(hex(address))


def orthonormal(rng, side):
    yaw, pitch, roll = rng.uniform(-3.1, 3.1), rng.uniform(-.4, .4), rng.uniform(-.4, .4)
    if side:
        roll = rng.choice([-1, 1]) * rng.uniform(.9, 1.6)
    c, s = math.cos(yaw), math.sin(yaw)
    cp, sp, cr, sr = math.cos(pitch), math.sin(pitch), math.cos(roll), math.sin(roll)
    forward = [-s * cp, c * cp, sp]
    right = [c * cr + s * sp * sr, s * cr - c * sp * sr, -cp * sr]
    up = [right[1] * forward[2] - right[2] * forward[1], right[2] * forward[0] - right[0] * forward[2],
          right[0] * forward[1] - right[1] * forward[0]]
    return [f32(v) for v in right + [0.] + forward + [0.] + up + [0.]]


def run(o, emit, rng, task):
    for case in range(6000):
        o.uc.mem_write(PED, bytes(0x800))
        o.uc.mem_write(VEH, bytes(0x800))
        m = orthonormal(rng, rng.randrange(5) == 0) + [0.] * 4
        m[12:15] = [f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-10, 100))]
        pm = orthonormal(rng, False) + [0.] * 4
        pm[12:15] = [f32(m[12 + i] + rng.uniform(-3, 3)) for i in range(3)]
        box_min = [f32(-rng.uniform(.2, 1.5)), f32(-rng.uniform(.5, 3.5)), f32(-rng.uniform(.3, 1.2))]
        box_max = [f32(rng.uniform(.2, 1.5)), f32(rng.uniform(.5, 3.5)), f32(rng.uniform(.3, 1.5))]
        vtype = rng.choice([0, 0, 9, 9, 6])
        door = rng.choice([0, 8, 9, 10, 11, 10])
        find_node = rng.randrange(2)
        done = int(rng.randrange(12) == 0)
        o.doors = {d: [f32(m[12 + i] + rng.uniform(-2, 2)) for i in range(3)] for d in (8, 9, 10, 11)}
        depth = rng.randrange(16)
        o.checks = [int(rng.randrange(3) != 0) if i < depth else rng.randrange(2) for i in range(16)]
        o.lines = [rng.randrange(4) != 0 for _ in range(18)]
        o.spheres = [rng.choice([0, 0, 1, 2, 3]) for _ in range(2)]
        o.nodes = [rng.randrange(3) != 0, rng.randrange(3) != 0]
        o.node_positions = [[f32(m[12 + i] + rng.uniform(-40, 40)) for i in range(3)] for _ in range(2)]
        o.ground = f32(rng.uniform(-3, 3))
        o.asked = []
        move = [f32(rng.uniform(-1, 1)) for _ in range(6)]
        pmove = [f32(rng.uniform(-1, 1)) for _ in range(6)]
        o.write(VEH + 0x14, '<I', VEH_MATRIX)
        o.write(VEH_MATRIX, '<16f', *m)
        o.write(VEH + 0x590, '<I', vtype)
        o.write(VEH + 0xfc, '<I', ATTACHED if rng.randrange(2) else 0)
        o.write(VEH + 0x44, '<6f', *move)
        o.write(COL, '<6f', *box_min, *box_max)
        o.write(PED + 0x14, '<I', PED_MATRIX)
        o.write(PED_MATRIX, '<16f', *pm)
        flags1c = rng.choice([0x1, 0x0, 0x81]) | 0x4
        flags40 = rng.choice([0x10000012, 0x10010012])
        o.write(PED + 0x1c, '<I', flags1c)
        o.write(PED + 0x40, '<I', flags40)
        o.write(PED + 0x44, '<6f', *pmove)
        o.write(PED + 0x474, '<I', done | 0x100)
        o.write(PED + 0x58c, '<I', VEH)
        attached = o.read(VEH + 0xfc, '<I')[0] == ATTACHED
        emit('P', task, vtype, door, find_node, done, int(attached), flags1c, flags40, *map(bits, m),
             *map(bits, pm), *map(bits, box_min), *map(bits, box_max), *map(bits, move), *map(bits, pmove),
             *[bits(v) for d in (8, 9, 10, 11) for v in o.doors[d]], *map(int, o.checks), *map(int, o.lines),
             *o.spheres, *map(int, o.nodes), *[bits(v) for p in o.node_positions for v in p], bits(o.ground))
        if task:
            result = o.call(0x6479b0, PED, VEH, door) & 0xff
        else:
            result = o.call(0x5e0820, door, VEH, find_node, this=PED) & 0xff
        emit('p', result, *o.read(PED_MATRIX, '<16I'), *o.read(PED + 0x1c, '<I'), *o.read(PED + 0x40, '<I'),
             *o.read(PED + 0x474, '<I'), *o.read(PED + 0x44, '<6I'), *o.read(PED + 0x558, '<2I'),
             *o.read(VEH + 0x44, '<6I'), len(o.asked))
        for asked in o.asked:
            emit('a', *asked)


def main():
    p = argparse.ArgumentParser()
    p.add_argument('exe', type=Path)
    p.add_argument('output', type=Path)
    a = p.parse_args()
    o = OutOfCollisionOracle(a.exe)
    o.write(PATH_AREAS, '<I', NODES)
    a.output.parent.mkdir(parents=True, exist_ok=True)
    with a.output.open('w', encoding='ascii', newline='\n') as f:
        emit = lambda *v: f.write(' '.join(map(str, v)) + '\n')
        rng = random.Random(0x317)
        run(o, emit, rng, 0)
        run(o, emit, rng, 1)
    identity(a.exe, [], a.output, {}, None)


if __name__ == '__main__':
    main()
