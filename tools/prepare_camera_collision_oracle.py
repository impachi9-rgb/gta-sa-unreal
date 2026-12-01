"""Run the camera cone cast of the player's gta_sa.exe 1.0 US in Unicorn over the player's
own map: CCollision::BuildCacheOfCameraCollision (0x41AC40) and
CCollision::CameraConeCastVsWorldCollision (0x41B000) with every routine they call.

Usage: prepare_camera_collision_oracle.py <exe> <content> <fixture>
The world is the one of prepare_world_lines_oracle.py (every non-LOD IPL placement with a
COL2/COL3 model; CBuildings, CDummyObjects and some CObjects, sector lists filled by the
original CEntity::Add / CPhysical::Add). Only generated fixture lines are written; no
executable bytes or game data.
Needs unicorn and capstone; the portable C++ build does not depend on either package.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import struct

from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP

import prepare_world_lines_oracle as lines
from prepare_world_lines_oracle import bits, f32, hexes

BUILD_CACHE = 0x41AC40
CONE_CAST = 0x41B000
GET_PRINCIPLE_AXIS = 0x4156D0
FIND_PLAYER_PED = 0x56E210
FIND_PLAYER_VEHICLE = 0x56E0D0
FIND_TASK_BY_TYPE = 0x681740
COL_CACHE = 0x9655CC            # gpColCache
COL_CACHE_COUNT = 0x9655D8      # gColCacheNumEntries
SECTOR_BOUNDS = 0x965590        # gnTop, gnRight, gnBottom, gnLeft
LAST_RADIUS = 0xB6EC6C          # gLastRadiusUsedInCollisionPreventionOfCamera
CAM_COLLIDE_WITH = 0x8A5B14     # bCamCollideWithVehicles, Objects, Buildings
THE_CAMERA = 0xB6F028
EXTRA_COUNT = THE_CAMERA + 0xC48
EXTRA_ENTITIES = THE_CAMERA + 0xC4C
GROVE = ((2380.0, 2560.0), (-1760.0, -1600.0))
SENTINEL = 0x7FC0DEAD


def stub(emulator, address, value, pops=0):
    """Returns value from address, popping pops dword arguments (stdcall/thiscall)."""
    def hook(uc, _address, _size, _):
        sp = uc.reg_read(UC_X86_REG_ESP)
        uc.reg_write(UC_X86_REG_EAX, value)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + 4 * pops)
        uc.reg_write(UC_X86_REG_EIP, struct.unpack('<I', uc.mem_read(sp, 4))[0])
    emulator.uc.hook_add(UC_HOOK_CODE, hook, begin=address, end=address)


class Cases:
    def __init__(self, world, rng, out):
        self.w, self.e, self.rng, self.out = world, world.e, rng, out
        self.solid = [entity for entity in world.entities
                      if entity['col']['model']['triangles'] or entity['col']['model']['spheres']
                      or entity['col']['model']['boxes']]
        (x0, x1), (y0, y1) = GROVE
        self.grove = [entity for entity in self.solid
                      if x0 <= entity['matrix'][3][0] <= x1 and y0 <= entity['matrix'][3][1] <= y1]
        self.objects = [entity for entity in self.solid if entity['kind'] == 'O']
        self.counts = {}

    def near(self, entity, margin):
        m = entity['col']['model']
        local = [self.rng.uniform(m['boxMin'][i] - margin, m['boxMax'][i] + margin) for i in range(3)]
        r = entity['matrix']
        return tuple(f32(r[0][i] * local[0] + r[1][i] * local[1] + r[2][i] * local[2] + r[3][i]) for i in range(3))

    def pair(self):
        """A look-at point and a camera point, as the follow camera places them."""
        rng = self.rng
        chance = rng.random()
        if chance < 0.04:
            look = (f32(rng.uniform(-3100, 3100)), f32(rng.uniform(-3100, 3100)), f32(rng.uniform(-20, 200)))
            return 'map', look, self.away(look), None
        group = 'grove' if chance < 0.45 else 'object' if chance < 0.6 else 'map'
        pool = self.grove if group == 'grove' else self.objects if group == 'object' else self.solid
        entity = rng.choice(pool)
        look = self.near(entity, rng.choice((0.5, 2.0, 4.0)))
        if rng.random() < 0.25:
            # Through the same entity: the camera on its far side.
            camera = self.near(entity, 1.0)
            if sum((camera[i] - look[i]) ** 2 for i in range(3)) > 15 ** 2:
                camera = self.away(look)
            return group, look, camera, entity
        return group, look, self.away(look), entity

    def away(self, look):
        rng = self.rng
        distance = rng.choice((rng.uniform(0.2, 2.0), rng.uniform(1.4, 6.0), rng.uniform(1.4, 6.0), rng.uniform(5, 12)))
        theta, phi = rng.uniform(-math.pi, math.pi), rng.uniform(-0.8, 1.3)
        if rng.random() < 0.02:
            return look
        direction = (math.cos(phi) * math.cos(theta), math.cos(phi) * math.sin(theta), math.sin(phi))
        return tuple(f32(look[i] + direction[i] * distance) for i in range(3))

    def run(self, count):
        e, rng, w = self.e, self.rng, self.w
        for index in range(count):
            group, look, camera, entity = self.pair()
            distance = math.sqrt(sum((camera[i] - look[i]) ** 2 for i in range(3)))
            if rng.random() < 0.8:
                radius = f32(min(max(distance * 0.65 * 0.2939, 0.65), rng.choice((1.0, 1.5, 3.0))))
            else:
                radius = f32(rng.uniform(0.05, 2.0))
            if rng.random() < 0.7 and distance > 0:
                minimum = f32(rng.choice((0.3, 0.18)) / distance)
            else:
                minimum = f32(rng.uniform(0.0, 0.95))
            ignore = 0
            if rng.random() < 0.15:
                ignore = (entity or rng.choice(w.entities))['address']
            extra = []
            if rng.random() < 0.12:
                extra = [(entity or rng.choice(w.entities))['address']]
                if rng.random() < 0.4:
                    extra.append(rng.choice(self.objects or w.entities)['address'])
            colvars = rng.randrange(20)
            flags = [1, 1, 1] if rng.random() < 0.85 else [int(rng.random() < 0.5) for _ in range(3)]
            e.write(lines.IGNORE_ENTITY, '<I', ignore)
            e.write(lines.CUR_CAM_COL_VARS, '<B', colvars)
            e.write(CAM_COLLIDE_WITH, '<3B', *flags)
            e.write(EXTRA_COUNT, '<i', len(extra))
            e.write(EXTRA_ENTITIES, '<2I', *(extra + [0, 0])[:2])
            a = e.alloc(struct.pack('<4f4B', *look, radius, 0, 0, 0xFF, 0))
            b = e.alloc(struct.pack('<4f4B', *camera, radius, 0, 0, 0xFF, 0))
            state = (f"{group} {w.entity_index(ignore)} {colvars} {''.join(map(str, flags))} "
                     f"{','.join(str(w.entity_index(x)) for x in extra) or '-'} "
                     f"{hexes(look + (radius,) + camera + (minimum,))}")

            # The cache on its own, in a heap buffer.
            cache = e.alloc(bytes(16 * 100))
            e.write(COL_CACHE, '<I', cache)
            built = e.call(BUILD_CACHE, a, b) & 0xFF
            entries, = e.read(COL_CACHE_COUNT, '<i')
            top, right, bottom, left = e.read(SECTOR_BOUNDS, '<4i')
            items = []
            for i in range(entries):
                kind, owner, tri, sph, box = e.read(cache + 16 * i, '<B3xI3H2x')
                item = {1: tri, 2: sph, 3: box}.get(kind, 0)
                items.append(f'{kind}:{w.entity_index(owner)}:{item}')
            self.out.write(f"build {state} = {built} {left} {bottom} {right} {top} {entries} {' '.join(items)}\n"
                           .rstrip() + '\n')

            # The cone cast as CCamera::ConeCastCollisionResolve calls it.
            result = e.alloc(struct.pack('<I', SENTINEL))
            e.write(LAST_RADIUS, '<I', SENTINEL)
            hit = e.call(CONE_CAST, a, b, result, bits(minimum)) & 0xFF
            got, = e.read(result, '<I')
            last, = e.read(LAST_RADIUS, '<I')
            self.out.write(f'cone {state} = {hit} {got:08x} {last:08x}\n')
            key = f'{group} {"hit" if hit else "miss"}'
            self.counts[key] = self.counts.get(key, 0) + 1
            e.top = w.scratch
            if index % 500 == 0:
                print(f'{index}/{count}', flush=True)


def prepare(args):
    rng = random.Random(0x43414D43)
    e = lines.Emulator(args.exe)
    entities, inputs = lines.load_world(args.content, rng)
    ped = e.alloc(bytes(0x800))
    e.write(ped + 0x47C, '<I', e.alloc(bytes(0x400)))
    # FindPlayerPed / FindPlayerVehicle (cdecl) and CTaskManager::FindTaskByType (thiscall,
    # one argument): a player on foot without an enter-car task.
    stub(e, FIND_PLAYER_PED, ped)
    stub(e, FIND_PLAYER_VEHICLE, 0)
    stub(e, FIND_TASK_BY_TYPE, 0, pops=1)
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        world = lines.World(e, entities, out)
        cases = Cases(world, rng, out)
        cases.run(args.cases)
        # CCollision::GetPrincipleAxis (0x4156D0) on normals with ties between components, one
        # float apart, signed zeros and NaN: the cases a map hardly ever has.
        half = struct.unpack('<f', struct.pack('<I', 0x3F000000))[0]
        values = [0.0, -0.0, half, -half, struct.unpack('<f', struct.pack('<I', 0x3F000001))[0],
                  struct.unpack('<f', struct.pack('<I', 0x3EFFFFFF))[0], 1.0, float('nan')]
        normal = e.alloc(bytes(12))
        for x in values:
            for y in values:
                for z in values:
                    e.write(normal, '<3f', x, y, z)
                    axis = e.call(GET_PRINCIPLE_AXIS, normal)
                    out.write(f'axis {hexes((x, y, z))} = {axis}\n')
    identity = {'executable_sha256': lines.EXE_HASH, 'unicorn_version': UNICORN_VERSION,
                'entities': len(entities), 'grove_entities': len(cases.grove), 'cases': cases.counts,
                'input_sha256': {str(p): hashlib.sha256(p.read_bytes()).hexdigest() for p in inputs},
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original BuildCacheOfCameraCollision and '
                          'CameraConeCastVsWorldCollision with every routine they call; world built as in '
                          'prepare_world_lines_oracle.py; FindPlayerPed/FindPlayerVehicle/FindTaskByType '
                          'stubbed (player on foot, no task)'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{len(entities)} entities, {len(cases.grove)} in Grove Street, {cases.counts}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--cases', type=int, default=6000)
    prepare(parser.parse_args())
