"""Run the 1.0 US CWorld::Process step in Unicorn with a walking ped among objects that move.

The world is a piece of the player's own map as in prepare_ped_objects_oracle.py: every
non-LOD placement within reach of a chosen object, models with a data/object.dat row as
CObjects (CObjectData::SetObjectData, CPhysical::Add), the rest as CBuildings. A ped is
created and added with CPhysical::Add and CPhysical::AddToMovingList. The scene kinds: a lamp
post or an uprootable object knocked loose (as a car would: a speed and a spin), a light
object the ped walks into, a light object lifted and dropped, a door the ped walks at, a
light object thrown at the ped and a hanging object set swinging; knocked objects are made
non-static and added to the moving list. Each frame runs the
original CWorld::Process from its moving-list loops (0x5685A1) to the end of the shift
passes (0x5689D2): CPed::ProcessControl and CObject::ProcessControl of every moving entity,
the postponed ones again, the collision passes, the stuck pass and the two shift passes,
with the original CPhysical::RemoveAndAdd and AddToMovingList (the node pools are replaced
by a bump allocator). The fixture records the ped, every object that differs from its
initial state, the CObject::ObjectDamage calls and the moving list after each frame for
tests/objects_move_behavior.cpp.

Replaced services beyond prepare_ped_physics_oracle.py: audio, stats, rand (0), glass,
ObjectDamage (recorded), sparks, buoyancy (no water), CEntity::UpdateAnim and the load
monitor timer. Objects with special response 1 (lamp posts) get bIsLampPost, which
CObject::Init takes from ModelIndices or the sway flags these model infos lack; doors lose
their collision spheres as CObject::Init does (0x59F944). Only generated fixture data is written; no executable bytes or game data.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import struct

import prepare_ped_physics_oracle as base
from prepare_ped_physics_oracle import bits, f32, transform
import prepare_ped_objects_oracle as po
from prepare_ped_objects_oracle import ObjectsOracle, category, info_bytes, info_text, load_world, GROVE
from prepare_collision_oracle import RETURN, STACK
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import (UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_FPCW,
                               UC_X86_REG_MXCSR)

WORLD_PROCESS_MOVING = (0x5685A1, 0x5689D2)
PHYSICAL_ADD = 0x544A30
ADD_TO_MOVING_LIST = 0x542800
MOVING_LIST = 0xB9ACC8
DOOR_SPECIALS = (6, 7)
LAMP_POST_SPECIAL = 1

# Services the moving-list step reaches (address: bytes popped by ret, value in EAX).
MOVE_SKIPS = {
    0x535F00: (0, 0),      # CEntity::UpdateAnim (no clumps)
    0x53D050: (4, 0),      # CLoadMonitor::StartTimer (timing only)
    0x6C3EF0: (0x10, 0),   # cBuoyancy::ProcessBuoyancy: no water
    0x506F50: (4, 0),      # CAudioEngine::ReportDoorMovement
    0x49F040: (0x28, 0),   # FxManager::AddSparks
    0x5523D0: (0, 0),      # CPtrNodeDoubleLink::operator delete (pool free)
    0x536DD0: (0, 0),      # CEntryInfoNode::operator delete
}
POOL_NEW = (0x5523C0, 0x536DC0)   # CPtrNodeDoubleLink / CEntryInfoNode::operator new
TRACED = {0x5A2130: 'Control', 0x54DFB0: 'ProcessCollision', 0x54DB10: 'ProcessShift', 0x544D50: 'Alt',
          0x5454C0: 'Friction1', 0x5435C0: 'Collision1', 0x543890: 'Soft1', 0x548680: 'Collision2',
          0x545980: 'Friction2', 0x54A2C0: 'Soft2', 0x5E2530: 'PedEntityCollision', 0x546D00: 'EntityCollision'}


class MoveOracle(ObjectsOracle):
    def install_physics_hooks(self):
        # The base hooks without the RemoveAndAdd skip (sector bookkeeping runs for real now)
        # and without ObjectsOracle's AddToMovingList record.
        skips = dict(base.SKIPS)
        skips.pop(0x542560)
        skips.update(po.OBJECT_SKIPS)
        skips.update(MOVE_SKIPS)

        def skip(uc, address, size, _):
            pop, value = skips[address]
            sp = uc.reg_read(UC_X86_REG_ESP)
            ret, = struct.unpack('<I', uc.mem_read(sp, 4))
            uc.reg_write(UC_X86_REG_EAX, value)
            uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
            uc.reg_write(UC_X86_REG_EIP, ret)
        for address in skips:
            self.uc.hook_add(UC_HOOK_CODE, skip, begin=address, end=address)

        def pool_new(uc, address, size, _):
            sp = uc.reg_read(UC_X86_REG_ESP)
            ret, = struct.unpack('<I', uc.mem_read(sp, 4))
            uc.reg_write(UC_X86_REG_EAX, self.alloc(bytes(0x20)))
            uc.reg_write(UC_X86_REG_ESP, sp + 4)
            uc.reg_write(UC_X86_REG_EIP, ret)
        for address in POOL_NEW:
            self.uc.hook_add(UC_HOOK_CODE, pool_new, begin=address, end=address)

        # The rest of PedOracle.install_physics_hooks: velocity, intelligence, scan codes.
        saved = base.SKIPS
        base.SKIPS = {}
        try:
            base.PedOracle.install_physics_hooks(self)
        finally:
            base.SKIPS = saved

        def damage(uc, address, size, _):
            sp = uc.reg_read(UC_X86_REG_ESP)
            ret, intensity, point, direction, damager, weapon = struct.unpack('<IfIIII', uc.mem_read(sp, 24))
            self.damage.append((self.entity_index(uc.reg_read(UC_X86_REG_ECX)), intensity, self.read(point, '<3f'),
                                self.read(direction, '<3f'), weapon & 0xFF))
            uc.reg_write(UC_X86_REG_ESP, sp + 4 + 0x14)
            uc.reg_write(UC_X86_REG_EIP, ret)
        self.uc.hook_add(UC_HOOK_CODE, damage, begin=po.OBJECT_DAMAGE, end=po.OBJECT_DAMAGE)

        self.calls = {}

        def trace(uc, address, size, _):
            this = uc.reg_read(UC_X86_REG_ECX)
            arg, = self.read(uc.reg_read(UC_X86_REG_ESP) + 4, '<I')
            two = address in (0x544D50, 0x548680, 0x545980, 0x54A2C0, 0x543890, 0x5E2530, 0x546D00)
            kind = lambda p: 'ped' if p == self.ped else 'object' if p in self.objects else 'building'
            key = f'{TRACED[address]} {kind(this)}' + (f'/{kind(arg)}' if two else '')
            self.calls[key] = self.calls.get(key, 0) + 1
            if not self.tracing:
                return
            values = self.read(this + 0x44, '<6f')
            flags, = self.read(this + 0x1C, '<I')
            other = self.entity_index(arg) if two else ''
            print(TRACED[address], self.entity_index(this), ' '.join(f'{bits(v):08x}' for v in values), f'{flags:08x}',
                  other)
        for address in TRACED:
            self.uc.hook_add(UC_HOOK_CODE, trace, begin=address, end=address)

    def clear_scene(self):
        super().clear_scene()
        self.write(MOVING_LIST, '<2I', 0, 0)

    def add_entity(self, entity, info_slot):
        if entity['info'] and entity['info']['special'] in DOOR_SPECIALS and entity['col']['model']['spheres']:
            # CObject::Init (0x59F944) empties the spheres of a door's collision model.
            col = dict(entity['col'])
            col['name'] = col['name'] + '#door'
            col['model'] = dict(col['model'], spheres=[])
            entity = dict(entity, col=col)
        if entity['info'] is None:
            return super().add_entity(entity, info_slot)
        # ObjectsOracle.add_entity with the original CPhysical::Add instead of its own lists.
        model_id = self.scene_model(entity, info_slot)
        mat = self.alloc(po.collision_models_oracle.matrix_bytes(entity['matrix']))
        address = self.alloc(bytes(po.OBJECT_SIZE))
        self.write(address, '<I', po.OBJECT_VTABLE)
        self.write(address + 0x14, '<I', mat)
        self.write(address + 0x1C, '<I', (1 if entity['uses'] else 0) | 4)
        self.write(address + 0x22, '<h', model_id)
        self.uc.mem_write(address + 0x36, bytes([4 | (4 << 3)]))
        self.write(address + 0x40, '<I', 2)
        self.write(address + 0x8C, '<4f', 1.0, 1.0, 1.0, f32(0.1))
        self.write(address + 0x13C, '<B', 1)  # OBJECT_GAME
        self.write(address + 0x140, '<I', 0x40000)
        self.write(address + 0x158, '<f', -1001.0)
        self.write(address + 0x160, '<I', po.OBJECT_INFOS)
        self.call(po.SET_OBJECT_DATA, model_id, address)
        if entity['info']['special'] == LAMP_POST_SPECIAL:
            # bIsLampPost, which CObject::Init sets from ModelIndices or the sway flags the
            # oracle's model infos lack; the port's host sets it the same way.
            flags, = self.read(address + 0x140, '<I')
            self.write(address + 0x140, '<I', flags | 0x100)
        self.call(PHYSICAL_ADD, ecx=address)
        self.objects[address] = len(self.buildings)
        self.buildings.append(address)
        return address, model_id

    def entity_index(self, pointer):
        if pointer and pointer == getattr(self, 'ped', None):
            return -2
        return self.buildings.index(pointer) if pointer in self.buildings else -1

    def moving_list(self):
        out = []
        node, = self.read(MOVING_LIST, '<I')
        while node:
            entity, node = self.read(node, '<2I')
            out.append(self.entity_index(entity))
        return out

    def move_state(self, address):
        mat, = self.read(address + 0x14, '<I')
        matrix = self.read(mat + 0x30, '<3f') + self.read(mat, '<3f') + self.read(mat + 0x10, '<3f') + \
            self.read(mat + 0x20, '<3f')
        extra = self.read(address + 0xD4, '<f') + self.read(address + 0x74, '<6f')
        fake, = self.read(address + 0xB8, '<B')
        ignored = self.entity_index(self.read(address + 0x128, '<I')[0])
        moving = int(self.read(address + 0xB4, '<I')[0] != 0)
        hexes = lambda values: ' '.join(f'{bits(v):08x}' for v in values)
        return f'{self.object_state(address)} {hexes(matrix + extra)} {fake} {ignored} {moving}'

    def world_frame(self, ped, time_step, time_ms, root, rotation, task_flags, frame_number):
        self.write(base.TIME_STEP, '<f', time_step)
        self.write(base.TIME_MS, '<I', time_ms)
        self.write(base.FRAME_COUNTER, '<I', frame_number)
        self.uc.mem_write(base.SLOW_MOTION, b'\0')
        self.write(ped + 0x558, '<f', rotation)
        self.root_shift = root
        self.task_flags = task_flags
        self.uc.mem_write(STACK, struct.pack('<I', RETURN))
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        self.uc.reg_write(UC_X86_REG_MXCSR, 0x1F80)
        self.uc.emu_start(WORLD_PROCESS_MOVING[0], WORLD_PROCESS_MOVING[1], count=400_000_000)


def prepare(args):
    entities, inputs = load_world(args.content)
    grid = {}
    for index, entity in enumerate(entities):
        cell = (int(entity['centre'][0] // 50), int(entity['centre'][1] // 50))
        grid.setdefault(cell, []).append(index)
    objects = [i for i, e in enumerate(entities) if e['info'] and e['uses'] and e['col']['model']['sphereRadius'] < 12]
    by_kind = {}
    for i in objects:
        by_kind.setdefault(category(entities[i]['info']), []).append(i)
    lamps = [i for i in by_kind.get('uproot', []) if entities[i]['info']['special'] == LAMP_POST_SPECIAL]
    # Swing doors outside the interiors (whose rooms float high above the map).
    swing_doors = [i for i in by_kind.get('door', []) if entities[i]['info']['special'] == 6]
    hanging = [i for i in objects if entities[i]['info']['special'] == 8]
    light = [i for i in by_kind.get('movable', []) if entities[i]['info']['mass'] < 400.0]
    grove = [i for i in objects if math.hypot(entities[i]['centre'][0] - GROVE[0],
                                              entities[i]['centre'][1] - GROVE[1]) < 150]
    oracle = MoveOracle(args.exe)
    oracle.load_surfaces(args.content / 'data')
    oracle.install_physics_hooks()
    oracle.ped_col_model()
    rng = random.Random(0x4D4F5645)
    mark = oracle.top
    totals = {'frames': 0, 'moving_frames': 0, 'objects_moving': 0, 'came_to_rest': 0, 'damage_calls': 0,
              'max_moving': 0, 'door_frames': 0}
    kinds_used = {}
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        for scene in range(args.scenes):
            oracle.top = mark
            oracle.clear_scene()
            pick = scene % 7
            if pick == 0 and lamps:
                target, kind = rng.choice(lamps), 'lamp'
            elif pick == 1 and by_kind.get('uproot'):
                target, kind = rng.choice(by_kind['uproot']), 'uproot'
            elif pick == 2 and light:
                target, kind = rng.choice(light), 'push'
            elif pick == 3 and light:
                target, kind = rng.choice(light), 'drop'
            elif pick == 4 and swing_doors:
                target, kind = rng.choice(swing_doors), 'door'
            elif pick == 5 and light:
                target, kind = rng.choice(light), 'throw'
            elif pick == 6 and hanging:
                target, kind = rng.choice(hanging), 'hang'
            else:
                target, kind = rng.choice(grove or objects), 'grove'
            kinds_used[kind] = kinds_used.get(kind, 0) + 1
            centre = entities[target]['centre']
            cx, cy = int(centre[0] // 50), int(centre[1] // 50)
            chosen = []
            for gx in range(cx - 2, cx + 3):
                for gy in range(cy - 2, cy + 3):
                    for i in grid.get((gx, gy), []):
                        e = entities[i]
                        d = math.hypot(e['centre'][0] - centre[0], e['centre'][1] - centre[1])
                        if d - e['col']['model']['sphereRadius'] < args.radius:
                            chosen.append(i)
            chosen.sort()
            if len(chosen) > args.max_entities:
                near = sorted(chosen, key=lambda i: math.hypot(entities[i]['centre'][0] - centre[0],
                                                               entities[i]['centre'][1] - centre[1]))
                chosen = sorted(near[:args.max_entities])
            slots = {}
            lines = []
            target_address = None
            for i in chosen:
                e = entities[i]
                slot = -1
                if e['info']:
                    key = info_text(e['info'])
                    if key not in slots:
                        slots[key] = len(slots)
                        oracle.uc.mem_write(po.OBJECT_INFOS + 0x50 * slots[key], info_bytes(e['info']))
                    slot = slots[key]
                address, model_id = oracle.add_entity(e, slot)
                if i == target:
                    target_address = address
                m = ' '.join(f'{bits(v):08x}' for row in e['matrix'] for v in row)
                if e['info']:
                    door = e['info']['special'] in DOOR_SPECIALS and e['col']['model']['spheres']
                    name = e['col']['name'] + ('#door' if door else '')
                    lines.append(f"object {e['col']['file']} {name} {model_id} {int(e['uses'])} {m} "
                                 f"info {info_text(e['info'])} state {oracle.move_state(address)}")
                else:
                    lines.append(f"building {e['col']['file']} {e['col']['name']} {int(e['uses'])} {m}")
            te = entities[target]
            tm = te['col']['model']
            top = max(transform(te['matrix'], (x, y, tm['boxMax'][2]))[2]
                      for x in (tm['boxMin'][0], tm['boxMax'][0]) for y in (tm['boxMin'][1], tm['boxMax'][1]))
            angle = rng.uniform(-math.pi, math.pi)
            if kind == 'door':
                # In front of or behind the door, walking at it.
                fx, fy = te['matrix'][1][0], te['matrix'][1][1]
                side = rng.choice([-1.0, 1.0]) * rng.uniform(1.2, 2.5)
                angle = math.atan2(fy * side, fx * side)
                distance = abs(side)
            elif kind == 'push':
                distance = rng.uniform(0.8, 1.8) + tm['sphereRadius'] * 0.5
            elif kind == 'throw':
                distance = rng.uniform(2.0, 4.0) + tm['sphereRadius']
            else:
                distance = rng.uniform(1.0, 3.0) + tm['sphereRadius'] * 0.6
            start = (f32(centre[0] + distance * math.cos(angle)), f32(centre[1] + distance * math.sin(angle)),
                     f32(max(top, centre[2]) + rng.uniform(0.5, 1.5)))
            aim = 0.1 if kind in ('door', 'push') else 0.25
            heading = f32(math.atan2(-(centre[0] - start[0]), centre[1] - start[1]) + rng.uniform(-aim, aim))
            ped_type = rng.choice([0, 0, 0, 7])
            ped = oracle.create_ped(ped_type, start, heading)
            if ped_type not in (0, 1):
                oracle.write(ped + 0x534, '<i', rng.choice([1, 4, 4]))
            move_state, = oracle.read(ped + 0x534, '<i')
            oracle.call(PHYSICAL_ADD, ecx=ped)
            oracle.call(ADD_TO_MOVING_LIST, ecx=ped)
            dyn = []
            if kind in ('drop', 'lamp', 'uproot', 'throw', 'hang') and target_address is not None:
                # Knock the object loose as a car or an explosion would: lift (drop and throw),
                # make it non-static with a speed and a spin; it starts in the moving list.
                lift = f32(rng.uniform(0.5, 3.0) if kind == 'drop' else rng.uniform(1.0, 2.0) if kind == 'throw'
                           else 0.0)
                mat, = oracle.read(target_address + 0x14, '<I')
                z, = oracle.read(mat + 0x38, '<f')
                oracle.write(mat + 0x38, '<f', f32(z + lift))
                flags, = oracle.read(target_address + 0x1C, '<I')
                oracle.write(target_address + 0x1C, '<I', flags & ~4)
                if kind == 'throw':
                    to = math.atan2(start[1] - centre[1], start[0] - centre[0])
                    v = rng.uniform(0.08, 0.2)
                    move = (f32(v * math.cos(to)), f32(v * math.sin(to)), f32(rng.uniform(0.0, 0.06)))
                elif kind == 'drop':
                    move = tuple(f32(rng.uniform(-0.06, 0.06)) for _ in range(2)) + (f32(rng.uniform(-0.02, 0.08)),)
                else:
                    move = tuple(f32(rng.uniform(-0.03, 0.03)) for _ in range(2)) + (f32(rng.uniform(0.0, 0.03)),)
                spin = 0.05 if kind in ('drop', 'throw') else 0.03
                turn = tuple(f32(rng.uniform(-spin, spin)) for _ in range(3))
                oracle.write(target_address + 0x44, '<3f', *move)
                oracle.write(target_address + 0x50, '<3f', *turn)
                oracle.call(ADD_TO_MOVING_LIST, ecx=target_address)
                dyn.append(f"drop {oracle.objects[target_address]} {bits(lift):08x} " +
                           ' '.join(f'{bits(v):08x}' for v in move + turn))
            initial = {a: oracle.move_state(a) for a in oracle.objects}
            out.write(f'scene {scene} {len(lines)} {ped_type} {move_state} {kind}\n')
            for line in lines:
                out.write(line + '\n')
            out.write('ped ' + oracle.ped_state(ped) + '\n')
            for line in dyn:
                out.write(line + '\n')
            base_step = rng.choice([1.0, 1.0, 1.0, 0.5, 1.6666666, 2.5])
            time_ms = rng.randrange(0, 1 << 30)
            speed = turn = 0.0
            for frame in range(args.frames):
                if frame % 40 == 0:
                    speed = rng.choice([0.09, 0.14, 0.25, 0.4]) if frame < 120 else rng.choice([0.0, 0.0, 0.09])
                    turn = rng.uniform(-0.03, 0.03)
                time_step = f32(base_step * (rng.uniform(0.8, 1.2) if frame % 7 == 3 else 1.0))
                heading = f32(heading + turn * time_step)
                if heading > math.pi:
                    heading = f32(heading - 2 * math.pi)
                elif heading < -math.pi:
                    heading = f32(heading + 2 * math.pi)
                distance = f32(speed * time_step)
                root = (f32(-math.sin(heading) * distance), f32(math.cos(heading) * distance))
                time_ms = (time_ms + int(time_step * 20)) & 0xFFFFFFFF
                oracle.damage = []
                oracle.tracing = args.trace == f'{scene}:{frame}'
                oracle.world_frame(ped, time_step, time_ms, root, heading, (0, 0), frame)
                changed = []
                moving_now = 0
                for address, index in oracle.objects.items():
                    now = oracle.move_state(address)
                    if now != initial[address]:
                        changed.append(f'{index} {now}')
                    if not oracle.read(address + 0x1C, '<I')[0] & 4:
                        moving_now += 1
                events = [f'{e} {bits(i):08x} ' + ' '.join(f'{bits(v):08x}' for v in p + d) + f' {w}'
                          for e, i, p, d, w in oracle.damage]
                listing = oracle.moving_list()
                totals['frames'] += 1
                totals['moving_frames'] += len(listing) > 1
                totals['max_moving'] = max(totals['max_moving'], len(listing) - 1)
                totals['damage_calls'] += len(events)
                totals['door_frames'] += kind == 'door' and len(listing) > 1
                out.write(f'step {bits(time_step):08x} {time_ms} {bits(root[0]):08x} {bits(root[1]):08x} '
                          f'{bits(heading):08x} 0 0 = {oracle.ped_state(ped)} ; {len(changed)} ' +
                          ' '.join(f'| {c}' for c in changed) + f' ; {len(events)} ' +
                          ' '.join(f'| {e}' for e in events) + ' ; ' + ' '.join(map(str, listing)) + '\n')
            moved = [a for a in oracle.objects if oracle.move_state(a) != initial[a] and
                     oracle.read(a + 0x14, '<I')[0] and oracle.read(oracle.read(a + 0x14, '<I')[0] + 0x30, '<3f') !=
                     tuple(f32(v) for v in entities[chosen[oracle.objects[a]]]['matrix'][3])]
            totals['objects_moving'] += len(moved)
            totals['came_to_rest'] += sum(1 for a in moved if oracle.read(a + 0x1C, '<I')[0] & 4)
            if args.verbose:
                print(f'scene {scene} {kind}: {len(moved)} moved, list {oracle.moving_list()}', flush=True)
    identity = dict(totals, routine_calls=dict(sorted(oracle.calls.items())), executable_sha256=base.EXE_HASH, unicorn_version=UNICORN_VERSION, scenes=args.scenes,
                    target_kinds=kinds_used,
                    inputs_sha256={p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in inputs[:4]},
                    fixture_sha256=hashlib.sha256(args.output.read_bytes()).hexdigest(),
                    method='Unicorn x86, x87 PC=24; original CWorld::Process moving-list loops (0x5685A1..0x5689D2) '
                           'with CPed/CObject::ProcessControl, ProcessCollision, ProcessShift, RemoveAndAdd and '
                           'every routine they reach; audio, stats, rand, glass, ObjectDamage, sparks, buoyancy, '
                           'UpdateAnim and pools replaced')
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f"{args.scenes} scenes, {totals['frames']} frames, {totals['moving_frames']} with moving objects "
          f"(max {totals['max_moving']}), {totals['objects_moving']} objects moved, {totals['came_to_rest']} came to "
          f"rest, {totals['door_frames']} door frames, {totals['damage_calls']} ObjectDamage calls, kinds {kinds_used}")
    if args.verbose:
        for key, count in sorted(oracle.calls.items()):
            print(f'  {key}: {count}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--scenes', type=int, default=70)
    parser.add_argument('--frames', type=int, default=160)
    parser.add_argument('--radius', type=float, default=16.0)
    parser.add_argument('--max-entities', type=int, default=120)
    parser.add_argument('--verbose', action='store_true')
    parser.add_argument('--trace', default='', help='scene:frame whose object routines are printed')
    prepare(parser.parse_args())
