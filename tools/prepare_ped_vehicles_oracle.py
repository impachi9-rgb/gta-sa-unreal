"""Run the 1.0 US walking-ped physics in Unicorn against a real CAutomobile on the player's own map.

Each scene loads the buildings of the map (maps/gta.dat, default.dat and the streamed IPLs, no
LODs, no object.dat models) around a car path node and parks one automobile from
content/vehicles there: its compiled glb collision, wheel dummies, wheel sizes and handling line
go through the original cHandlingDataMgr::LoadHandlingData and CAutomobile::SetupSuspensionLines
(prepare_vehicle_oracle.py), and the car is linked into the CRepeatSector vehicle list (+0) as
CPhysical::Add leaves it. A ped then walks, runs and drops onto the car, or stands in the path
of a car that moves, frame by frame the way CWorld::Process steps the ped
(prepare_ped_objects_oracle.py): the original CPed::ProcessControl, ProcessCollision and
ProcessShift with every routine they reach.

The car's own CAutomobile::ProcessControl, ProcessCollision and ProcessShift do not run (its side
of a collision, CPed::KillPedWithCar, is not ported). Between frames the harness moves the car by
its move speed (position += time step * move speed, in float) and links it again, as
tests/ped_vehicles_behavior.cpp does. Statuses, static and stuck flags, the RC model ignore, the
jump-out flag and heavy vehicles are varied per scene. The fixture records the ped, the car's
CPhysical state and the calls of CCarCtrl::SwitchVehicleToRealPhysics and
CPhysical::AddToMovingList after each frame. Only generated fixture data is written.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import struct

import prepare_ped_objects_oracle as objects_oracle
import prepare_ped_physics_oracle as base
import prepare_vehicle_oracle as vehicle_oracle
from prepare_collision_oracle import RETURN
from prepare_ped_physics_oracle import bits, f32, transform
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP
import vehicle_glb

SWITCH_TO_REAL_PHYSICS = 0x423FC0
KILL_PED_WITH_CAR = 0x5F0360
ADD_MOVING_COLLISION_SPEED_FLAG = 0x4000000
RC_MODEL = 0x1B9                     # MI_RCBANDIT: walked through
VEHICLES = ['greenwoo', 'admiral', 'sultan', 'patriot', 'mule', 'benson']
AREAS = [13, 14, 15, 21, 22, 23]


def hexes(values):
    return ' '.join(f'{bits(v):08x}' for v in values)


class PedVehiclesOracle(objects_oracle.ObjectsOracle):
    # The vehicle oracle's loaders and car construction work on any PedOracle.
    load_text = vehicle_oracle.VehicleOracle.load_text
    load_handling = vehicle_oracle.VehicleOracle.load_handling
    handling_index = vehicle_oracle.VehicleOracle.handling_index
    run_static_initialisers = vehicle_oracle.VehicleOracle.run_static_initialisers
    create_car = vehicle_oracle.VehicleOracle.create_car
    flying_pointer = vehicle_oracle.VehicleOracle.flying_pointer
    model_line = vehicle_oracle.VehicleOracle.model_line

    def __init__(self, executable):
        super().__init__(executable)
        self.car = 0
        self.driver = 0
        self.wheels = None
        self.real_physics = []
        self.kill_calls = 0

    def install_physics_hooks(self):
        super().install_physics_hooks()

        def ret(uc, pop, value):
            sp = uc.reg_read(UC_X86_REG_ESP)
            address, = struct.unpack('<I', uc.mem_read(sp, 4))
            uc.reg_write(UC_X86_REG_EAX, value & 0xFFFFFFFF)
            uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
            uc.reg_write(UC_X86_REG_EIP, address)

        def hook(address, function):
            self.uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, _: function(uc), begin=address, end=address)

        def malloc(uc):
            sp = uc.reg_read(UC_X86_REG_ESP)
            size, = struct.unpack('<I', uc.mem_read(sp + 4, 4))
            ret(uc, 0, self.alloc(bytes(size)))
        hook(vehicle_oracle.MALLOC, malloc)

        def wheel_posn(uc):  # CVehicleModelInfo::GetWheelPosn (thiscall wheel, out, local)
            sp = uc.reg_read(UC_X86_REG_ESP)
            wheel, out = struct.unpack('<2I', uc.mem_read(sp + 4, 8))
            uc.mem_write(out, struct.pack('<3f', *self.wheels[wheel]))
            ret(uc, 0xC, 0)
        hook(vehicle_oracle.GET_WHEEL_POSN, wheel_posn)

        def real_physics(uc):  # CCarCtrl::SwitchVehicleToRealPhysics (cdecl vehicle)
            sp = uc.reg_read(UC_X86_REG_ESP)
            vehicle, = struct.unpack('<I', uc.mem_read(sp + 4, 4))
            self.real_physics.append(self.entity_index(vehicle))
            ret(uc, 0, 0)
        hook(SWITCH_TO_REAL_PHYSICS, real_physics)

        def kill(uc):  # never reached from the ped's own pass (only for trains)
            self.kill_calls += 1
            ret(uc, 0xC, 0)
        hook(KILL_PED_WITH_CAR, kill)

    def link_car(self, car):
        """CPhysical::RemoveAndAdd of the car: the vehicle lists (+0) of the repeat sectors over
        CPhysical::GetBoundRect, the bounding sphere's rectangle."""
        for i in range(256):
            self.write(objects_oracle.REPEAT_SECTORS + i * 12, '<I', 0)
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

    def car_state(self, car):
        mat, = self.read(car + 0x14, '<I')
        values = [hexes(self.read(mat + 0x30, '<3f')),
                  f"{self.read(car + 0x1C, '<I')[0]:08x} {self.read(car + 0x40, '<I')[0]:08x} "
                  f"{self.read(car + 0x36, '<B')[0] >> 3}",
                  hexes(self.read(car + 0x44, '<12f')),
                  str(self.read(car + 0x3C, '<I')[0]) + ' ' + str(self.read(car + 0xB9, '<B')[0]) + ' ' +
                  ' '.join(str(self.entity_index(p)) for p in self.read(car + 0xBC, '<6I')),
                  hexes(self.read(car + 0xD8, '<f')) + ' ' + str(self.entity_index(self.read(car + 0xDC, '<I')[0])) +
                  ' ' + str(self.read(car + 0xF8, '<H')[0]),
                  hexes(self.read(car + 0xE0, '<6f')),
                  str(int(car in self.moving)) + ' ' + str(self.entity_index(self.read(car + 0x128, '<I')[0]))]
        return ' '.join(values)

    def ped_state(self, ped):
        return super().ped_state(ped) + ' ' + hexes(self.read(ped + 0x12C, '<f'))

    def move_car(self, car, time_step):
        mat, = self.read(car + 0x14, '<I')
        position = list(self.read(mat + 0x30, '<3f'))
        move = self.read(car + 0x44, '<3f')
        for i in range(3):
            position[i] = f32(f32(time_step * move[i]) + position[i])
        self.write(mat + 0x30, '<3f', *position)
        self.link_car(car)


def prepare(args):
    entities, inputs = objects_oracle.load_world(args.content)
    buildings = [e for e in entities if e['info'] is None]
    grid = {}
    for entity in buildings:
        grid.setdefault((int(entity['centre'][0] // 50), int(entity['centre'][1] // 50)), []).append(entity)
    points = vehicle_oracle.vehicle_nodes(args.content, AREAS)
    vehicles = {name: vehicle_glb.load_vehicle(args.content / 'vehicles' / f'{name}.glb') for name in VEHICLES}
    oracle = PedVehiclesOracle(args.exe)
    oracle.run_static_initialisers(args.exe)
    oracle.load_surfaces(args.content / 'data')
    oracle.load_handling(args.content / 'data')
    oracle.install_physics_hooks()
    oracle.ped_col_model()
    rng = random.Random(0x50454456)
    mark = oracle.top
    frames = contact_frames = standing_frames = car_moved_frames = 0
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
            name = VEHICLES[scene % len(VEHICLES)]
            vehicle = vehicles[name]
            index = oracle.handling_index(vehicle['handling'])
            # The scene kinds: walk or run into a parked car, drop onto its roof, stand or walk in the
            # path of a moving car; some parked cars are static, stuck, ignored (RC model) or the
            # vehicle the ped is jumping out of.
            kind = ['walk', 'walk', 'roof', 'moving', 'special', 'moving', 'roof', 'walk', 'moving', 'special'][scene % 10]
            special = ['static', 'stuck', 'rc', 'jumpout'][(scene // 5) % 4] if kind == 'special' else ''
            kinds[kind + special] = kinds.get(kind + special, 0) + 1
            ped_type = rng.choice([0, 0, 0, 7])
            out.write(f'scene {scene} {name} {index} {kind}{special} {ped_type} {len(chosen)}\n')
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
            oracle.uc.mem_write(base.NO_MORE_TORQUE, b'\0')
            for e in chosen:
                oracle.add_entity(e, -1)
                out.write(f"building {e['col']['file']} {e['col']['name']} {int(e['uses'])} " +
                          ' '.join(f'{bits(v):08x}' for row in e['matrix'] for v in row) + '\n')
            car = oracle.create_car(vehicle, index, (f32(x), f32(y), f32(z + 1.0)), heading)
            info, = oracle.read(base.MODEL_INFO_PTRS + 4 * vehicle['modelId'], '<I')
            colmodel, = oracle.read(info + 0x14, '<I')
            box_min = oracle.read(colmodel, '<3f')
            box_max = oracle.read(colmodel + 0xC, '<3f')
            mat, = oracle.read(car + 0x14, '<I')
            oracle.write(mat + 0x38, '<f', f32(z - box_min[2] + 0.02))
            # The car as a parked or moving CVehicle: no longer the player's, not in a safe position.
            status = rng.choice([4, 4, 5, 0]) if kind != 'moving' else rng.choice([3, 3, 2])
            eflags = 1
            if special == 'static':
                eflags |= 4
            elif special == 'stuck':
                eflags |= 0x10
            oracle.uc.mem_write(car + 0x36, bytes([2 | status << 3]))
            oracle.write(car + 0x1C, '<I', eflags)
            oracle.write(car + 0x12C, '<f', f32(rng.uniform(0.2, 1.3)))
            if special == 'rc':
                oracle.write(base.MODEL_INFO_PTRS + 4 * RC_MODEL, '<I', info)
                oracle.write(car + 0x22, '<h', RC_MODEL)
            forward = (f32(-math.sin(heading)), f32(math.cos(heading)))
            if kind == 'moving':
                speed = rng.uniform(0.03, 0.25)
                oracle.write(car + 0x44, '<3f', f32(forward[0] * speed), f32(forward[1] * speed), 0.0)
                oracle.write(car + 0x50, '<3f', 0.0, 0.0, f32(rng.uniform(-0.01, 0.01)))
            oracle.buildings.append(car)
            oracle.link_car(car)
            car_matrix = [oracle.read(mat + 0x10 * row, '<3f') for row in range(4)]
            out.write('car ' + ' '.join(hexes(row) for row in car_matrix) + f' {status} {eflags:08x} ' +
                      f"{oracle.read(car + 0x40, '<I')[0]:08x} " +
                      hexes(oracle.read(car + 0x8C, '<2f') + oracle.read(car + 0x9C, '<f') +
                            oracle.read(car + 0xA4, '<3f') + oracle.read(car + 0x12C, '<f') +
                            oracle.read(car + 0x44, '<6f')) + f" {oracle.read(car + 0x22, '<h')[0]}\n")
            out.write('lines ' + oracle.model_line(car) + '\n')
            centre = transform(car_matrix, oracle.read(colmodel + 0x18, '<3f'))
            top_z = car_matrix[3][2] + box_max[2]
            ground_z = f32(z)
            if kind == 'roof':
                start = (f32(centre[0] + rng.uniform(-0.4, 0.4)), f32(centre[1] + rng.uniform(-0.8, 0.8)),
                         f32(top_z + rng.uniform(1.05, 3.0)))
                face = rng.uniform(-math.pi, math.pi)
            elif kind == 'moving':
                ahead = rng.uniform(4.0, 9.0)
                side = rng.uniform(-1.2, 1.2)
                start = (f32(centre[0] + forward[0] * ahead + forward[1] * side),
                         f32(centre[1] + forward[1] * ahead - forward[0] * side), f32(ground_z + rng.uniform(1.05, 1.4)))
                face = rng.uniform(-math.pi, math.pi)
            else:
                angle = rng.uniform(-math.pi, math.pi)
                distance = rng.uniform(1.0, 3.0) + m['sphereRadius'] * 0.6
                start = (f32(centre[0] + distance * math.cos(angle)), f32(centre[1] + distance * math.sin(angle)),
                         f32(ground_z + rng.uniform(1.05, 1.5)))
                face = math.atan2(-(centre[0] - start[0]), centre[1] - start[1]) + rng.uniform(-0.35, 0.35)
            ped_heading = f32(face)
            ped = oracle.create_ped(ped_type, start, ped_heading)
            if ped_type not in (0, 1):
                oracle.write(ped + 0x534, '<i', rng.choice([1, 4, 4]))
            move_state, = oracle.read(ped + 0x534, '<i')
            if special == 'jumpout':
                oracle.write(ped + 0x58C, '<I', car)
                flags, = oracle.read(ped + 0x470, '<I')
                oracle.write(ped + 0x470, '<I', flags | 0x80000000)
            out.write(f'ped {move_state} {oracle.entity_index(oracle.read(ped + 0x58C, "<I")[0])} ' +
                      oracle.ped_state(ped) + '\n')
            initial_car = oracle.car_state(car)
            out.write('carstate ' + initial_car + '\n')
            base_step = rng.choice([1.0, 1.0, 1.0, 0.5, 1.6666666, 2.5])
            time_ms = rng.randrange(0, 1 << 30)
            speed = turn = 0.0
            for frame in range(args.frames):
                if frame % 30 == 0:
                    if kind == 'moving':
                        speed = rng.choice([0.0, 0.0, 0.09, 0.14])
                    elif kind == 'roof':
                        speed = rng.choice([0.0, 0.0, 0.035, 0.09])
                    else:
                        speed = rng.choice([0.035, 0.09, 0.09, 0.14, 0.25, 0.4]) if frame else rng.choice([0.09, 0.14, 0.4])
                    turn = rng.uniform(-0.04, 0.04)
                time_step = f32(base_step * (rng.uniform(0.8, 1.2) if frame % 7 == 3 else 1.0))
                ped_heading = f32(ped_heading + turn * time_step)
                if ped_heading > math.pi:
                    ped_heading = f32(ped_heading - 2 * math.pi)
                elif ped_heading < -math.pi:
                    ped_heading = f32(ped_heading + 2 * math.pi)
                distance = f32(speed * time_step)
                root = (f32(-math.sin(ped_heading) * distance), f32(math.cos(ped_heading) * distance))
                time_ms = (time_ms + int(time_step * 20)) & 0xFFFFFFFF
                oracle.real_physics = []
                oracle.tracing = args.trace == f'{scene}:{frame}'
                oracle.objects_frame(ped, time_step, time_ms, root, ped_heading, (0, 0), frame)
                state = oracle.ped_state(ped)
                events = ' '.join(map(str, oracle.real_physics))
                oracle.move_car(car, time_step)
                now = oracle.car_state(car)
                frames += 1
                touching = car in [oracle.read(ped + 0xBC + 4 * i, '<I')[0] for i in range(6)]
                contact_frames += touching
                standing_frames += oracle.read(ped + 0x568, '<I')[0] == car
                car_moved_frames += oracle.read(car + 0x44, '<3f') != (0.0, 0.0, 0.0)
                out.write(f'step {bits(time_step):08x} {time_ms} {bits(root[0]):08x} {bits(root[1]):08x} '
                          f'{bits(ped_heading):08x} = {state} ; {now} ; {len(oracle.real_physics)} {events}\n')
    identity = {'executable_sha256': base.EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'scenes': args.scenes,
                'frames': frames, 'frames_touching_the_car': contact_frames, 'frames_standing_on_the_car': standing_frames,
                'frames_with_a_moving_car': car_moved_frames, 'scene_kinds': kinds, 'vehicles': VEHICLES,
                'kill_ped_with_car_calls': oracle.kill_calls,
                'inputs_sha256': {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in inputs[:4]},
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original CPed::ProcessControl, ProcessCollision, ProcessShift, '
                          'cHandlingDataMgr::LoadHandlingData and CAutomobile::SetupSuspensionLines with every routine '
                          'they reach; the car moved by the harness between frames; audio, references, events, anim '
                          'queries, tasks, buoyancy, foot steps, AddToMovingList and SwitchVehicleToRealPhysics replaced'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{args.scenes} scenes, {frames} frames, {contact_frames} touching the car, {standing_frames} standing on it, '
          f'{car_moved_frames} with the car moving, kinds {kinds}, KillPedWithCar calls {oracle.kill_calls}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--scenes', type=int, default=80)
    parser.add_argument('--frames', type=int, default=150)
    parser.add_argument('--radius', type=float, default=25.0)
    parser.add_argument('--max-entities', type=int, default=160)
    parser.add_argument('--trace', default='', help='scene:frame whose stages are printed')
    prepare(parser.parse_args())
