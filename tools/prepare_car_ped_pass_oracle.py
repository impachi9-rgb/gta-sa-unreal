"""Run the 1.0 US collision passes of a real CAutomobile against a ped in Unicorn on the player's own map.

Builds on tools/prepare_ped_vehicles_oracle.py (the same map buildings, automobiles from
content/vehicles with the original handling and suspension lines, the ped stepped by the original
CPed::ProcessControl, ProcessCollision and ProcessShift) and adds the vehicle's own side: after the
ped's frame the ped is linked into the CRepeatSector ped lists (+4) over its bounding rectangle,
and the car runs the CWorld::Process collision passes of a moving entity: the original
CPhysical::ProcessCollision (0x54DFB0) until it is in a safe position, the stuck pass and the two
CPhysical::ProcessShift (0x54DB10) passes, with every routine they reach: the ped list of
CPhysical::ProcessCollisionSectorList, CVehicle::SpecialEntityPreCollisionStuff,
CAutomobile::ProcessEntityCollision against the ped, CPhysical::ApplyCollision and ApplyFriction
with the vehicle as `this`, CPhysical::UnsetIsInSafePosition of the ped. A ped the car took out of
its safe position then runs its collision and shift passes again.

The car's CAutomobile::ProcessControl does not run (no gravity, suspension or engine): before its
passes the harness clears bHasContacted, bIsInSafePosition and bHasHitWall and zeroes the friction
speeds, and after them clears bIsInSafePosition again, as tests/ped_vehicles_behavior.cpp does. The
car keeps the speed the scene gave it, changed only by collisions. CPed::KillPedWithCar (0x5F0360),
which the pass calls at 0x54C5CC, is replaced: its intensity argument is recorded (the function
itself is compared by tools/prepare_car_hits_ped_oracle.py). Only generated fixture data is written.

After those scenes come the scenes with several peds ("carpass-multi-..."): two or three peds in
the CRepeatSector ped lists at once. CPhysical::RemoveAndAdd (0x542560) of a ped, which the other
scenes skip, relinks it here as the original does: out of every ped list and to the head of the
lists of its new bounding rectangle. Each frame runs the way CWorld::Process steps its moving
list: CPed::ProcessControl of every ped (the last created first, as CPhysical::AddToMovingList
puts new entities at the head), the postponed ones again, then every collision and shift pass
over all peds before the next pass. So the peds collide with each other through the ped list of
CPhysical::ProcessCollisionSectorList and ProcessShiftSectorList, CPed::SpecialEntityPreCollisionStuff
and CPed::ProcessEntityCollision against a ped, and the two-ped branches of CPhysical::ApplyCollision
(0x548AB5), ApplyFriction (0x5459AA) and ApplySoftCollision (0x54A8A8). Then the car runs its own
passes against all of them (CPed::KillPedWithCar recorded with the ped it was called on), and the
peds it took out of their safe positions run their passes again, pass by pass over all of them.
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
import prepare_ped_vehicles_oracle as pv
import prepare_vehicle_oracle as vehicle_oracle
from prepare_collision_oracle import RETURN, STACK
from prepare_ped_physics_oracle import bits, f32, transform
from prepare_ped_vehicles_oracle import hexes
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_ESI, UC_X86_REG_ESP, UC_X86_REG_FPCW

VEHICLES = ['greenwoo', 'admiral', 'sultan', 'patriot', 'mule', 'benson']
AREAS = [13, 14, 15, 21, 22, 23]
REMOVE_AND_ADD = 0x542560
PUSH_OTHER_PEDS = 0x80000000         # CPed::bPushOtherPeds (m_nThirdPedFlags)
DONT_APPLY_SPEED = 0x2000            # CPhysical::bDontApplySpeed
INFINITE_MASS = 0x40                 # CPhysical::bInfiniteMass
MULTI_KINDS = ['crowd', 'ahead', 'push', 'stack', 'crowd', 'ahead', 'frozen', 'soft']


def ped_id(slot):
    """The port's id of a ped of the ped lists (PedPhysicsPedId)."""
    return -2 if slot == 0 else -16 - slot


class CarPedPassOracle(pv.PedVehiclesOracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.kills = []
        self.kill_targets = []
        # The scenes with several peds: the peds in creation order and the CRepeatSector ped
        # lists (+4) as Python lists, head first.
        self.multi_peds = []
        self.ped_lists = {}
        self.ped_nodes = {}
        # The peds whose tasks set CPed::bPushOtherPeds: CPed::ProcessControl clears the flag
        # every frame (m_nThirdPedFlags &= 0x7FFFFFFE), so it is set again where
        # the tasks run, at CPedIntelligence::Process.
        self.pushers = set()

    def install_physics_hooks(self):
        super().install_physics_hooks()

        def kill(uc):
            # CPed::KillPedWithCar (thiscall vehicle, intensity, bool): the base class's hook at this
            # address has returned from it already (16 bytes popped); the intensity is below the
            # stack pointer.
            self.kills.append(self.read(uc.reg_read(UC_X86_REG_ESP) - 8, '<I')[0])
            self.kill_targets.append(self.entity_index(uc.reg_read(UC_X86_REG_ECX)))
        self.uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, _: kill(uc), begin=pv.KILL_PED_WITH_CAR,
                         end=pv.KILL_PED_WITH_CAR)

        def remove_and_add(uc):
            # CPhysical::RemoveAndAdd: the base class's hook has returned from it already; ecx
            # still holds `this`.
            entity = uc.reg_read(UC_X86_REG_ECX)
            if entity in self.multi_peds:
                self.relink_ped(entity)
        self.uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, _: remove_and_add(uc), begin=REMOVE_AND_ADD,
                         end=REMOVE_AND_ADD)

        def push_flag(uc):
            # CPedIntelligence::Process of the ped being stepped (the base class's hook has
            # returned from it): a task of a pushing ped sets the flag.
            if self.ped in self.pushers:
                flags, = self.read(self.ped + 0x474, '<I')
                self.write(self.ped + 0x474, '<I', flags | PUSH_OTHER_PEDS)
        self.uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, _: push_flag(uc), begin=base.INTELLIGENCE_PROCESS,
                         end=base.INTELLIGENCE_PROCESS)

        def responses(uc, address, size, _):
            # --trace: the entity of each CPhysical::ApplyCollisionAlt (0x544D50), ApplyCollision
            # (0x548680) and ProcessEntityCollision of the car (0x6ACE70).
            if self.tracing:
                sp = uc.reg_read(UC_X86_REG_ESP)
                entity, = self.read(sp + 4, '<I')
                name = {0x544D50: 'alt', 0x548680: 'two', 0x6ACE70: 'pec'}[address]
                extra = ''
                if address == 0x544D50:
                    point, = self.read(sp + 8, '<I')
                    v = self.read(point, '<3f4x3f4x6B2xf')
                    extra = ' ' + hexes(v[:6] + (v[12],)) + ' ' + ' '.join(map(str, v[6:12]))
                print(f'  {name} {self.entity_index(entity)}{extra}')

        def returned(uc, address, size, _):
            if self.tracing:
                print(f'  alt returned {uc.reg_read(UC_X86_REG_EAX) & 0xFF}')
        for address in (0x544D50, 0x548680, 0x6ACE70):
            self.uc.hook_add(UC_HOOK_CODE, responses, begin=address, end=address)
        for address in (0x54C9FF, 0x54CAC7):
            self.uc.hook_add(UC_HOOK_CODE, returned, begin=address, end=address)

    def link(self, entity, offset):
        """CPhysical::RemoveAndAdd: the repeat sector lists (+0 vehicles, +4 peds) over
        CPhysical::GetBoundRect, the bounding sphere's rectangle."""
        for i in range(256):
            self.write(objects_oracle.REPEAT_SECTORS + i * 12 + offset, '<I', 0)
        info, = self.read(base.MODEL_INFO_PTRS + 4 * self.read(entity + 0x22, '<h')[0], '<I')
        colmodel, = self.read(info + 0x14, '<I')
        centre_local = self.read(colmodel + 0x18, '<3f')
        radius, = self.read(colmodel + 0x24, '<f')
        mat, = self.read(entity + 0x14, '<I')
        matrix = [self.read(mat + 0x10 * row, '<3f') for row in range(4)]
        centre = transform(matrix, centre_local)
        left, right = f32(centre[0] - radius), f32(centre[0] + radius)
        bottom, top = f32(centre[1] - radius), f32(centre[1] + radius)
        for y in range(base.sector(bottom), base.sector(top) + 1):
            for x in range(base.sector(left), base.sector(right) + 1):
                head_address = objects_oracle.REPEAT_SECTORS + ((y & 15) * 16 + (x & 15)) * 12 + offset
                head, = self.read(head_address, '<I')
                node = self.alloc(struct.pack('<3I', entity, head, 0))
                if head:
                    self.write(head + 8, '<I', node)
                self.write(head_address, '<I', node)

    def entity_index(self, pointer):
        if pointer in self.multi_peds:
            return ped_id(self.multi_peds.index(pointer))
        return super().entity_index(pointer)

    def clear_peds(self):
        self.multi_peds = []
        self.ped_lists = {}
        self.ped_nodes = {}
        # The peds whose tasks set CPed::bPushOtherPeds: CPed::ProcessControl clears the flag
        # every frame (m_nThirdPedFlags &= 0x7FFFFFFE), so it is set again where
        # the tasks run, at CPedIntelligence::Process.
        self.pushers = set()

    def write_ped_list(self, index):
        """Writes one CRepeatSector ped list (+4) from its Python list: doubly linked nodes of
        (entity, next, previous), the head in the sector."""
        peds = self.ped_lists.get(index, [])
        nodes = []
        for ped in peds:
            key = (ped, index)
            if key not in self.ped_nodes:
                self.ped_nodes[key] = self.alloc(bytes(12))
            nodes.append(self.ped_nodes[key])
        for i, (ped, node) in enumerate(zip(peds, nodes)):
            self.write(node, '<3I', ped, nodes[i + 1] if i + 1 < len(nodes) else 0, nodes[i - 1] if i else 0)
        self.write(objects_oracle.REPEAT_SECTORS + index * 12 + 4, '<I', nodes[0] if nodes else 0)

    def relink_ped(self, ped):
        """CPhysical::RemoveAndAdd (0x542560) / CPhysical::Add (0x544A30) of a ped: it leaves
        every ped list and goes to the head of the lists over CPhysical::GetBoundRect, y outer,
        x inner."""
        changed = set()
        for index, peds in self.ped_lists.items():
            if ped in peds:
                peds.remove(ped)
                changed.add(index)
        info, = self.read(base.MODEL_INFO_PTRS + 4 * self.read(ped + 0x22, '<h')[0], '<I')
        colmodel, = self.read(info + 0x14, '<I')
        centre_local = self.read(colmodel + 0x18, '<3f')
        radius, = self.read(colmodel + 0x24, '<f')
        mat, = self.read(ped + 0x14, '<I')
        matrix = [self.read(mat + 0x10 * row, '<3f') for row in range(4)]
        centre = transform(matrix, centre_local)
        left, right = f32(centre[0] - radius), f32(centre[0] + radius)
        bottom, top = f32(centre[1] - radius), f32(centre[1] + radius)
        for y in range(base.sector(bottom), base.sector(top) + 1):
            for x in range(base.sector(left), base.sector(right) + 1):
                index = (y & 15) * 16 + (x & 15)
                self.ped_lists.setdefault(index, []).insert(0, ped)
                changed.add(index)
        for index in changed:
            self.write_ped_list(index)

    def multi_passes(self, peds):
        """The CWorld::Process collision and shift passes (0x568743..0x5689CF) over several
        moving entities: each pass over all of them."""
        def collide(ped, label):
            self.ped = ped
            self.call(base.PROCESS_COLLISION, ecx=ped)
            self.stage(ped, f'{label} {self.entity_index(ped)}')
        self.uc.mem_write(base.NO_MORE_TORQUE, bytes(1))
        for ped in peds:
            if not self.safe(ped):
                collide(ped, 'collision')
        self.uc.mem_write(base.NO_MORE_TORQUE, bytes([1]))
        for _ in range(4):
            for ped in peds:
                if not self.safe(ped):
                    collide(ped, 'collision')
        for ped in peds:
            if not self.safe(ped):
                self.set_stuck(ped)
                collide(ped, 'stuck collision')
                if not self.safe(ped):
                    self.set_stuck(ped)
        self.uc.mem_write(base.SECOND_SHIFT, bytes(1))
        for ped in peds:
            if not self.safe(ped):
                self.ped = ped
                self.call(base.PROCESS_SHIFT, ecx=ped)
                self.stage(ped, f'shift {self.entity_index(ped)}')
                if not self.safe(ped):
                    self.set_stuck(ped)
        self.uc.mem_write(base.SECOND_SHIFT, bytes([1]))
        for ped in peds:
            if not self.safe(ped):
                self.ped = ped
                self.call(base.PROCESS_SHIFT, ecx=ped)
                self.stage(ped, f'second shift {self.entity_index(ped)}')
                if not self.safe(ped):
                    self.set_stuck(ped)
                    if (self.read(ped + 0x36, '<B')[0] & 0xF8) == 0:
                        self.uc.mem_write(STACK, struct.pack('<I', RETURN))
                        self.uc.reg_write(UC_X86_REG_ESP, STACK + 4)
                        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
                        self.uc.reg_write(UC_X86_REG_ESI, ped)
                        self.uc.emu_start(base.WORLD_STUCK_DAMP[0], base.WORLD_STUCK_DAMP[1], count=1_000_000)

    def multi_frame(self, peds, time_step, time_ms, inputs, frame_number):
        """One CWorld::Process frame of several peds (moving list order): ProcessControl of each,
        the postponed ones again, then the passes."""
        self.write(base.TIME_STEP, '<f', time_step)
        self.write(base.TIME_MS, '<I', time_ms)
        self.write(base.FRAME_COUNTER, '<I', frame_number)
        self.uc.mem_write(base.SLOW_MOTION, b'\0')
        self.task_flags = (0, 0)
        for ped in peds:
            root, rotation = inputs[ped]
            self.ped = ped
            self.write(ped + 0x558, '<f', rotation)
            self.root_shift = root
            self.call(base.PED_PROCESS_CONTROL, ecx=ped)
            self.stage(ped, f'control {self.entity_index(ped)}')
        for ped in peds:
            if self.read(ped + 0x1C, '<I')[0] & 0x40:
                self.ped = ped
                self.root_shift = inputs[ped][0]
                self.uc.mem_write(objects_oracle.FORCE_PROCESS_CONTROL, b'\1')
                self.call(base.PED_PROCESS_CONTROL, ecx=ped)
                self.uc.mem_write(objects_oracle.FORCE_PROCESS_CONTROL, b'\0')
        self.multi_passes(peds)

    def stage(self, entity, label):
        if self.tracing:
            mat, = self.read(entity + 0x14, '<I')
            print(f"{label}: {hexes(self.read(mat + 0x30, '<3f'))} | {hexes(self.read(entity + 0x44, '<12f'))} | "
                  f"{self.read(entity + 0x1C, '<I')[0]:08x}")

    def passes(self, entity):
        """The CWorld::Process collision passes of one moving entity (0x568743..0x5689CF)."""
        self.uc.mem_write(base.NO_MORE_TORQUE, bytes(1))
        self.stage(entity, 'start')
        if not self.safe(entity):
            self.call(base.PROCESS_COLLISION, ecx=entity)
            self.stage(entity, 'collision')
        self.uc.mem_write(base.NO_MORE_TORQUE, bytes([1]))
        for _ in range(4):
            if not self.safe(entity):
                self.call(base.PROCESS_COLLISION, ecx=entity)
                self.stage(entity, 'collision')
        if not self.safe(entity):
            self.set_stuck(entity)
            self.call(base.PROCESS_COLLISION, ecx=entity)
            self.stage(entity, 'stuck collision')
            if not self.safe(entity):
                self.set_stuck(entity)
        self.uc.mem_write(base.SECOND_SHIFT, bytes(1))
        if not self.safe(entity):
            self.call(base.PROCESS_SHIFT, ecx=entity)
            self.stage(entity, 'shift')
            if not self.safe(entity):
                self.set_stuck(entity)
        self.uc.mem_write(base.SECOND_SHIFT, bytes([1]))
        if not self.safe(entity):
            self.call(base.PROCESS_SHIFT, ecx=entity)
            self.stage(entity, 'second shift')
            if not self.safe(entity):
                self.set_stuck(entity)
                if (self.read(entity + 0x36, '<B')[0] & 0xF8) == 0:
                    self.uc.mem_write(STACK, struct.pack('<I', RETURN))
                    self.uc.reg_write(UC_X86_REG_ESP, STACK + 4)
                    self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
                    self.uc.reg_write(UC_X86_REG_ESI, entity)
                    self.uc.emu_start(base.WORLD_STUCK_DAMP[0], base.WORLD_STUCK_DAMP[1], count=1_000_000)
                    self.stage(entity, 'stuck damping')

    def car_passes(self, car, ped):
        if ped is not None:
            self.link(ped, 4)
        flags, = self.read(car + 0x1C, '<I')
        self.write(car + 0x1C, '<I', flags & ~0x1028)
        self.write(car + 0x5C, '<6f', 0.0, 0.0, 0.0, 0.0, 0.0, 0.0)
        self.passes(car)
        flags, = self.read(car + 0x1C, '<I')
        self.write(car + 0x1C, '<I', flags & ~0x20)
        self.link(car, 0)

    def car_matrix(self, car):
        mat, = self.read(car + 0x14, '<I')
        return hexes(self.read(mat, '<3f') + self.read(mat + 0x10, '<3f') + self.read(mat + 0x20, '<3f'))


def prepare(args):
    entities, inputs = objects_oracle.load_world(args.content)
    buildings = [e for e in entities if e['info'] is None]
    grid = {}
    for entity in buildings:
        grid.setdefault((int(entity['centre'][0] // 50), int(entity['centre'][1] // 50)), []).append(entity)
    points = vehicle_oracle.vehicle_nodes(args.content, AREAS)
    vehicles = {name: pv.vehicle_glb.load_vehicle(args.content / 'vehicles' / f'{name}.glb') for name in VEHICLES}
    oracle = CarPedPassOracle(args.exe)
    oracle.run_static_initialisers(args.exe)
    oracle.load_surfaces(args.content / 'data')
    oracle.load_handling(args.content / 'data')
    oracle.install_physics_hooks()
    oracle.ped_col_model()
    rng = random.Random(0x43505041)
    mark = oracle.top
    frames = contact_frames = car_contact_frames = unsafe_frames = kills = 0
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
            # The car drives at a ped that stands or walks in its path, passes close by it, or is
            # parked while the ped walks into it.
            kind = ['ahead', 'ahead', 'ahead', 'side', 'parked', 'ahead', 'reverse', 'side'][scene % 8]
            kinds[kind] = kinds.get(kind, 0) + 1
            ped_type = rng.choice([0, 0, 7, 7])
            out.write(f'scene {scene} {name} {index} carpass-{kind} {ped_type} {len(chosen)}\n')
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
            status = rng.choice([3, 3, 3, 0, 4])
            oracle.uc.mem_write(car + 0x36, bytes([2 | status << 3]))
            oracle.write(car + 0x1C, '<I', 1)
            oracle.write(car + 0x12C, '<f', f32(rng.uniform(0.2, 1.3)))
            forward = (f32(-math.sin(heading)), f32(math.cos(heading)))
            speed = 0.0
            if kind != 'parked':
                speed = rng.choice([0.03, 0.06, 0.1, 0.16, 0.25, 0.4]) * rng.uniform(0.9, 1.1)
                if kind == 'reverse':
                    speed = -speed * 0.5
                oracle.write(car + 0x44, '<3f', f32(forward[0] * speed), f32(forward[1] * speed), 0.0)
                oracle.write(car + 0x50, '<3f', 0.0, 0.0, f32(rng.uniform(-0.004, 0.004)))
            oracle.buildings.append(car)
            oracle.link(car, 0)
            car_matrix = [oracle.read(mat + 0x10 * row, '<3f') for row in range(4)]
            out.write('car ' + ' '.join(hexes(row) for row in car_matrix) + f' {status} 00000001 ' +
                      f"{oracle.read(car + 0x40, '<I')[0]:08x} " +
                      hexes(oracle.read(car + 0x8C, '<2f') + oracle.read(car + 0x9C, '<f') +
                            oracle.read(car + 0xA4, '<3f') + oracle.read(car + 0x12C, '<f') +
                            oracle.read(car + 0x44, '<6f')) + f" {oracle.read(car + 0x22, '<h')[0]}\n")
            out.write('lines ' + oracle.model_line(car) + '\n')
            centre = transform(car_matrix, oracle.read(colmodel + 0x18, '<3f'))
            ground_z = f32(z)
            if kind == 'parked':
                angle = rng.uniform(-math.pi, math.pi)
                distance = rng.uniform(1.0, 2.5) + m['sphereRadius'] * 0.6
                start = (f32(centre[0] + distance * math.cos(angle)), f32(centre[1] + distance * math.sin(angle)),
                         f32(ground_z + rng.uniform(1.05, 1.3)))
                face = math.atan2(-(centre[0] - start[0]), centre[1] - start[1]) + rng.uniform(-0.3, 0.3)
            else:
                ahead = rng.uniform(3.0, 8.0) * (-1.0 if kind == 'reverse' else 1.0)
                side = rng.uniform(-0.8, 0.8) if kind != 'side' else rng.choice([-1, 1]) * rng.uniform(1.0, 1.5)
                start = (f32(centre[0] + forward[0] * ahead + forward[1] * side),
                         f32(centre[1] + forward[1] * ahead - forward[0] * side), f32(ground_z + rng.uniform(1.05, 1.3)))
                face = rng.uniform(-math.pi, math.pi)
            ped_heading = f32(face)
            ped = oracle.create_ped(ped_type, start, ped_heading)
            if ped_type not in (0, 1):
                oracle.write(ped + 0x534, '<i', rng.choice([1, 4, 4]))
            move_state, = oracle.read(ped + 0x534, '<i')
            out.write(f'ped {move_state} {oracle.entity_index(oracle.read(ped + 0x58C, "<I")[0])} ' +
                      oracle.ped_state(ped) + '\n')
            out.write('carstate ' + oracle.car_state(car) + '\n')
            base_step = rng.choice([1.0, 1.0, 1.0, 0.5, 1.6666666])
            time_ms = rng.randrange(0, 1 << 30)
            walk = turn = 0.0
            for frame in range(args.frames):
                if frame % 30 == 0:
                    if kind == 'parked':
                        walk = rng.choice([0.035, 0.09, 0.14, 0.25])
                    else:
                        walk = rng.choice([0.0, 0.0, 0.035, 0.09])
                    turn = rng.uniform(-0.04, 0.04)
                time_step = f32(base_step * (rng.uniform(0.8, 1.2) if frame % 7 == 3 else 1.0))
                ped_heading = f32(ped_heading + turn * time_step)
                if ped_heading > math.pi:
                    ped_heading = f32(ped_heading - 2 * math.pi)
                elif ped_heading < -math.pi:
                    ped_heading = f32(ped_heading + 2 * math.pi)
                distance = f32(walk * time_step)
                root = (f32(-math.sin(ped_heading) * distance), f32(math.cos(ped_heading) * distance))
                time_ms = (time_ms + int(time_step * 20)) & 0xFFFFFFFF
                oracle.real_physics = []
                oracle.kills = []
                oracle.tracing = args.trace == f'{scene}:{frame}'
                oracle.objects_frame(ped, time_step, time_ms, root, ped_heading, (0, 0), frame)
                state = oracle.ped_state(ped)
                events = ' '.join(map(str, oracle.real_physics))
                real = len(oracle.real_physics)
                touching = car in [oracle.read(ped + 0xBC + 4 * i, '<I')[0] for i in range(6)]
                # The car's own passes, then the ped's again if the car took it out of its safe position.
                oracle.car_passes(car, ped)
                now = oracle.car_state(car)
                unsafe = not oracle.safe(ped)
                if unsafe:
                    oracle.passes(ped)
                frames += 1
                contact_frames += touching
                car_contact_frames += ped in [oracle.read(car + 0xBC + 4 * i, '<I')[0] for i in range(6)]
                unsafe_frames += unsafe
                kills += len(oracle.kills)
                out.write(f'step {bits(time_step):08x} {time_ms} {bits(root[0]):08x} {bits(root[1]):08x} '
                          f'{bits(ped_heading):08x} = {state} ; {now} ; {real} {events}\n')
                out.write(f'pass {oracle.car_matrix(car)} ; {oracle.ped_state(ped)} ; {len(oracle.kills)} ' +
                          ' '.join(f'{k:08x}' for k in oracle.kills) + '\n')
        multi = multi_scenes(args, oracle, out, grid, points, vehicles, mark)
    identity = {'executable_sha256': base.EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'scenes': args.scenes,
                'scenes_with_several_peds': multi,
                'frames': frames, 'frames_the_ped_touched_the_car': contact_frames,
                'frames_the_car_touched_the_ped': car_contact_frames,
                'frames_the_ped_was_taken_out_of_its_safe_position': unsafe_frames,
                'kill_ped_with_car_calls': kills, 'scene_kinds': kinds, 'vehicles': VEHICLES,
                'inputs_sha256': {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in inputs[:4]},
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original CPed::ProcessControl and CPhysical::ProcessCollision / '
                          'ProcessShift of the ped and of the CAutomobile with every routine they reach; no '
                          'CAutomobile::ProcessControl; CPed::KillPedWithCar recorded and replaced; audio, '
                          'references, events, anim queries, tasks, buoyancy, foot steps replaced'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{args.scenes} scenes, {frames} frames, {contact_frames} with the ped touching the car, '
          f'{car_contact_frames} with the car touching the ped, {unsafe_frames} with the ped taken out of its safe '
          f'position, {kills} KillPedWithCar calls, kinds {kinds}')
    print(f'several peds: {multi}')


def multi_scenes(args, oracle, out, grid, points, vehicles, mark):
    """The scenes with two or three peds; see the module docstring. Their random stream is their
    own, so the scenes above do not change with them."""
    rng = random.Random(0x4D50454453)
    frames = ped_contacts = car_contacts = unsafe_frames = kills = 0
    kinds = {}
    for number in range(args.multi_scenes):
        scene = args.scenes + number
        oracle.top = mark
        oracle.clear_scene()
        oracle.clear_peds()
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
        name = VEHICLES[number % len(VEHICLES)]
        vehicle = vehicles[name]
        index = oracle.handling_index(vehicle['handling'])
        kind = MULTI_KINDS[number % len(MULTI_KINDS)]
        kinds[kind] = kinds.get(kind, 0) + 1
        count = 2 if kind in ('push', 'stack', 'frozen', 'soft') else rng.choice([2, 3, 3])
        out.write(f'scene {scene} {name} {index} carpass-multi-{kind} {count} {len(chosen)}\n')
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
        mat, = oracle.read(car + 0x14, '<I')
        oracle.write(mat + 0x38, '<f', f32(z - box_min[2] + 0.02))
        status = rng.choice([3, 3, 4])
        oracle.uc.mem_write(car + 0x36, bytes([2 | status << 3]))
        oracle.write(car + 0x1C, '<I', 1)
        oracle.write(car + 0x12C, '<f', f32(rng.uniform(0.2, 1.3)))
        forward = (f32(-math.sin(heading)), f32(math.cos(heading)))
        if kind == 'ahead':
            speed = rng.choice([0.06, 0.1, 0.16, 0.25, 0.4]) * rng.uniform(0.9, 1.1)
            oracle.write(car + 0x44, '<3f', f32(forward[0] * speed), f32(forward[1] * speed), 0.0)
            oracle.write(car + 0x50, '<3f', 0.0, 0.0, f32(rng.uniform(-0.004, 0.004)))
        oracle.buildings.append(car)
        oracle.link(car, 0)
        car_matrix = [oracle.read(mat + 0x10 * row, '<3f') for row in range(4)]
        out.write('car ' + ' '.join(hexes(row) for row in car_matrix) + f' {status} 00000001 ' +
                  f"{oracle.read(car + 0x40, '<I')[0]:08x} " +
                  hexes(oracle.read(car + 0x8C, '<2f') + oracle.read(car + 0x9C, '<f') +
                        oracle.read(car + 0xA4, '<3f') + oracle.read(car + 0x12C, '<f') +
                        oracle.read(car + 0x44, '<6f')) + f" {oracle.read(car + 0x22, '<h')[0]}\n")
        out.write('lines ' + oracle.model_line(car) + '\n')
        centre = transform(car_matrix, oracle.read(colmodel + 0x18, '<3f'))
        ground_z = f32(z)
        # Where the peds meet: in the car's path, or beside it far enough not to touch it.
        ahead = rng.uniform(4.0, 7.0) if kind == 'ahead' else rng.uniform(1.5, 4.0) + m['sphereRadius']
        side = rng.uniform(-0.5, 0.5) if kind == 'ahead' else rng.uniform(-3.0, 3.0)
        meet = (centre[0] + forward[0] * ahead + forward[1] * side, centre[1] + forward[1] * ahead - forward[0] * side)
        peds, walks, turns, headings = [], [], [], []
        first = rng.uniform(-math.pi, math.pi)
        for slot in range(count):
            angle = first + slot * 2 * math.pi / count + rng.uniform(-0.3, 0.3)
            distance = rng.uniform(0.45, 1.4)
            if kind == 'stack':
                distance = rng.uniform(0.0, 0.15)
            start = (f32(meet[0] + distance * math.cos(angle)), f32(meet[1] + distance * math.sin(angle)),
                     f32(ground_z + rng.uniform(1.05, 1.3) + (rng.uniform(1.6, 2.6) if kind == 'stack' and slot else 0.0)))
            # Facing the meeting point, so the peds walk into each other.
            face = math.atan2(-(meet[0] - start[0]), meet[1] - start[1]) + rng.uniform(-0.4, 0.4)
            ped_type = rng.choice([0, 7, 7]) if slot == 0 else rng.choice([7, 7, 4, 5])
            ped = oracle.create_ped(ped_type, start, f32(face))
            move_state = rng.choice([1, 4, 4]) if ped_type not in (0, 1) else 1
            ped_state = 1
            oracle.write(ped + 0x534, '<i', move_state)
            pusher = kind == 'push' and slot == 0 or kind in ('crowd', 'ahead') and rng.random() < 0.25
            if pusher:
                oracle.pushers.add(ped)
            if kind == 'frozen' and slot == number // len(MULTI_KINDS) % 2:
                flags, = oracle.read(ped + 0x40, '<I')
                oracle.write(ped + 0x40, '<I', flags | DONT_APPLY_SPEED)
            if kind == 'soft':
                if slot == 1:
                    flags, = oracle.read(ped + 0x40, '<I')
                    oracle.write(ped + 0x40, '<I', flags | INFINITE_MASS)
                elif number // len(MULTI_KINDS) % 2:
                    ped_state = 11
                    oracle.write(ped + 0x530, '<i', ped_state)
            oracle.multi_peds.append(ped)
            oracle.relink_ped(ped)
            peds.append(ped)
            headings.append(f32(face))
            walks.append(0.0)
            turns.append(0.0)
            out.write(f'mped {ped_type} {move_state} {ped_state} {int(pusher)} ' + oracle.ped_state(ped) + '\n')
        out.write('carstate ' + oracle.car_state(car) + '\n')
        order = list(reversed(peds))
        base_step = rng.choice([1.0, 1.0, 1.0, 0.5, 1.6666666])
        time_ms = rng.randrange(0, 1 << 30)
        for frame in range(args.frames):
            if frame % 30 == 0:
                for slot in range(count):
                    walks[slot] = rng.choice([0.0, 0.035, 0.09, 0.09, 0.14]) if frame else rng.choice([0.035, 0.09, 0.14])
                    if kind in ('push', 'frozen', 'soft') and slot == 1 or kind == 'stack':
                        walks[slot] = 0.0
                    turns[slot] = rng.uniform(-0.03, 0.03)
            time_step = f32(base_step * (rng.uniform(0.8, 1.2) if frame % 7 == 3 else 1.0))
            time_ms = (time_ms + int(time_step * 20)) & 0xFFFFFFFF
            inputs = {}
            line = []
            for slot, ped in enumerate(peds):
                h = f32(headings[slot] + turns[slot] * time_step)
                if h > math.pi:
                    h = f32(h - 2 * math.pi)
                elif h < -math.pi:
                    h = f32(h + 2 * math.pi)
                headings[slot] = h
                distance = f32(walks[slot] * time_step)
                root = (f32(-math.sin(h) * distance), f32(math.cos(h) * distance))
                inputs[ped] = (root, h)
                line.append(f'{bits(root[0]):08x} {bits(root[1]):08x} {bits(h):08x}')
                if kind == 'soft' and slot == 1:
                    # A stuck ped of infinite mass: the other ped's response to it is the soft one.
                    oracle.set_stuck(ped)
            oracle.real_physics = []
            oracle.kills = []
            oracle.kill_targets = []
            oracle.tracing = args.trace == f'{scene}:{frame}'
            oracle.multi_frame(order, time_step, time_ms, inputs, frame)
            states = ' | '.join(oracle.ped_state(ped) for ped in peds)
            events = ' '.join(map(str, oracle.real_physics))
            real = len(oracle.real_physics)
            for ped in peds:
                collided = [oracle.read(ped + 0xBC + 4 * i, '<I')[0] for i in range(6)]
                ped_contacts += any(other in collided for other in peds)
            oracle.car_passes(car, None)
            now = oracle.car_state(car)
            unsafe = [ped for ped in order if not oracle.safe(ped)]
            if unsafe:
                oracle.multi_passes(order)
            frames += 1
            car_contacts += any(ped in [oracle.read(car + 0xBC + 4 * i, '<I')[0] for i in range(6)] for ped in peds)
            unsafe_frames += bool(unsafe)
            kills += len(oracle.kills)
            out.write(f'mstep {bits(time_step):08x} {time_ms} ' + ' '.join(line) + f' = {states} ; {now} ; {real} {events}\n')
            out.write(f'mpass {oracle.car_matrix(car)} ; ' + ' | '.join(oracle.ped_state(ped) for ped in peds) +
                      f' ; {len(oracle.kills)} ' +
                      ' '.join(f'{t} {k:08x}' for t, k in zip(oracle.kill_targets, oracle.kills)) + '\n')
    oracle.clear_peds()
    return {'scenes': args.multi_scenes, 'frames': frames, 'ped_frames_touching_another_ped': ped_contacts,
            'frames_the_car_touched_a_ped': car_contacts,
            'frames_a_ped_was_taken_out_of_its_safe_position': unsafe_frames, 'kill_ped_with_car_calls': kills,
            'scene_kinds': kinds}


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--scenes', type=int, default=64)
    parser.add_argument('--multi-scenes', type=int, default=48, help='scenes with several peds, after the others')
    parser.add_argument('--frames', type=int, default=120)
    parser.add_argument('--radius', type=float, default=25.0)
    parser.add_argument('--max-entities', type=int, default=160)
    parser.add_argument('--trace', default='', help='scene:frame whose stages are printed')
    prepare(parser.parse_args())
