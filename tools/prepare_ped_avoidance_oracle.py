"""Ped avoidance x86 oracle (tests/ped_avoidance_comparison.cpp, docs/notes/ped-avoidance.ru.md).

Runs the executable's own CPedGeometryAnalyser code over generated cars and objects:
ComputeEntityBoundingBoxCornersUncached (0x5F1FA0), ComputeEntityHitSide (0x5F3AC0),
ComputeClosestSurfacePoint (0x5F36F0), ComputeEntityBoundingSphere (0x5F3C20),
CColSphere::IntersectRay (0x40FF20), GetIsLineOfSightClear (0x5F5A30),
ComputeRouteRoundEntityBoundingBox (0x5F3DD0) and CTaskComplexWalkRoundCar's
ComputeRouteRoundSmallCar (0x6544F0) and ComputeRouteRoundBigCar (0x656BB0).

Substituted: CWorld::ProcessLineOfSight (0x56BA00) answers from the case's random table and
records each line it was asked about, so the port is checked for the same lines in the same
order. The entities are fake CEntity, CBaseModelInfo, CColModel and CCollisionData records with
the fields these functions read; everything else is the original instructions, x87 PC=24.
"""
import argparse
import math
import random
import struct
from pathlib import Path

from surfaces_handling_oracle import Oracle, bits, f32, identity
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP

ENTITY = 0x3060000
ENTITY_MATRIX = 0x3060800
PED = 0x3061000
PED_MATRIX = 0x3061800
MODEL_INFO = 0x3062000
COL_MODEL = 0x3062100
COL_DATA = 0x3062200
BOXES = 0x3062400
SPHERES = 0x3063000
TASK = 0x3064000
ROUTE = 0x3064100
SCRATCH = 0x3065000
BLOCKERS = 0x3068000        # four fake blockers, 0x800 apart
BLOCKER_MODELS = 0x306C000  # their model infos and col models, 0x100 apart
MODEL_TABLE = 0xA9B0C8
RADIUS = 0x8D22B0
ENTITY_MODEL = 400
BLOCKER_MODEL = 401          # 401..404
LOS = 0x56BA00


class AvoidanceOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.uc.hook_add(UC_HOOK_CODE, self.line_of_sight, begin=LOS, end=LOS)
        self.answers = []      # (kind) per call, consumed in order
        self.calls = []        # (start, end, kind)
        self.rng = random.Random(0)
        self.hit_chance = 0.0

    def line_of_sight(self, uc, address, size, data):
        sp = uc.reg_read(UC_X86_REG_ESP)
        start, end, _point, entity_out = self.read(sp + 4, '<4I')
        a = self.read(start, '<3I')
        b = self.read(end, '<3I')
        # 0 nothing, 1 the entity, 2 the ped, 3..6 a blocker.
        kind = 0
        if self.rng.random() < self.hit_chance:
            kind = self.rng.choice([1, 2, 3, 4, 5, 6, 3, 5])
        if kind:
            target = {1: ENTITY, 2: PED}.get(kind, BLOCKERS + 0x800 * (kind - 3))
            self.write(entity_out, '<I', target)
        self.calls.append((*a, *b, kind))
        uc.reg_write(UC_X86_REG_EAX, 1 if kind else 0)
        uc.reg_write(UC_X86_REG_ESP, sp + 4)
        uc.reg_write(UC_X86_REG_EIP, self.read(sp, '<I')[0])

    def set_entity(self, e):
        self.uc.mem_write(ENTITY, bytes(0x600))
        self.write(ENTITY + 0x14, '<I', ENTITY_MATRIX)
        self.write(ENTITY + 0x22, '<h', ENTITY_MODEL)
        self.write(ENTITY + 0x36, '<B', 4 if e['object'] else 2)
        self.write(ENTITY_MATRIX, '<16f', *e['right'], 0, *e['forward'], 0, *e['up'], 0, *e['position'], 0)
        self.write(MODEL_TABLE + 4 * ENTITY_MODEL, '<I', MODEL_INFO)
        self.write(MODEL_INFO + 0x14, '<I', COL_MODEL)
        self.uc.mem_write(COL_MODEL, bytes(0x30))
        self.write(COL_MODEL, '<6f', *e['min'], *e['max'])
        self.write(COL_MODEL + 0x24, '<f', e['bound'])
        self.write(COL_MODEL + 0x2C, '<I', COL_DATA if e['data'] else 0)
        self.uc.mem_write(COL_DATA, bytes(0x30))
        self.write(COL_DATA, '<HH', len(e['spheres']), len(e['boxes']))
        self.write(COL_DATA + 8, '<II', SPHERES, BOXES)
        for i, box in enumerate(e['boxes']):
            self.write(BOXES + 0x1C * i, '<6f', *box)
        for i, sphere in enumerate(e['spheres']):
            self.write(SPHERES + 0x14 * i, '<4f', *sphere)

    def set_ped(self, position, forward=(0.0, 1.0, 0.0)):
        self.uc.mem_write(PED, bytes(0x600))
        self.write(PED + 0x14, '<I', PED_MATRIX)
        self.write(PED + 0x36, '<B', 3)
        self.write(PED_MATRIX, '<16f', forward[1], -forward[0], 0, 0, *forward, 0, 0, 0, 1, 0, *position, 0)

    def set_blockers(self, blockers):
        for i, b in enumerate(blockers):
            base = BLOCKERS + 0x800 * i
            model = BLOCKER_MODELS + 0x100 * i
            self.uc.mem_write(base, bytes(0x800))
            self.write(base + 0x14, '<I', base + 0x700)
            self.write(base + 0x22, '<h', BLOCKER_MODEL + i)
            self.write(base + 0x36, '<B', b['type'])
            self.write(base + 0x534, '<i', b['move'])
            self.write(base + 0x700 + 0x10, '<3f', *b['forward'])
            self.write(MODEL_TABLE + 4 * (BLOCKER_MODEL + i), '<I', model)
            self.write(model + 0x14, '<I', model + 0x40)
            self.write(model + 0x40 + 0x24, '<f', b['bound'])


def vec(rng, lo, hi):
    return [f32(rng.uniform(lo, hi)) for _ in range(3)]


def rotation(yaw, pitch, roll):
    cy, sy = math.cos(yaw), math.sin(yaw)
    cp, sp = math.cos(pitch), math.sin(pitch)
    cr, sr = math.cos(roll), math.sin(roll)
    # Columns of Rz(yaw) * Rx(pitch) * Ry(roll): right, forward, up.
    right = [cy * cr - sy * sp * sr, sy * cr + cy * sp * sr, -cp * sr]
    forward = [-sy * cp, cy * cp, sp]
    up = [cy * sr + sy * sp * cr, sy * sr - cy * sp * cr, cp * cr]
    return [list(map(f32, right)), list(map(f32, forward)), list(map(f32, up))]


def make_entity(rng, kind):
    yaw = rng.uniform(-math.pi, math.pi)
    if rng.randrange(4) == 0:
        yaw = rng.choice([0.0, math.pi / 2, math.pi, -math.pi / 2, math.pi / 4])
    pitch = roll = 0.0
    tilt = rng.randrange(8)
    if tilt == 1:
        pitch, roll = rng.uniform(-0.3, 0.3), rng.uniform(-0.3, 0.3)
    elif tilt == 2:
        roll = rng.choice([math.pi / 2, -math.pi / 2, math.pi]) + rng.uniform(-0.1, 0.1)
    elif tilt == 3:
        pitch = rng.choice([math.pi / 2, -math.pi / 2]) + rng.uniform(-0.1, 0.1)
    right, forward, up = rotation(yaw, pitch, roll)
    position = [f32(rng.uniform(-2500, 2500)), f32(rng.uniform(-2500, 2500)), f32(rng.uniform(0, 60))]
    e = {'right': right, 'forward': forward, 'up': up, 'position': position, 'object': kind != 'car',
         'boxes': [], 'spheres': [], 'data': True}
    if kind == 'car':
        hx, hy, hz = rng.uniform(0.6, 1.6), rng.uniform(1.5, 6.0), rng.uniform(0.6, 1.8)
        e['min'] = [f32(-hx), f32(-hy), f32(-hz * rng.uniform(0.3, 1.0))]
        e['max'] = [f32(hx), f32(hy * rng.uniform(0.8, 1.0)), f32(hz)]
    elif kind == 'small':
        e['min'] = vec(rng, -1.5, -0.1)
        e['max'] = vec(rng, 0.1, 1.5)
        if rng.randrange(3) == 0:
            e['data'] = False
    else:
        # Over 6 m tall: its boxes and spheres within a metre of z decide the box.
        e['min'] = [f32(rng.uniform(-3, -0.5)), f32(rng.uniform(-3, -0.5)), f32(rng.uniform(-1, 0))]
        e['max'] = [f32(rng.uniform(0.5, 3)), f32(rng.uniform(0.5, 3)), f32(rng.uniform(6.5, 20))]
        for _ in range(rng.randrange(0, 4)):
            lo = [f32(rng.uniform(e['min'][k], 0)) for k in range(2)] + [f32(rng.uniform(e['min'][2], e['max'][2] - 1))]
            hi = [f32(rng.uniform(0, e['max'][k])) for k in range(2)] + [f32(rng.uniform(lo[2], e['max'][2]))]
            e['boxes'].append(lo + hi)
        for _ in range(rng.randrange(0 if e['boxes'] else 1, 4)):
            e['spheres'].append([f32(rng.uniform(-1, 1)), f32(rng.uniform(-1, 1)),
                                 f32(rng.uniform(e['min'][2], e['max'][2])), f32(rng.uniform(0.2, 1.5))])
    e['bound'] = f32(math.sqrt(sum(max(abs(a), abs(b)) ** 2 for a, b in zip(e['min'], e['max']))))
    return e


def entity_line(e):
    values = [int(e['object']), int(e['data']), *map(bits, e['right'] + e['forward'] + e['up'] + e['position']),
              *map(bits, e['min'] + e['max']), bits(e['bound']), len(e['boxes'])]
    for box in e['boxes']:
        values += map(bits, box)
    values.append(len(e['spheres']))
    for sphere in e['spheres']:
        values += map(bits, sphere)
    return 'E ' + ' '.join(map(str, values)) + '\n'


def near(rng, e, spread):
    p = e['position']
    return [f32(p[0] + rng.uniform(-spread, spread)), f32(p[1] + rng.uniform(-spread, spread)),
            f32(p[2] + rng.uniform(-1.0, 1.0))]


def main():
    p = argparse.ArgumentParser()
    p.add_argument('exe', type=Path)
    p.add_argument('output', type=Path)
    a = p.parse_args()
    o = AvoidanceOracle(a.exe)
    rng = random.Random(0xA70D0CA5)
    drng = random.Random(0x645910)
    o.rng = random.Random(0x105C0DE)
    blockers = [{'type': 3, 'move': 4, 'forward': [0.6, 0.8, 0.0], 'bound': 1.0},
                {'type': 3, 'move': 1, 'forward': [-0.8, 0.6, 0.0], 'bound': 1.0},
                {'type': 2, 'move': 0, 'forward': [0.0, 1.0, 0.0], 'bound': 3.5},
                {'type': 4, 'move': 0, 'forward': [1.0, 0.0, 0.0], 'bound': 0.7}]
    blockers = [{**b, 'forward': list(map(f32, b['forward']))} for b in blockers]
    o.set_blockers(blockers)
    a.output.parent.mkdir(parents=True, exist_ok=True)
    with a.output.open('w', encoding='ascii') as out:
        out.write('B ' + ' '.join(' '.join(map(str, [b['type'], b['move'], *map(bits, b['forward']), bits(b['bound'])]))
                                  for b in blockers) + '\n')
        for entity_case in range(1500):
            kind = rng.choice(['car', 'car', 'car', 'small', 'tall'])
            e = make_entity(rng, kind)
            o.set_entity(e)
            out.write(entity_line(e))
            # Corners.
            for _ in range(3):
                z = f32(e['position'][2] + rng.uniform(-3, 8 if kind == 'tall' else 3))
                radius = f32(rng.choice([0.35, 0.175, 0.7, rng.uniform(0, 1)]))
                o.write(RADIUS, '<f', radius)
                o.call(0x5F1FA0, bits(z), ENTITY, SCRATCH)
                out.write('C ' + ' '.join(map(str, [bits(z), bits(radius), *o.read(SCRATCH, '<12I')])) + '\n')
            o.write(RADIUS, '<f', f32(0.35))
            # The box centre itself lies on every segment plane: no side matches (0x5F14E7).
            centre_z = f32(e['position'][2])
            o.call(0x5F1FA0, bits(centre_z), ENTITY, SCRATCH)
            o.call(0x5F1600, bits(centre_z), SCRATCH, SCRATCH + 0x60)
            centre = list(o.read(SCRATCH + 0x60, '<3f'))
            # Hit side, closest point, sphere.
            for case in range(4):
                point = centre if case == 3 else near(rng, e, 8)
                o.write(SCRATCH, '<3f', *point)
                side = o.call(0x5F3AC0, SCRATCH, ENTITY)
                o.write(SCRATCH + 0x20, '<3f', 0, 0, 0)
                found = o.call(0x5F36F0, SCRATCH, ENTITY, SCRATCH + 0x20) & 0xFF
                surface = o.read(SCRATCH + 0x20, '<3I')
                o.set_ped(point)
                o.call(0x5F3C20, PED, ENTITY, SCRATCH + 0x40)
                sphere = o.read(SCRATCH + 0x40, '<4I')
                out.write('H ' + ' '.join(map(str, [*map(bits, point), side, found, *surface, *sphere])) + '\n')
            # Ray against a sphere.
            for _ in range(2):
                centre = near(rng, e, 4)
                r = f32(rng.uniform(0.1, 6))
                origin = near(rng, e, 10)
                d = [f32(rng.uniform(-1, 1)) for _ in range(3)]
                if rng.randrange(2):
                    n = math.sqrt(sum(c * c for c in d)) or 1
                    d = [f32(c / n) for c in d]
                o.write(SCRATCH, '<4f', *centre, r)
                o.write(SCRATCH + 0x10, '<6f', *origin, *d)
                o.write(SCRATCH + 0x30, '<6f', 0, 0, 0, 0, 0, 0)
                hit = o.call(0x40FF20, SCRATCH + 0x10, SCRATCH + 0x1C, SCRATCH + 0x30, SCRATCH + 0x3C, this=SCRATCH) & 0xFF
                out.write('R ' + ' '.join(map(str, [*map(bits, centre + [r] + origin + d), hit,
                                                    *o.read(SCRATCH + 0x30, '<6I')])) + '\n')
            # Line of sight from a ped to a target past the entity.
            for _ in range(3):
                ped = near(rng, e, 9)
                target = near(rng, e, 9)
                if rng.randrange(2):
                    # Through the middle.
                    q = e['position']
                    target = [f32(2 * q[0] - ped[0] + rng.uniform(-1, 1)), f32(2 * q[1] - ped[1] + rng.uniform(-1, 1)),
                              f32(ped[2] + rng.uniform(-0.3, 0.3))]
                o.set_ped(ped)
                o.write(SCRATCH, '<3f', *target)
                o.write(SCRATCH + 0x10, '<f', f32(12345.0))
                clear = o.call(0x5F5A30, PED, SCRATCH, ENTITY, SCRATCH + 0x10) & 0xFF
                out.write('L ' + ' '.join(map(str, [*map(bits, ped + target), clear, *o.read(SCRATCH + 0x10, '<I')])) + '\n')
            # A far target almost along a side: the ray meets a plane at a grazing angle
            # (GetIsLineOfSightClear's 0.001 limit, 0x5F5C28).
            for _ in range(2):
                ped = near(rng, e, 4) if rng.randrange(2) else near(rng, e, 0.4)
                axis, side = (e['forward'], e['right']) if rng.randrange(2) else (e['right'], e['forward'])
                lean = rng.choice([0.0, 0.0003, 0.0009, 0.0011, 0.002, -0.0005, rng.uniform(-0.01, 0.01)])
                far = rng.uniform(300, 3000) if lean <= 0 else rng.uniform(1.0, 4.0) / lean
                target = [f32(ped[k] + far * (axis[k] + lean * side[k])) for k in range(2)] + [ped[2]]
                o.set_ped(ped)
                o.write(SCRATCH, '<3f', *target)
                o.write(SCRATCH + 0x10, '<f', f32(12345.0))
                clear = o.call(0x5F5A30, PED, SCRATCH, ENTITY, SCRATCH + 0x10) & 0xFF
                out.write('L ' + ' '.join(map(str, [*map(bits, ped + target), clear, *o.read(SCRATCH + 0x10, '<I')])) + '\n')
            # Routes round the box, with the lines' answers.
            for _ in range(4):
                ped = near(rng, e, 8)
                to = near(rng, e, 8)
                if rng.randrange(2):
                    q = e['position']
                    to = [f32(2 * q[0] - ped[0] + rng.uniform(-2, 2)), f32(2 * q[1] - ped[1] + rng.uniform(-2, 2)),
                          f32(ped[2] + rng.uniform(-0.3, 0.3))]
                force = rng.choice([0, 0, 0, 1, 2])
                o.hit_chance = rng.choice([0.0, 0.3, 0.6, 0.9])
                o.calls.clear()
                o.set_ped(ped)
                o.write(SCRATCH, '<3f', *to)
                o.uc.mem_write(ROUTE, bytes(0x70))
                o.write(ROUTE, '<i', 7)
                side = o.call(0x5F3DD0, PED, PED_MATRIX + 0x30, ENTITY, SCRATCH, ROUTE, force) & 0xFF
                count = o.read(ROUTE, '<i')[0]
                route = o.read(ROUTE + 4, '<24I')
                calls = [x for c in o.calls for x in c]
                out.write('P ' + ' '.join(map(str, [*map(bits, ped + to), force, side, count, *route[:3 * max(count, 0)],
                                                    len(o.calls), *calls])) + '\n')
            # CTaskComplexWalkRoundCar's routes.
            if kind == 'car':
                for big in (0, 1):
                    ped = near(rng, e, 8)
                    q = e['position']
                    target = [f32(2 * q[0] - ped[0] + rng.uniform(-2, 2)), f32(2 * q[1] - ped[1] + rng.uniform(-2, 2)),
                              f32(ped[2] + rng.uniform(-0.3, 0.3))]
                    if rng.randrange(4) == 0:
                        target = near(rng, e, 1.5)   # a door target inside the box
                    door = rng.randrange(3) == 0
                    force = rng.choice([0, 0, 1, 2])
                    o.hit_chance = rng.choice([0.0, 0.4])
                    o.calls.clear()
                    o.set_ped(ped)
                    o.uc.mem_write(TASK, bytes(0x60))
                    o.write(TASK + 0xC, '<BBB', 4, int(door), force)
                    o.write(TASK + 0x10, '<3f', *target)
                    o.write(TASK + 0x1C, '<II', ENTITY, ROUTE)
                    o.uc.mem_write(ROUTE, bytes(0x70))
                    result = o.floating(0x656BB0 if big else 0x6544F0, PED, this=TASK)
                    count = o.read(ROUTE, '<i')[0]
                    route = o.read(ROUTE + 4, '<24I')
                    flags = o.read(TASK + 0xD, '<B')[0]
                    calls = [x for c in o.calls for x in c]
                    out.write('W ' + ' '.join(map(str, [big, *map(bits, ped + target), int(door), force, result, flags,
                                                        *o.read(TASK + 0x10, '<3I'), count, *route[:3 * count],
                                                        len(o.calls), *calls])) + '\n')
            # CTaskComplexGoToCarDoorAndStandStill::ComputeRouteToDoor (0x645910), a random
            # stream of its own so the lines above stay as they were.
            if kind == 'car':
                for _ in range(2):
                    ped = near(drng, e, 8)
                    door = near(drng, e, 2.5)
                    o.hit_chance = drng.choice([0.0, 0.0, 0.4])
                    o.calls.clear()
                    o.set_ped(ped)
                    o.uc.mem_write(TASK, bytes(0x60))
                    o.write(TASK + 0xC, '<I', ENTITY)
                    o.write(TASK + 0x38, '<3f', *door)
                    o.write(TASK + 0x4C, '<I', ROUTE)
                    o.uc.mem_write(ROUTE, bytes(0x70))
                    o.call(0x645910, PED, this=TASK)
                    count = o.read(ROUTE, '<i')[0]
                    route = o.read(ROUTE + 4, '<24I')
                    calls = [x for c in o.calls for x in c]
                    out.write('D ' + ' '.join(map(str, [*map(bits, ped + door), count, *route[:3 * count],
                                                        len(o.calls), *calls])) + chr(10))
    # No upstream code is adapted; gta-reversed served as a name map only.
    identity(a.exe, [], a.output, {}, None)


if __name__ == '__main__':
    main()
