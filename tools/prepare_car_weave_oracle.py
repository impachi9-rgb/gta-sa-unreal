"""Run the 1.0 US CCarCtrl::FindAngleToWeaveThroughTraffic (0x4325C0) and its parts in Unicorn.

Each case builds a small scene around a car: vehicles (the car first) with the collision boxes and
bounding spheres of real models from content/vehicles, peds and objects, all made by hand in
emulated memory with the fields the weave reads (matrix, move speed, model, flags, scan code,
CAutoPilot mission, target and driving style, a ped's contact entity and attachment, an object's
model: the lamp post and traffic light ModelIndices are given ids of their own, and some models
carry the model info flags of CBaseModelInfo::SwaysInWind). Every entity is linked into the
CRepeatSector lists (+0 vehicles, +4 peds, +8 objects) over CPhysical::GetBoundRect (the sphere
around CEntity::GetBoundCentre), so that each list holds the entities in the order the fixture
gives them. Some cases make a ped the player (CWorld::Players[0]) and put him in a vehicle.

Case kinds: `find` calls FindAngleToWeaveThroughTraffic (the result is ST0), `vehicle` calls
CCarCtrl::WeaveForOtherCar (0x426350), `ped` the ped weave (0x426970), `object`
CCarCtrl::WeaveForObject (0x426BC0) with random angles, recording both angles after; `rects` calls
the swept-box test 0x421A50 and `line` CCollision::Test2DLineAgainst2DLine (0x4138D0) on random
arguments. Only generated fixture data is written.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import struct

import prepare_car_car_oracle as cc
import prepare_ped_objects_oracle as objects_oracle
import prepare_ped_physics_oracle as base
import prepare_ped_vehicles_oracle as pv
from prepare_ped_physics_oracle import bits, f32
from prepare_ped_vehicles_oracle import hexes
from unicorn import __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_FP0, UC_X86_REG_FPSW

VEHICLES = ['greenwoo', 'admiral', 'sultan', 'patriot', 'mule', 'benson', 'bmx', 'pcj600']
FIND_ANGLE = 0x4325C0
WEAVE_FOR_OTHER_CAR = 0x426350
WEAVE_FOR_PED = 0x426970
WEAVE_FOR_OBJECT = 0x426BC0
TEST_MOVING_RECTS = 0x421A50
TEST_2D_LINES = 0x4138D0
GET_BOUND_CENTRE = 0x534250
SCAN_CODE = 0xB7CD78
PLAYER_IN_FOCUS = 0xB7CD74
PLAYERS = 0xB7CD98
# MI_TRAFFICLIGHTS, MI_SINGLESTREETLIGHTS1..3, MI_DOUBLESTREETLIGHTS: model ids of the scene's own.
MODEL_INDICES = [0x8CD4F4, 0x8CD518, 0x8CD51C, 0x8CD520, 0x8CD524]
OBJECT_MODEL_BASE = 15001
# Object kinds in the fixture: 0 other, 1..5 the ModelIndices above, 6 sways in wind.
# Model info flags (+0x12) of the models that match no index: 0x800 and 0x1000 sway, others not.
OTHER_FLAGS = [(0, 0x0000), (6, 0x0800), (6, 0x1000), (0, 0x1800), (0, 0x2000), (0, 0x0004)]
VEHICLE_MODEL_BASE = 15100


def st0(uc):
    top = (uc.reg_read(UC_X86_REG_FPSW) >> 11) & 7
    mantissa, exponent = uc.reg_read(UC_X86_REG_FP0 + top)
    value = mantissa * 2.0 ** ((exponent & 0x7FFF) - 16383 - 63)
    return f32(-value if exponent & 0x8000 else value)


def rotation(rng, heading, tilt):
    pitch, roll = (rng.uniform(-tilt, tilt), rng.uniform(-tilt, tilt)) if tilt else (0.0, 0.0)
    cp, sp, cr, sr = math.cos(pitch), math.sin(pitch), math.cos(roll), math.sin(roll)
    ch, sh = math.cos(heading), math.sin(heading)
    forward = (-sh * cp, ch * cp, sp)
    right = (ch * cr + sh * sp * sr, sh * cr - ch * sp * sr, cp * sr)
    up = (right[1] * forward[2] - right[2] * forward[1], right[2] * forward[0] - right[0] * forward[2],
          right[0] * forward[1] - right[1] * forward[0])
    return tuple(map(f32, right)), tuple(map(f32, forward)), tuple(map(f32, up))


class Scene:
    def __init__(self, oracle, rng):
        self.oracle, self.rng = oracle, rng
        self.vehicles, self.peds, self.objects = [], [], []

    def pointer(self, ident):
        if ident is None or ident < 0:
            return 0
        if ident < 100:
            return self.vehicles[ident]['address']
        if ident < 200:
            return self.peds[ident - 100]['address']
        return self.objects[ident - 200]['address']

    def matrix(self, right, forward, up, position):
        return self.oracle.alloc(struct.pack('<16f', *right, 0, *forward, 0, *up, 0, *position, 0) + bytes(8))

    def add_vehicle(self, model, position, heading, tilt, move):
        o = self.oracle
        right, forward, up = rotation(self.rng, heading, tilt)
        index = len(self.vehicles)
        address = o.alloc(bytes(0xA00))
        o.write(address + 0x14, '<I', self.matrix(right, forward, up, position))
        o.write(address + 0x22, '<h', VEHICLE_MODEL_BASE + model['slot'])
        o.uc.mem_write(address + 0x36, bytes([2 | 4 << 3]))
        o.write(address + 0x44, '<3f', *move)
        v = {'id': index, 'address': address, 'right': right, 'forward': forward, 'up': up, 'position': position,
             'move': move, 'model': model, 'uses': 1, 'convoy': 0, 'mission': 0, 'target': -1}
        self.vehicles.append(v)
        return v

    def add_ped(self, position, radius):
        o = self.oracle
        address = o.alloc(bytes(0x7A0))
        o.write(address + 0x14, '<I', self.matrix((1, 0, 0), (0, 1, 0), (0, 0, 1), position))
        o.uc.mem_write(address + 0x36, bytes([3 | 1 << 3]))
        p = {'id': 100 + len(self.peds), 'address': address, 'position': position, 'radius': f32(radius), 'uses': 1,
             'contact': -1, 'attached': -1}
        self.peds.append(p)
        return p

    def add_object(self, kind, model_id, position, heading, tilt, radius):
        o = self.oracle
        right, forward, up = rotation(self.rng, heading, tilt)
        address = o.alloc(bytes(0x180))
        o.write(address + 0x14, '<I', self.matrix(right, forward, up, position))
        o.write(address + 0x22, '<h', model_id)
        o.uc.mem_write(address + 0x36, bytes([4 | 4 << 3]))
        ob = {'id': 200 + len(self.objects), 'address': address, 'right': right, 'forward': forward, 'up': up,
              'position': position, 'kind': kind, 'radius': f32(radius), 'uses': 1,
              'centre': position}
        self.objects.append(ob)
        return ob

    def finish(self):
        """Flags, missions and links, then every entity into the repeat sector lists: inserted in
        reverse at the list heads, so each list holds the fixture's order."""
        o = self.oracle
        out = o.alloc(bytes(16))
        for v in self.vehicles:
            a = v['address']
            o.write(a + 0x1C, '<I', 0x80 | v['uses'])
            o.uc.mem_write(a + 0x42B, bytes([8 if v['convoy'] else 0]))
            o.uc.mem_write(a + 0x3BA, bytes([v['mission']]))
            o.write(a + 0x41C, '<I', self.pointer(v['target']))
            o.call(GET_BOUND_CENTRE, out, ecx=a)
            v['centre'] = o.read(out, '<3f')
        for p in self.peds:
            a = p['address']
            o.write(a + 0x1C, '<I', p['uses'])
            o.write(a + 0x584, '<I', self.pointer(p['contact']))
            o.write(a + 0xFC, '<I', self.pointer(p['attached']))
            p['centre'] = p['position']
        for ob in self.objects:
            o.write(ob['address'] + 0x1C, '<I', ob['uses'])
        for offset, entities in ((0, self.vehicles), (4, self.peds), (8, self.objects)):
            for e in reversed(entities):
                o.write(e['address'] + 0x2C, '<H', 0)
                radius = e['model']['radius'] if 'model' in e else e['radius']
                left, right = f32(e['centre'][0] - radius), f32(e['centre'][0] + radius)
                bottom, top = f32(e['centre'][1] - radius), f32(e['centre'][1] + radius)
                for y in range(base.sector(bottom), base.sector(top) + 1):
                    for x in range(base.sector(left), base.sector(right) + 1):
                        head_address = objects_oracle.REPEAT_SECTORS + ((y & 15) * 16 + (x & 15)) * 12 + offset
                        head, = o.read(head_address, '<I')
                        node = o.alloc(struct.pack('<3I', e['address'], head, 0))
                        if head:
                            o.write(head + 8, '<I', node)
                        o.write(head_address, '<I', node)

    def line(self):
        parts = [str(len(self.vehicles))]
        for v in self.vehicles:
            m = v['model']
            parts.append(f"{v['id']} {v['mission']} {v['target']} {v['uses']} {v['convoy']} " +
                         hexes(v['right'] + v['forward'] + v['up'] + v['position'] + v['move'] + m['boxMin'] +
                               m['boxMax'] + tuple(v['centre']) + (m['radius'],)))
        parts.append(str(len(self.peds)))
        for p in self.peds:
            parts.append(f"{p['id']} {p['uses']} {p['contact']} {p['attached']} " +
                         hexes(p['position'] + p['centre'] + (p['radius'],)))
        parts.append(str(len(self.objects)))
        for ob in self.objects:
            parts.append(f"{ob['id']} {ob['uses']} {ob['kind']} " +
                         hexes(ob['right'] + ob['forward'] + ob['up'] + ob['position'] + ob['centre'] + (ob['radius'],)))
        return ' '.join(parts)


def near(rng, origin, reach):
    distance, angle = rng.uniform(0, reach), rng.uniform(-math.pi, math.pi)
    return (f32(origin[0] + math.cos(angle) * distance), f32(origin[1] + math.sin(angle) * distance),
            f32(origin[2] + rng.choice([0.0, rng.uniform(-1.0, 1.0), rng.uniform(-10.0, 10.0)])))


def speed(rng, heading):
    s = rng.choice([0.0, rng.uniform(0, 0.15), rng.uniform(0, 0.5), rng.uniform(0, 1.0)])
    d = heading + rng.choice([0.0, rng.uniform(-0.3, 0.3), rng.uniform(-math.pi, math.pi)])
    return f32(-math.sin(d) * s), f32(math.cos(d) * s), f32(rng.uniform(-0.02, 0.02))


def random_angle(rng):
    return f32(rng.choice([rng.uniform(0, 2 * math.pi), rng.uniform(0, 2 * math.pi), rng.uniform(-4.0, 8.0),
                           0.0, f32(2 * math.pi)]))


def prepare(args):
    names = [n for n in VEHICLES if (args.content / 'vehicles' / f'{n}.glb').exists()]
    oracle = cc.CarCarOracle(args.exe)
    rng = random.Random(0x57454156)
    # Vehicle models: a model info with the collision model's bounding box and sphere each.
    models = []
    for slot, name in enumerate(names):
        m = pv.vehicle_glb.load_vehicle(args.content / 'vehicles' / f'{name}.glb')['model']
        colmodel = oracle.alloc(struct.pack('<10f', *m['boxMin'], *m['boxMax'], *m['sphereCentre'], m['sphereRadius']) +
                                bytes(0x20))
        info = oracle.alloc(bytes(0x60))
        oracle.write(info + 0x14, '<I', colmodel)
        oracle.write(base.MODEL_INFO_PTRS + 4 * (VEHICLE_MODEL_BASE + slot), '<I', info)
        models.append({'slot': slot, 'name': name, 'boxMin': tuple(m['boxMin']), 'boxMax': tuple(m['boxMax']),
                       'radius': f32(m['sphereRadius'])})
    # Object models: the five ModelIndices, then models with model info flags.
    for i, address in enumerate(MODEL_INDICES):
        oracle.write(address, '<H', OBJECT_MODEL_BASE + i)
    object_models = [(1 + i, OBJECT_MODEL_BASE + i) for i in range(5)]
    for i, (kind, flags) in enumerate(OTHER_FLAGS):
        model_id = OBJECT_MODEL_BASE + 5 + i
        info = oracle.alloc(bytes(0x40))
        oracle.write(info + 0x12, '<H', flags)
        oracle.write(base.MODEL_INFO_PTRS + 4 * model_id, '<I', info)
        object_models.append((kind, model_id))
    outputs = oracle.alloc(bytes(16))
    kinds = ['find'] * 5 + ['vehicle'] * 4 + ['ped'] * 2 + ['object'] * 2 + ['rects'] * 2 + ['line']
    counts, changed = {}, {}
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        mark = oracle.top
        for case in range(args.cases):
            oracle.top = mark
            oracle.uc.mem_write(objects_oracle.REPEAT_SECTORS, bytes(256 * 12))
            oracle.write(SCAN_CODE, '<H', 7)
            oracle.write(PLAYER_IN_FOCUS, '<I', 0)
            oracle.write(PLAYERS, '<I', 0)
            kind = kinds[case % len(kinds)]
            counts[kind] = counts.get(kind, 0) + 1
            if kind == 'line':
                values = [f32(rng.choice([rng.uniform(-5, 5), rng.uniform(-50, 50), 0.0, 1.0])) for _ in range(8)]
                if rng.random() < 0.3:
                    values[4], values[5] = values[0], values[1]  # touching starts
                result = oracle.call(TEST_2D_LINES, *map(bits, values)) & 0xFF
                changed[kind] = changed.get(kind, 0) + result
                out.write('line ' + hexes(values) + f' ; {result}\n')
                continue
            if kind == 'rects':
                vectors = [tuple(f32(rng.uniform(-8, 8)) for _ in range(3)) for _ in range(8)]
                pointers = [oracle.alloc(struct.pack('<3f', *v) + bytes(4)) for v in vectors]
                angle = random_angle(rng)
                vx, vy = f32(rng.uniform(-0.5, 0.5)), f32(rng.uniform(-0.5, 0.5))
                s = f32(rng.choice([0.0, rng.uniform(0, 0.6)]))
                flag = rng.randrange(2)
                result = oracle.call(TEST_MOVING_RECTS, bits(angle), *pointers, bits(vx), bits(vy), bits(s), flag) & 0xFF
                changed[kind] = changed.get(kind, 0) + result
                out.write('rects ' + hexes((angle,) + sum(vectors, ()) + (vx, vy, s)) + f' {flag} ; {result}\n')
                continue
            scene = Scene(oracle, rng)
            heading = rng.uniform(-math.pi, math.pi)
            position = (f32(rng.uniform(-2900, 2900)), f32(rng.uniform(-2900, 2900)), f32(rng.uniform(0, 50)))
            car = scene.add_vehicle(rng.choice(models), position, heading, rng.choice([0.0, 0.0, 0.3]),
                                    speed(rng, heading))
            others = {'find': rng.randrange(0, 7), 'vehicle': 1}.get(kind, rng.randrange(0, 3))
            for _ in range(others):
                h = heading + rng.choice([0.0, math.pi, math.pi / 2, rng.uniform(-math.pi, math.pi)])
                ahead = rng.uniform(-6, 30)
                where = (f32(position[0] - math.sin(heading) * ahead + rng.uniform(-6, 6)),
                         f32(position[1] + math.cos(heading) * ahead + rng.uniform(-6, 6)),
                         f32(position[2] + rng.choice([0.0, rng.uniform(-1, 1), rng.uniform(-12, 12)])))
                scene.add_vehicle(rng.choice(models), where, h, rng.choice([0.0, 0.0, 0.3]), speed(rng, h))
            peds = {'find': rng.randrange(0, 7), 'ped': 1}.get(kind, rng.randrange(0, 2))
            # Some scenes crowd the peds and objects round one point, where the order of the weaves
            # decides the angles.
            crowd = (rng.uniform(2, 20), 1.5) if kind == 'find' and rng.random() < 0.35 else None
            for _ in range(peds):
                ahead, spread = (crowd[0] + rng.uniform(-1, 1), crowd[1]) if crowd else (rng.uniform(-3, 26), 5)
                where = (f32(position[0] - math.sin(heading) * ahead + rng.uniform(-spread, spread)),
                         f32(position[1] + math.cos(heading) * ahead + rng.uniform(-spread, spread)),
                         f32(position[2] + rng.choice([0.0, rng.uniform(-1, 1), rng.uniform(-6, 6)])))
                if rng.random() < 0.05:
                    where = (f32(position[0] + rng.uniform(-0.7, 0.7)), f32(position[1] + rng.uniform(-0.7, 0.7)),
                             position[2])
                scene.add_ped(where, rng.choice([1.0, 0.8, rng.uniform(0.3, 2.0)]))
            objects = {'find': rng.randrange(0, 5), 'object': 1}.get(kind, rng.randrange(0, 2))
            for _ in range(objects):
                ahead, spread = (crowd[0] + rng.uniform(-1, 1), crowd[1]) if crowd else (rng.uniform(-3, 26), 5)
                where = (f32(position[0] - math.sin(heading) * ahead + rng.uniform(-spread, spread)),
                         f32(position[1] + math.cos(heading) * ahead + rng.uniform(-spread, spread)),
                         f32(position[2] + rng.choice([0.0, rng.uniform(-1, 1), rng.uniform(-10, 10)])))
                object_kind, model_id = rng.choice(object_models)
                scene.add_object(object_kind, model_id, where, rng.uniform(-math.pi, math.pi),
                                 rng.choice([0.0, 0.0, 0.2, 0.8]), rng.uniform(0.5, 8.0))
            # Flags, missions and targets.
            ids = [v['id'] for v in scene.vehicles] + [p['id'] for p in scene.peds]
            for v in scene.vehicles:
                v['uses'] = 0 if rng.random() < 0.08 else 1
                v['convoy'] = 1 if rng.random() < 0.15 else 0
                v['mission'] = rng.choice([0, 0, 1, 3, 9, 16, 53, 55, 27, 28, 29, 30, 31, 32, 33])
                v['target'] = rng.choice([-1, 0] + ids) if v['mission'] else rng.choice([-1, -1, 0])
            for p in scene.peds:
                p['uses'] = 0 if rng.random() < 0.08 else 1
                p['contact'] = rng.choice([-1, -1, -1, 0] + ids)
                p['attached'] = rng.choice([-1, -1, -1, -1, 0] + ids)
            for ob in scene.objects:
                ob['uses'] = 0 if rng.random() < 0.08 else 1
            player_ped = player_vehicle = -1
            if scene.peds and rng.random() < 0.3:
                player = rng.choice(scene.peds)
                player_ped = player['id']
                oracle.write(PLAYERS, '<I', player['address'])
                if rng.random() < 0.5:
                    player_vehicle = rng.choice(scene.vehicles)['id']
                    oracle.write(player['address'] + 0x46C, '<I', 0x100)
                    oracle.write(player['address'] + 0x58C, '<I', scene.pointer(player_vehicle))
            elif rng.random() < 0.3:
                # The player in a vehicle, himself in no list.
                player = oracle.alloc(bytes(0x7A0))
                player_ped = 99
                player_vehicle = rng.choice(scene.vehicles)['id']
                oracle.write(PLAYERS, '<I', player)
                oracle.write(player + 0x46C, '<I', 0x100)
                oracle.write(player + 0x58C, '<I', scene.pointer(player_vehicle))
            style = rng.randrange(7)
            oracle.uc.mem_write(car['address'] + 0x3B9, bytes([style]))
            scene.finish()
            # Angles mostly towards an entity of the scene (as CGeneral::GetATanOfXY gives them), so
            # that the weave has something in the way.
            entities = {'vehicle': scene.vehicles[1:], 'ped': scene.peds, 'object': scene.objects}.get(
                kind, scene.vehicles[1:] + scene.peds + scene.objects)
            towards = None
            if entities and rng.random() < 0.8:
                e = rng.choice(entities)
                towards = math.atan2(e['position'][1] - position[1], e['position'][0] - position[0]) % (2 * math.pi)
            aim = lambda: f32((towards + rng.choice([0.0, rng.uniform(-0.3, 0.3), rng.uniform(-1.0, 1.0)]))
                              % (2 * math.pi)) if towards is not None else random_angle(rng)
            angle = aim() if kind == 'find' else random_angle(rng)
            heading_angle = f32((math.atan2(car['forward'][1], car['forward'][0]) + rng.choice(
                [0.0, rng.uniform(-0.5, 0.5), rng.uniform(-math.pi, math.pi)])) % (2 * math.pi))
            factor = f32(rng.choice([1.0, 1.0, 1.0, 0.5, 2.0]))
            ignore = rng.choice([-1, -1, -1] + ids)
            lower, upper = aim(), aim()
            if kind == 'find':
                oracle.call(FIND_ANGLE, car['address'], scene.pointer(ignore), bits(angle), bits(heading_angle),
                            bits(factor))
                first, second = st0(oracle.uc), 0.0
                changed[kind] = changed.get(kind, 0) + (bits(first) != bits(angle))
            else:
                oracle.write(outputs, '<2f', lower, upper)
                if kind == 'vehicle':
                    oracle.call(WEAVE_FOR_OTHER_CAR, scene.vehicles[1]['address'], car['address'], outputs, outputs + 4)
                elif kind == 'ped':
                    oracle.call(WEAVE_FOR_PED, scene.peds[0]['address'], car['address'], outputs, outputs + 4)
                else:
                    oracle.call(WEAVE_FOR_OBJECT, scene.objects[0]['address'], car['address'], outputs, outputs + 4)
                first, second = oracle.read(outputs, '<2f')
                changed[kind] = changed.get(kind, 0) + (bits(first) != bits(lower) or bits(second) != bits(upper))
            out.write(f'scene {kind} {style} {ignore} {player_ped} {player_vehicle} ' +
                      hexes((angle, heading_angle, factor, lower, upper)) + ' ' + scene.line() + ' ; ' +
                      hexes((first, second)) + '\n')
    identity = {'executable_sha256': base.EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'cases': args.cases,
                'kinds': counts, 'changed': changed, 'vehicles': names,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original FindAngleToWeaveThroughTraffic, WeaveForOtherCar, the '
                          'ped weave, WeaveForObject, 0x421A50 and Test2DLineAgainst2DLine over hand-built scenes'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{args.cases} cases: {counts}, changed {changed}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--cases', type=int, default=8000)
    prepare(parser.parse_args())
