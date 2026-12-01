"""Run the 1.0 US weapon particle code in Unicorn and write a fixture for
tests/weapon_fx_comparison.cpp (docs/notes/weapon-fx.ru.md).

Executes as original code: Fx_c::AddBulletImpact (0x49F3D0) with SurfaceInfos_c::GetBulletFx,
Fx_c::AddSparks and Fx_c::AddWood; Fx_c::AddWood (0x49EE10) alone; Fx_c::TriggerGunshot
(0x4A0DE0) with the CMatrix multiply 0x59C810; Fx_c::CreateMatFromVec (0x49E950) with
RwV3dNormalize and RwMatrixUpdate; and the block of CWeapon::FireInstantHit that decides on the
point light and TriggerGunshot (0x740C55..0x740CFC / 0x740E3A); and CShadows::
AffectColourWithLighting (0x707850), the colour of the blood stains. The stubs of the vehicle FX
oracle record FxSystem_c::AddParticle and rand; CreateFxSystem, PlayAndKill, CopyParentMatrix and
FxManager_c::FxRwMatrixCreate / Destroy are recorded here. RenderWare's vector module (the sqrt
tables of RwV3dNormalize) is built by its own open (0x7EDE90). g_surfaceInfos is loaded by the
executable's own loaders from the user's data/surface.dat and data/surfinfo.dat. Only generated
data is written; no executable bytes. Needs unicorn and capstone.

Usage: python tools/prepare_weapon_fx_oracle.py <gta_sa.exe> <data dir> <fixture.txt> [--seed N]
"""
import argparse
from pathlib import Path
import random
import struct

import prepare_ped_physics_oracle as ped
import prepare_vehicle_fx_oracle as vfx
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EBX, UC_X86_REG_ESP

IMPACT, WOOD, GUNSHOT, MATFROMVEC = 0x49F3D0, 0x49EE10, 0x4A0DE0, 0x49E950
SWITCH_FROM, SWITCH_LIGHT, SWITCH_SKIP = 0x740C55, 0x740CFC, 0x740E3A
RIFLE_COUNTER = 0xC8A80C
FX = 0xA9AE00
ENTITY, ENTITY_MATRIX, RWOBJ, FRAME = 0x5500000, 0x5501000, 0x5502000, 0x5503000
POINT, NORMAL, MATRIX_OUT, INFO, CREATED = 0x5508000, 0x5508100, 0x5508200, 0x5508400, 0x5509000
ALLOC_STUB = 0x5509800
RSQRT_MODULE = 0x400
TABLES = 0x6000000
SWITCH_ESP = 0x20D0000
hx = vfx.hx
f32 = vfx.f32


class Oracle(vfx.Oracle):
    def __init__(self, executable, data):
        super().__init__(executable, data)
        extra = {
            0x4A9BE0: self.create_system,
            0x4AA3D0: lambda uc: (self.events.append('K'), self.ret(uc, 0, 0)),
            0x4AA890: lambda uc: (self.events.append('M'), self.ret(uc, 0, 0)),
            0x4A9440: self.matrix_create,
            0x4A9460: lambda uc: (self.events.append(f'D {int(self.arg(uc, 0) == CREATED)}'), self.ret(uc, 0, 4)),
            ALLOC_STUB: self.table_alloc,
        }
        for address, stub in extra.items():
            hooked = address in self.stubs
            self.stubs[address] = stub
            if not hooked:
                self.uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, _: self.stubs[a](uc), begin=address, end=address)
        self.uc.mem_write(ALLOC_STUB, bytes([0xC3]))
        # RenderWare's vector module in the engine the vehicle oracle points 0xC97B24 at, built by
        # its own open as the break objects oracle does; its RwMalloc hands out memory at TABLES.
        engine, = self.read(0xC97B24, '<I')
        self.table_top = TABLES
        self.write(0xC97934, '<I', RSQRT_MODULE)
        self.write(engine + 0x134, '<I', ALLOC_STUB)
        self.write(0x20F0000, '<III', ped.RETURN, 0, RSQRT_MODULE)
        self.uc.reg_write(UC_X86_REG_ESP, 0x20F0000)
        # The vector module's tables are built by its plugin constructor in RwEngineStart
        # (0x7F2E70), after the Direct3D device exists (created without FPU_PRESERVE): FPCW 0x7F.
        self.uc.reg_write(ped.UC_X86_REG_FPCW, 0x7F)
        self.uc.emu_start(0x7EDE90, ped.RETURN, count=2000000)
        self.switch_end = None

        def stop(uc, address, size, _):
            self.switch_end = address
            uc.emu_stop()
        for address in (SWITCH_LIGHT, SWITCH_SKIP):
            self.uc.hook_add(UC_HOOK_CODE, stop, begin=address, end=address)

    def table_alloc(self, uc):
        size = (self.arg(uc, 0) + 15) & ~15
        address = self.table_top
        self.uc.mem_write(address, bytes(size))
        self.table_top += size
        self.ret(uc, address, 0)

    def create_system(self, uc):
        name = self.cstring(self.arg(uc, 0))
        point = self.vec(self.arg(uc, 1))
        parent = self.arg(uc, 2)
        if parent == FRAME + 0x10:
            where = 'E'
        elif parent == CREATED:
            where = 'W ' + ' '.join(hx(v) for v in self.read(CREATED, '<16f'))
        else:
            where = f'? {parent:x}'
        self.events.append(f'C {name} ' + ' '.join(hx(v) for v in point) + f' {where} {self.arg(uc, 3) & 0xFF}')
        self.ret(uc, vfx.OVERHEAT if self.c['createOk'] else 0, 0x10)

    def matrix_create(self, uc):
        self.uc.mem_write(CREATED, bytes(0x40))
        self.events.append('N')
        self.ret(uc, CREATED, 0)

    def write_entity(self, m, has_rw):
        self.uc.mem_write(ENTITY, bytes(0x200))
        self.write(ENTITY + 0x14, '<I', ENTITY_MATRIX)
        self.uc.mem_write(ENTITY_MATRIX, bytes(0x48))
        for k in range(4):
            self.write(ENTITY_MATRIX + 0x10 * k, '<3f', *m[k])
        self.write(ENTITY + 0x18, '<I', RWOBJ if has_rw else 0)
        self.write(RWOBJ + 4, '<I', FRAME)

    def run_switch(self, weapon, loop_start, loop_end, counter, muzzle):
        self.uc.mem_write(SWITCH_ESP, bytes(0x400))
        self.write(SWITCH_ESP + 0x1D4, '<B', muzzle)
        self.write(SWITCH_ESP + 0x50, '<I', INFO + 0x100)
        self.write(INFO + 0x100, '<I', weapon)
        self.write(INFO + 0x40, '<2f', loop_start, loop_end)
        self.write(RIFLE_COUNTER, '<B', counter)
        self.uc.reg_write(UC_X86_REG_ESP, SWITCH_ESP)
        self.uc.reg_write(UC_X86_REG_EBX, INFO)
        self.uc.reg_write(ped.UC_X86_REG_FPCW, 0x7F)
        self.switch_end = None
        self.uc.emu_start(SWITCH_FROM, 0xFFFFFFFF, count=100_000)
        if self.switch_end is None:
            raise RuntimeError('the gunshot switch did not finish')
        return int(self.switch_end == SWITCH_LIGHT), self.read(RIFLE_COUNTER, '<B')[0]


def unit(rng):
    while True:
        v = [rng.uniform(-1, 1) for _ in range(3)]
        n = sum(x * x for x in v) ** 0.5
        if n > 0.1:
            return [f32(x / n) for x in v]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('data', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--seed', type=int, default=20261117)
    parser.add_argument('--cases', type=int, default=3000)
    args = parser.parse_args()
    oracle = Oracle(args.exe, args.data)
    # Every surface, and those with a bullet effect again so that each kind is reached often.
    surfaces = list(range(0, 179))
    surfaces += [s for s in range(179) if oracle.call(0x55E670, s, ecx=ped.SURFACE_INFOS) != 0] * 4
    rng = random.Random(args.seed)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    counts = {}
    with args.fixture.open('w', newline='\n') as out:
        out.write(f'# weapon fx oracle: exe sha256 {ped.EXE_HASH}, unicorn {UNICORN_VERSION}, seed {args.seed}\n')
        index = 0
        for kind in ('impact', 'wood', 'gunshot', 'matrix', 'switch', 'shadowlight'):
            for _ in range(args.cases):
                index += 1
                point = [f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-3000, 3000)), f32(rng.uniform(0, 200))]
                # The camera near the point, around the 25 m and 150 m limits, or anywhere.
                r = rng.choice([rng.uniform(0, 30), rng.uniform(20, 30), rng.uniform(140, 160), rng.uniform(0, 400),
                                25.0, 150.0])
                d = unit(rng)
                camera = [f32(point[i] + d[i] * r) for i in range(3)]
                c = {'camera': camera, 'time': rng.randrange(30000, 1 << 31), 'frame': rng.randrange(1 << 20),
                     'timeStep': f32(rng.choice([1.0, 0.5, rng.uniform(0.2, 3.0)])), 'wet': 0.0, 'rain': 0.0, 'area': 0,
                     'quality': rng.choice([0, 1, 2, 3]), 'dnBalance': 0.0, 'exhaustSet': 0, 'exhaustFactor': 0.0,
                     'createOk': int(rng.random() < 0.8), 'playerVehicle': 0, 'water': 0, 'level': 0.0,
                     'visible': 0, 'camNoRain': 0, 'playerNoRain': 0}
                oracle.begin(c, index)
                head = [kind, *(hx(v) for v in camera), c['frame'], hx(c['timeStep'])]
                if kind == 'impact':
                    normal = unit(rng)
                    surface = rng.choice(surfaces)
                    amount = rng.choice([1, 2, 4, 7, 8, 9, 16, rng.randrange(0, 20)])
                    bright = f32(rng.choice([0.0, 0.5, 1.0, rng.uniform(0, 1.2)]))
                    oracle.write(POINT, '<3f', *point)
                    oracle.write(NORMAL, '<3f', *normal)
                    oracle.call(IMPACT, POINT, NORMAL, surface, amount, struct.unpack('<I', struct.pack('<f', bright))[0],
                                ecx=FX)
                    head += [*(hx(v) for v in point), *(hx(v) for v in normal), surface, amount, hx(bright)]
                elif kind == 'wood':
                    normal = unit(rng)
                    amount = rng.choice([0, 1, 2, 4, rng.randrange(0, 12)])
                    bright = f32(rng.choice([1.0, rng.uniform(0, 1.2)]))
                    oracle.write(POINT, '<3f', *point)
                    oracle.write(NORMAL, '<3f', *normal)
                    oracle.call(WOOD, POINT, NORMAL, amount, struct.unpack('<I', struct.pack('<f', bright))[0], ecx=FX)
                    head += [*(hx(v) for v in point), *(hx(v) for v in normal), amount, hx(bright)]
                elif kind == 'gunshot':
                    direction = [f32(v * rng.choice([1.0, 0.3, 5.0])) for v in unit(rng)]
                    entity = rng.random() < 0.6
                    has_rw = int(rng.random() < 0.85)
                    flash = int(rng.random() < 0.5)
                    m = [unit(rng), unit(rng), unit(rng), [f32(point[i] + rng.uniform(-1.5, 1.5)) for i in range(3)]]
                    oracle.write_entity(m, has_rw)
                    oracle.write(POINT, '<3f', *point)
                    oracle.write(NORMAL, '<3f', *direction)
                    oracle.call(GUNSHOT, ENTITY if entity else 0, POINT, NORMAL, flash, ecx=FX)
                    head += [*(hx(v) for v in point), *(hx(v) for v in direction), int(entity), has_rw, flash,
                             *(hx(v) for row in m for v in row), c['createOk']]
                elif kind == 'matrix':
                    direction = [f32(v * rng.choice([1.0, 0.01, 7.0, 300.0])) for v in unit(rng)]
                    if rng.random() < 0.05:
                        direction = [0.0, 0.0, f32(rng.choice([1.0, -2.0]))]
                    oracle.uc.mem_write(MATRIX_OUT, bytes(0x40))
                    oracle.write(POINT, '<3f', *point)
                    oracle.write(NORMAL, '<3f', *direction)
                    oracle.call(MATFROMVEC, MATRIX_OUT, POINT, NORMAL, ecx=FX)
                    oracle.events.append('X ' + ' '.join(hx(v) for v in oracle.read(MATRIX_OUT, '<16f')) +
                                         f' {oracle.read(MATRIX_OUT + 0xC, "<I")[0]}')
                    head += [*(hx(v) for v in point), *(hx(v) for v in direction)]
                elif kind == 'shadowlight':
                    # CShadows::AffectColourWithLighting (0x707850, cdecl), the stains' colour.
                    dn = f32(rng.choice([0.0, 1.0, 0.5, rng.uniform(0, 1)]))
                    oracle.write(0x8D12C0, '<f', dn)
                    typ = rng.choice([0, 1, 2, 3, rng.randrange(256)])
                    lighting = rng.randrange(256)
                    rgb = [rng.choice([0, 255, 200, rng.randrange(256)]) for _ in range(3)]
                    oracle.uc.mem_write(POINT, bytes(4))
                    oracle.call(0x707850, typ, lighting, *rgb, POINT, POINT + 1, POINT + 2)
                    oracle.events.append('A ' + ' '.join(str(v) for v in oracle.read(POINT, '<3B')))
                    head += [hx(dn), typ, lighting, *rgb]
                else:
                    weapon = rng.choice(list(range(0, 47)) + list(range(22, 39)) * 3)
                    start = f32(rng.uniform(0, 1.0))
                    length = rng.choice([0.0, 1 / 30, 1.5 / 30, 50 / 900, 49.99 / 900, 0.05, 0.06, rng.uniform(0, 0.2)])
                    end = f32(start + length)
                    counter = rng.randrange(256)
                    muzzle = int(rng.random() < 0.85)
                    light, after = oracle.run_switch(weapon, start, end, counter, muzzle)
                    oracle.events.append(f'L {light} {after}')
                    head += [weapon, hx(start), hx(end), counter, muzzle]
                out.write(' '.join(str(t) for t in head) + ' = ' + ' '.join(str(r) for r in oracle.rands) + ' | ' +
                          ' ; '.join(oracle.events) + '\n')
                counts[kind] = counts.get(kind, 0) + 1
    print(f'weapon fx oracle: {sum(counts.values())} cases -> {args.fixture}')


if __name__ == '__main__':
    main()
