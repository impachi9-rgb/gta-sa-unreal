"""Run the 1.0 US collision passes of two real CAutomobiles against each other in Unicorn on the player's own map.

Builds on tools/prepare_car_ped_pass_oracle.py (the same map buildings around a car path node,
automobiles from content/vehicles with the original handling and suspension lines). Each scene
holds two automobiles of different models, both linked into the CRepeatSector vehicle lists (+0)
over their bounding rectangles: one drives into the other from behind, head on, into its side or
along it. Each frame runs the collision part of CWorld::Process over the two moving entities (the
last created first, as CPhysical::AddToMovingList puts new entities at the head): the original
CPhysical::ProcessCollision (0x54DFB0) of each until it is in a safe position, the stuck pass and
the two CPhysical::ProcessShift (0x54DB10) passes, every pass over both cars, with every routine
they reach: the vehicle list of CPhysical::ProcessCollisionSectorList (0x54BA60) and
ProcessShiftSectorList (0x546670), CVehicle::SpecialEntityPreCollisionStuff (0x6D6640),
CAutomobile::ProcessEntityCollision (0x6ACE70) against a vehicle, CPhysical::AddCollisionRecord
(0x543490), ApplyCollision (0x548680), ApplySoftCollision (0x54A2C0) and ApplyFriction (0x545980)
between two vehicles and CPhysical::UnsetIsInSafePosition (0x548320) of the vehicle that was hit.

CAutomobile::ProcessControl does not run (no gravity, suspension, engine or AI): before the passes
of a frame the harness clears bHasContacted, bIsInSafePosition and bHasHitWall of both cars, zeroes
their friction speeds and the collision record (the count of entities and the damage intensity),
and links both into the vehicle lists again (CPhysical::RemoveAndAdd is replaced during the
passes), as tests/car_car_behavior.cpp does. The cars keep the speeds the scene gave them, changed
only by collisions. Only generated fixture data is written.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import struct

import prepare_car_ped_pass_oracle as cpp
import prepare_ped_objects_oracle as objects_oracle
import prepare_ped_physics_oracle as base
import prepare_ped_vehicles_oracle as pv
import prepare_vehicle_oracle as vehicle_oracle
from prepare_ped_physics_oracle import bits, f32, transform
from prepare_ped_vehicles_oracle import hexes
from unicorn import __version__ as UNICORN_VERSION

VEHICLES = ['greenwoo', 'admiral', 'sultan', 'patriot', 'mule', 'benson']
AREAS = [13, 14, 15, 21, 22, 23]
KINDS = ['rear', 'head', 'side', 'scrape', 'rear', 'side', 'head', 'parked', 'stuck', 'frozen']


class CarCarOracle(cpp.CarPedPassOracle):
    def entity_index(self, pointer):
        # No ped here: the passes of the base class leave the car being stepped in self.ped.
        return self.buildings.index(pointer) if pointer in self.buildings else -1

    def link_cars(self, cars):
        """CPhysical::RemoveAndAdd of each car in turn: the vehicle lists (+0) of the repeat
        sectors over CPhysical::GetBoundRect, the car linked last at the head."""
        for i in range(256):
            self.write(objects_oracle.REPEAT_SECTORS + i * 12, '<I', 0)
        for car in cars:
            info, = self.read(base.MODEL_INFO_PTRS + 4 * self.read(car + 0x22, '<h')[0], '<I')
            colmodel, = self.read(info + 0x14, '<I')
            centre_local = self.read(colmodel + 0x18, '<3f')
            radius, = self.read(colmodel + 0x24, '<f')
            mat, = self.read(car + 0x14, '<I')
            matrix = [self.read(mat + 0x10 * row, '<3f') for row in range(4)]
            centre = transform(matrix, centre_local)
            left, right = f32(centre[0] - radius), f32(centre[0] + radius)
            bottom, top = f32(centre[1] - radius), f32(centre[1] + radius)
            for y in range(base.sector(bottom), base.sector(top) + 1):
                for x in range(base.sector(left), base.sector(right) + 1):
                    head_address = objects_oracle.REPEAT_SECTORS + ((y & 15) * 16 + (x & 15)) * 12
                    head, = self.read(head_address, '<I')
                    node = self.alloc(struct.pack('<3I', car, head, 0))
                    if head:
                        self.write(head + 8, '<I', node)
                    self.write(head_address, '<I', node)

    def car_frame(self, cars, order, time_step, time_ms, frame_number):
        self.write(base.TIME_STEP, '<f', time_step)
        self.write(base.TIME_MS, '<I', time_ms)
        self.write(base.FRAME_COUNTER, '<I', frame_number)
        self.uc.mem_write(base.SLOW_MOTION, b'\0')
        for car in cars:
            flags, = self.read(car + 0x1C, '<I')
            self.write(car + 0x1C, '<I', flags & ~0x1028)
            self.write(car + 0x5C, '<6f', 0.0, 0.0, 0.0, 0.0, 0.0, 0.0)
            self.uc.mem_write(car + 0xB9, b'\0')
            self.write(car + 0xD8, '<f', 0.0)
        self.link_cars(cars)
        self.multi_passes(order)

    def full_state(self, car):
        mat, = self.read(car + 0x14, '<I')
        index = self.entity_index
        values = [hexes(self.read(mat, '<3f4x3f4x3f4x3f')), hexes(self.read(car + 0x44, '<12f')),
                  f"{self.read(car + 0x1C, '<I')[0]:08x} {self.read(car + 0x40, '<I')[0]:08x} "
                  f"{self.read(car + 0x36, '<B')[0] >> 3} {self.read(car + 0x428, '<I')[0]:08x}",
                  str(self.read(car + 0x3C, '<I')[0]) + ' ' + str(self.read(car + 0xB9, '<B')[0]) + ' ' +
                  ' '.join(str(index(p)) for p in self.read(car + 0xBC, '<6I')),
                  hexes(self.read(car + 0xD8, '<f')) + ' ' + str(index(self.read(car + 0xDC, '<I')[0])) +
                  ' ' + str(self.read(car + 0xF8, '<H')[0]),
                  hexes(self.read(car + 0xE0, '<6f')),
                  hexes(self.read(car + 0x7D4, '<4f')),
                  ' '.join(map(str, self.read(car + 0x574, '<4B'))),
                  str(self.read(car + 0xBA, '<B')[0]) + ' ' + str(self.read(car + 0x45C, '<H')[0])]
        return ' '.join(values)


def write_vehicle(out, oracle, vehicle, index):
    m = vehicle['model']
    out.write(f"vehicle {vehicle['modelId']} " + hexes((vehicle['wheelSizeFront'], vehicle['wheelSizeRear'])) +
              ' ' + ' '.join(hexes(w) for w in vehicle['wheels']) + ' ' +
              hexes(m['boxMin'] + m['boxMax'] + m['sphereCentre'] + (m['sphereRadius'],)) +
              f" {len(m['spheres'])} " + ' '.join(hexes(s['centre'] + (s['radius'],)) + ' ' +
                                                 ' '.join(map(str, s['surface'])) for s in m['spheres']) +
              f" {len(m['vertices'])} " + ' '.join(' '.join(map(str, v)) for v in m['vertices']) +
              f" {len(m['triangles'])} " + ' '.join(' '.join(map(str, f)) for f in m['triangles']) + '\n')
    out.write('handling ' + ' '.join(f'{w:08x}' for w in
                                     oracle.read(vehicle_oracle.HANDLING + 20 + 224 * index, '<56I')) + '\n')


def prepare(args):
    entities, inputs = objects_oracle.load_world(args.content)
    buildings = [e for e in entities if e['info'] is None]
    grid = {}
    for entity in buildings:
        grid.setdefault((int(entity['centre'][0] // 50), int(entity['centre'][1] // 50)), []).append(entity)
    points = vehicle_oracle.vehicle_nodes(args.content, AREAS)
    vehicles = {name: pv.vehicle_glb.load_vehicle(args.content / 'vehicles' / f'{name}.glb') for name in VEHICLES}
    oracle = CarCarOracle(args.exe)
    oracle.run_static_initialisers(args.exe)
    oracle.load_surfaces(args.content / 'data')
    oracle.load_handling(args.content / 'data')
    oracle.install_physics_hooks()
    oracle.ped_col_model()
    rng = random.Random(0x43415243)
    mark = oracle.top
    frames = touching = hit_frames = unsafe_hits = 0
    kinds = {}
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        for scene in range(args.scenes):
            oracle.top = mark
            oracle.clear_scene()
            oracle.real_physics = []
            x, y, z, heading = rng.choice(points)
            heading = f32(heading + rng.uniform(-0.3, 0.3))
            chosen = []
            cx, cy = int(x // 50), int(y // 50)
            for gx in range(cx - 2, cx + 3):
                for gy in range(cy - 2, cy + 3):
                    for e in grid.get((gx, gy), []):
                        if math.hypot(e['centre'][0] - x, e['centre'][1] - y) - e['col']['model']['sphereRadius'] \
                                < args.radius:
                            chosen.append(e)
            if len(chosen) > args.max_entities:
                chosen = sorted(chosen, key=lambda e: math.hypot(e['centre'][0] - x, e['centre'][1] - y))
                chosen = chosen[:args.max_entities]
            kind = KINDS[scene % len(KINDS)]
            kinds[kind] = kinds.get(kind, 0) + 1
            names = rng.sample(VEHICLES, 2)
            out.write(f'scene {scene} {kind} {names[0]} {names[1]} {len(chosen)}\n')
            oracle.uc.mem_write(base.NO_MORE_TORQUE, b'\0')
            for e in chosen:
                oracle.add_entity(e, -1)
                out.write(f"building {e['col']['file']} {e['col']['name']} {int(e['uses'])} " +
                          ' '.join(f'{bits(v):08x}' for row in e['matrix'] for v in row) + '\n')
            forward = (-math.sin(heading), math.cos(heading))
            # The second car's place: ahead of the first by `ahead`, to its right by `side`,
            # turned by `turn`.
            first, second = (vehicles[n]['model'] for n in names)
            if kind in ('rear', 'parked', 'stuck', 'frozen'):
                ahead = first['boxMax'][1] - second['boxMin'][1] + rng.uniform(0.2, 2.5)
                side, turn = rng.uniform(-0.8, 0.8), rng.uniform(-0.2, 0.2)
            elif kind == 'head':
                ahead = first['boxMax'][1] + second['boxMax'][1] + rng.uniform(0.3, 4.0)
                side, turn = rng.uniform(-0.9, 0.9), math.pi + rng.uniform(-0.2, 0.2)
            elif kind == 'side':
                ahead = first['boxMax'][1] + second['boxMax'][0] + rng.uniform(0.2, 2.5)
                side = rng.uniform(-1.0, 1.0)
                turn = rng.choice([-1, 1]) * math.pi / 2 + rng.uniform(-0.3, 0.3)
            else:
                ahead = rng.uniform(-1.0, 2.0)
                side = rng.choice([-1, 1]) * (first['boxMax'][0] + second['boxMax'][0] + rng.uniform(0.05, 0.5))
                turn = rng.uniform(-0.15, 0.15)
            places = [((x, y), heading),
                      ((x + forward[0] * ahead + forward[1] * side, y + forward[1] * ahead - forward[0] * side),
                       heading + turn)]
            cars = []
            for number, (name, ((px, py), h)) in enumerate(zip(names, places)):
                vehicle = vehicles[name]
                index = oracle.handling_index(vehicle['handling'])
                write_vehicle(out, oracle, vehicle, index)
                h = f32(h)
                car = oracle.create_car(vehicle, index, (f32(px), f32(py), f32(z + 1.0)), h)
                info, = oracle.read(base.MODEL_INFO_PTRS + 4 * vehicle['modelId'], '<I')
                colmodel, = oracle.read(info + 0x14, '<I')
                box_min = oracle.read(colmodel, '<3f')
                mat, = oracle.read(car + 0x14, '<I')
                oracle.write(mat + 0x38, '<f', f32(z - box_min[2] + rng.choice([0.02, 0.02, 0.1, 0.3])))
                if number == 0:
                    status = rng.choice([3, 3, 3, 0])
                else:
                    status = rng.choice([3, 3, 4, 0]) if kind not in ('parked', 'stuck', 'frozen') else rng.choice([4, 4, 5])
                eflags = 1
                pflags, = oracle.read(car + 0x40, '<I')
                if number == 1 and kind == 'stuck':
                    eflags |= 0x10
                if number == 1 and kind == 'frozen':
                    pflags |= rng.choice([0x40, 0x4, 0x44])   # bInfiniteMass, bDisableCollisionForce
                    oracle.write(car + 0x40, '<I', pflags)
                oracle.uc.mem_write(car + 0x36, bytes([2 | status << 3]))
                oracle.write(car + 0x1C, '<I', eflags)
                oracle.write(car + 0x12C, '<f', f32(rng.uniform(0.2, 1.3)))
                oracle.write(car + 0x45C, '<H', rng.choice([0, 0, 0xFFFF]))
                direction = (f32(-math.sin(h)), f32(math.cos(h)))
                if number == 0:
                    speed = rng.choice([0.03, 0.06, 0.1, 0.16, 0.25, 0.4]) * rng.uniform(0.9, 1.1)
                elif kind in ('parked', 'stuck', 'frozen'):
                    speed = 0.0
                elif kind == 'rear':
                    speed = rng.choice([0.0, 0.0, 0.02, 0.05])
                elif kind == 'scrape':
                    speed = rng.choice([0.0, 0.05, 0.1, 0.2])
                else:
                    speed = rng.choice([0.0, 0.05, 0.1, 0.2, 0.3])
                if kind == 'scrape' and number == 0:
                    # Drifting towards the other car.
                    drift = 0.03 * (1.0 if side > 0 else -1.0)
                    oracle.write(car + 0x44, '<3f', f32(direction[0] * speed + direction[1] * drift),
                                 f32(direction[1] * speed - direction[0] * drift), 0.0)
                else:
                    oracle.write(car + 0x44, '<3f', f32(direction[0] * speed), f32(direction[1] * speed), 0.0)
                oracle.write(car + 0x50, '<3f', 0.0, 0.0, f32(rng.uniform(-0.004, 0.004)))
                oracle.buildings.append(car)
                cars.append(car)
                car_matrix = [oracle.read(mat + 0x10 * row, '<3f') for row in range(4)]
                out.write('car ' + ' '.join(hexes(row) for row in car_matrix) + f' {status} {eflags:08x} ' +
                          f"{pflags:08x} " +
                          hexes(oracle.read(car + 0x8C, '<2f') + oracle.read(car + 0x9C, '<f') +
                                oracle.read(car + 0xA4, '<3f') + oracle.read(car + 0x12C, '<f') +
                                oracle.read(car + 0x44, '<6f')) +
                          f" {oracle.read(car + 0x22, '<h')[0]} {oracle.read(car + 0x45C, '<H')[0]}\n")
                out.write('lines ' + oracle.model_line(car) + '\n')
            out.write('start ' + ' ; '.join(oracle.full_state(car) for car in cars) + '\n')
            order = cars[::-1]
            base_step = rng.choice([1.0, 1.0, 1.0, 0.5, 1.6666666])
            time_ms = rng.randrange(0, 1 << 30)
            for frame in range(args.frames):
                time_step = f32(base_step * (rng.uniform(0.8, 1.2) if frame % 7 == 3 else 1.0))
                time_ms = (time_ms + int(time_step * 20)) & 0xFFFFFFFF
                oracle.tracing = args.trace == f'{scene}:{frame}'
                oracle.car_frame(cars, order, time_step, time_ms, frame)
                frames += 1
                hits = [cars[1 - i] in oracle.read(car + 0xBC, '<6I')[:oracle.read(car + 0xB9, '<B')[0]]
                        for i, car in enumerate(cars)]
                touching += any(hits)
                hit_frames += any(oracle.read(car + 0xD8, '<f')[0] > 0.0 and
                                  oracle.read(car + 0xDC, '<I')[0] in cars for car in cars)
                out.write(f'step {bits(time_step):08x} {time_ms} = ' +
                          ' ; '.join(oracle.full_state(car) for car in cars) + '\n')
    identity = {'executable_sha256': base.EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'scenes': args.scenes,
                'frames': frames, 'frames_the_cars_touched': touching,
                'frames_with_an_impact_between_the_cars': hit_frames, 'scene_kinds': kinds, 'vehicles': VEHICLES,
                'inputs_sha256': {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in inputs[:4]},
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original CPhysical::ProcessCollision / ProcessShift of two '
                          'CAutomobiles with every routine they reach, each pass over both; no '
                          'CAutomobile::ProcessControl; CPhysical::RemoveAndAdd replaced by a relink of both cars '
                          'before each frame; audio, references and events replaced'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{args.scenes} scenes, {frames} frames, {touching} with the cars touching, {hit_frames} with an impact '
          f'between them, kinds {kinds}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--scenes', type=int, default=160)
    parser.add_argument('--frames', type=int, default=30)
    parser.add_argument('--radius', type=float, default=25.0)
    parser.add_argument('--max-entities', type=int, default=160)
    parser.add_argument('--trace', default='', help='scene:frame whose stages are printed')
    prepare(parser.parse_args())
