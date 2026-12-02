"""Run the 1.0 US vehicle particle and skidmark code in Unicorn and write a fixture for
tests/vehicle_fx_comparison.cpp (docs/notes/vehicle-fx.ru.md).

Executes as original code: CSkidmarks::RegisterOne (0x720930), Update (0x7205C0) and Render
(0x720640, up to RwIm3DTransform); CVehicle::AddSingleWheelParticles (0x6DE880) with
AddWheelDirtAndWater, the Fx_c wheel emitters, Fx_c::AddSparks, FindWheelWidth and the
surface queries; AddExhaustParticles (0x6DE240); AddDamagedVehicleParticles (0x6D2A80);
AddWaterSplashParticles (0x6DDF60) on a generated collision model; CAutomobile::PreRender from
the forward speed to AddDamagedVehicleParticles (0x6AADCF..0x6AB350); and CBike::PreRender's
wheel loop (0x6BD1E2..0x6BD39F) with CBike's FindWheelWidth slot (0x6B8940), and CBmx::PreRender's
(0x6C0962..0x6C0B10) with CBmx's (0x6C0550).
Stubs that record their arguments: rand, FxSystem_c::AddParticle (which takes one rand),
CreateFxSystem / Play / Kill / SetConstTime / SetVelAdd, CAudioEngine::ReportCollision,
CCamera::IsSphereVisible, CWaterLevel::GetWaterLevel, FindPlayerPed /
FindPlayerVehicle, CCullZones::CamNoRain / PlayerNoRain, MakeDirty, CBike::CalculateLeanMatrix and
the RenderWare calls. g_surfaceInfos is loaded by the executable's own loaders from the user's
data/surface.dat and data/surfinfo.dat. Only generated data is written; no executable bytes.
Needs unicorn and capstone.

Usage: python tools/prepare_vehicle_fx_oracle.py <gta_sa.exe> <data dir> <fixture.txt> [--seed N]
"""
import argparse
from pathlib import Path
import random
import struct

import prepare_ped_physics_oracle as ped
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESI, UC_X86_REG_ESP

REGISTER, UPDATE, RENDER = 0x720930, 0x7205C0, 0x720640
WHEEL, EXHAUST, DAMAGED, RAIN = 0x6DE880, 0x6DE240, 0x6D2A80, 0x6DDF60
PRERENDER_FROM, PRERENDER_TO = 0x6AADCF, 0x6AB350
BIKE_WHEELS_FROM, BIKE_WHEELS_TO = 0x6BD1E2, 0x6BD39F
BMX_WHEELS_FROM, BMX_WHEELS_TO = 0x6C0962, 0x6C0B10
AUTOMOBILE_WHEEL_WIDTH, BIKE_WHEEL_WIDTH, BMX_WHEEL_WIDTH = 0x6A6090, 0x6B8940, 0x6C0550
MARKS = 0xC79AA8
MARK_FMT = '<48f16f16f5IhBB'
FX = 0xA9AE00
VEH, MATRIX, HANDLING, MODELINFO, STRUC, VTABLE = 0x5100000, 0x5101000, 0x5102000, 0x5103000, 0x5104000, 0x5105000
RWOBJ, FRAME, POINT, SYSTEMS, OVERHEAT = 0x5106000, 0x5107000, 0x5108000, 0x5200000, 0x5300000
PLAYER_PED, OTHER_PED, PLAYER_CAR, DEVICE = 0x5400000, 0x5401000, 0x5402000, 0x5403000
COLMODEL, COLDATA, COLVERTS, COLTRIS = 0x5404000, 0x5404100, 0x5405000, 0x5406000
STUB = ped.RETURN + 0x800
FRAME_ESP = 0x20E0000


def f32(v):
    return struct.unpack('<f', struct.pack('<f', v))[0]


def hx(v):
    return f'{struct.unpack("<I", struct.pack("<f", v))[0]:08x}'


class Oracle(ped.PedOracle):
    def __init__(self, executable, data):
        super().__init__(executable)
        self.load_surfaces(data)
        self.uc.mem_write(STUB, b'\xC3')
        stubs = {
            0x821B1E: lambda uc: self.ret(uc, self.rand(), 0),
            0x4AA440: self.add_particle,
            0x56E0D0: lambda uc: self.ret(uc, PLAYER_CAR if self.c['playerVehicle'] else 0, 0),
            0x56E210: lambda uc: self.ret(uc, PLAYER_PED if self.arg(uc, 0) == 0 else 0, 0),
            0x6EB690: self.water,
            0x506EB0: lambda uc: (self.events.append('A'), self.ret(uc, 0, 0x28)),
            0x6D2BF0: lambda uc: self.ret(uc, 0, 4),
            0x420D40: self.visible,
            0x72DDB0: lambda uc: self.ret(uc, self.c['camNoRain'], 0),
            0x72DDC0: lambda uc: self.ret(uc, self.c['playerNoRain'], 0),
            0x4A9BE0: self.create,
            0x4AA2F0: lambda uc: (self.events.append('Y'), self.ret(uc, 0, 0)),
            0x4AA3F0: lambda uc: (self.events.append('K'), self.ret(uc, 0, 0)),
            0x4AA6C0: lambda uc: (self.events.append(f'T {self.arg(uc, 0) & 0xFF} {hx(self.arg(uc, 1, "<f"))}'),
                                  self.ret(uc, 0, 8)),
            0x4AA730: lambda uc: (self.events.append('V ' + ' '.join(hx(v) for v in self.vec(self.arg(uc, 0)))),
                                  self.ret(uc, 0, 4)),
            0x6B7150: lambda uc: self.ret(uc, 0, 0),
            0x541330: lambda uc: self.ret(uc, 0, 0),
            0x7EF450: self.transform,
            STUB: lambda uc: self.ret(uc, 0, 0),
        }
        self.stubs = stubs
        for address in stubs:
            self.uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, _: self.stubs[a](uc), begin=address, end=address)
        self.write(0xC97B24, '<I', DEVICE)
        self.write(DEVICE + 0x20, '<I', STUB)
        self.write(0xC79A88, '<I', DEVICE + 0x100)
        for i in range(17):
            self.write(FX + 4 * i, '<I', SYSTEMS + 0x100 * i)
        self.write(VTABLE + 0xFC, '<I', AUTOMOBILE_WHEEL_WIDTH)
        # The start-up initialiser at 0x853520: 0.2777778 / 50, PreRender's km/h divisor.
        self.call(0x853520)

    # --- stubs ---------------------------------------------------------------------------------
    def arg(self, uc, i, f='<I'):
        sp = uc.reg_read(UC_X86_REG_ESP)
        return struct.unpack(f, uc.mem_read(sp + 4 + 4 * i, 4))[0]

    def ret(self, uc, value, pop):
        sp = uc.reg_read(UC_X86_REG_ESP)
        uc.reg_write(UC_X86_REG_EAX, value & 0xFFFFFFFF)
        uc.reg_write(UC_X86_REG_EIP, struct.unpack('<I', uc.mem_read(sp, 4))[0])
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)

    def vec(self, address):
        return self.read(address, '<3f')

    def rand(self):
        v = self.rng.randrange(0x8000)
        self.rands.append(v)
        return v

    def add_particle(self, uc):
        system = (uc.reg_read(UC_X86_REG_ECX) - SYSTEMS) // 0x100
        pos, vel = self.vec(self.arg(uc, 0)), self.vec(self.arg(uc, 1))
        mult = self.read(self.arg(uc, 3), '<7f')
        since, rot, bright, light = (self.arg(uc, i, '<f') for i in (2, 4, 5, 6))
        self.events.append(f'P {system} ' + ' '.join(hx(v) for v in (*pos, *vel, since, *mult, rot, bright, light)) +
                           f' {self.arg(uc, 7) & 0xFF}')
        self.rand()
        self.ret(uc, 0, 0x20)

    def water(self, uc):
        level_at = self.arg(uc, 3)
        if self.c['water']:
            self.write(level_at, '<f', self.c['level'])
        self.ret(uc, int(self.c['water']), 0)

    def visible(self, uc):
        centre = self.vec(self.arg(uc, 0))
        radius = self.arg(uc, 1, '<f')
        seen = (self.c['visible'] >> (self.visible_calls % 32)) & 1
        self.visible_calls += 1
        self.events.append('S ' + ' '.join(hx(v) for v in (*centre, radius)) + f' {seen}')
        self.ret(uc, seen, 8)

    def create(self, uc):
        name = self.cstring(self.arg(uc, 0))
        point = self.vec(self.arg(uc, 1))
        self.events.append(f'C {name} ' + ' '.join(hx(v) for v in point) + f' {self.arg(uc, 3) & 0xFF}')
        self.ret(uc, OVERHEAT if self.c['createOk'] else 0, 0x10)

    def transform(self, uc):
        verts, count = self.arg(uc, 0), self.arg(uc, 1)
        out = []
        for i in range(count):
            x, y, z = self.read(verts + 0x24 * i, '<3f')
            b, g, r, a = self.read(verts + 0x24 * i + 0x18, '<4B')
            u, v = self.read(verts + 0x24 * i + 0x1C, '<2f')
            out.append(' '.join(hx(t) for t in (x, y, z)) + f' {r} {g} {b} {a} ' + hx(u) + ' ' + hx(v))
        self.events.append('M ' + ' ; '.join(out))
        self.ret(uc, 0, 0)

    # --- state -------------------------------------------------------------------------------
    def begin(self, c, seed):
        self.c, self.rng, self.rands, self.events, self.visible_calls = c, random.Random(seed), [], [], 0
        self.write(0xB6F03C, '<I', 0)
        self.write(0xB6F02C, '<3f', *c['camera'])
        self.write(0xB7CB84, '<I', c['time'])
        self.write(0xB7CB4C, '<I', c['frame'])
        self.write(0xB7CB5C, '<f', c['timeStep'])
        self.write(0xC81308, '<f', c['wet'])
        self.write(0xC81324, '<f', c['rain'])
        self.write(0xB72914, '<I', c['area'])
        self.write(FX + 0x54, '<I', c['quality'])
        self.write(0x8D12C0, '<f', c['dnBalance'])
        guard, = self.read(0xC1CDB8, '<I')
        self.write(0xC1CDB8, '<I', (guard | 1) if c['exhaustSet'] else (guard & ~1))
        self.write(0xC1CDB4, '<f', c['exhaustFactor'])

    def write_vehicle(self, v):
        self.uc.mem_write(VEH, bytes(0xA00))
        self.write(VEH, '<I', VTABLE)
        self.write(VEH + 0x14, '<I', MATRIX)
        self.uc.mem_write(MATRIX, bytes(0x48))
        m = v['matrix']
        for k in range(4):
            self.write(MATRIX + 0x10 * k, '<3f', *m[k])
        self.write(VEH + 0x18, '<I', RWOBJ if v['hasClump'] else 0)
        self.write(RWOBJ + 4, '<I', FRAME)
        self.write(VEH + 0x1C, '<I', 0x20000 if v['offscreen'] else 0)
        self.write(VEH + 0x22, '<h', v['model'])
        self.write(VEH + 0x36, '<B', v['status'] << 3)
        self.write(VEH + 0x40, '<I', v['physicalFlags'])
        self.write(VEH + 0x44, '<3f', *v['speed'])
        self.write(VEH + 0x12C, '<f', v['brightness'])
        self.write(VEH + 0x384, '<I', HANDLING)
        self.write(HANDLING + 0x75, '<B', v['engineType'])
        self.write(HANDLING + 0xCC, '<I', v['modelFlags'])
        self.write(VEH + 0x38C, '<I', v['handlingFlags'])
        self.write(VEH + 0x428, '<2I', v['vehicleFlags'], v['lowerFlags'])
        self.write(VEH + 0x438, '<B', v['extra0'])
        self.write(VEH + 0x460, '<I', PLAYER_PED if v['driverIsPlayer'] else OTHER_PED)
        self.write(VEH + 0x49C, '<f', v['gas'])
        self.write(VEH + 0x4B4, '<B', v['gear'])
        self.write(VEH + 0x4C0, '<f', v['health'])
        self.write(VEH + 0x578, '<I', OVERHEAT if v['overheat'] else 0)
        self.write(VEH + 0x594, '<I', v['subClass'])
        self.uc.mem_write(VEH + 0x5CC, bytes(0x48))
        for k in range(4):
            self.write(VEH + 0x5CC + 0x10 * k, '<3f', *v['lean'][k])
        self.write(VEH + 0x654, '<I', 1 if v['middleWheels'] else 0)
        for i, w in enumerate(v['wheels']):
            self.write(VEH + 0x5A5 + i, '<B', w['status'])
            cp = VEH + 0x724 + 0x2C * i
            self.write(cp, '<3f', *w['point'])
            self.write(cp + 0x23, '<B', w['surface'])
            self.write(VEH + 0x7E4 + 4 * i, '<f', w['compression'])
            self.write(VEH + 0x810 + 4 * i, '<I', w['type'])
            self.write(VEH + 0x820 + i, '<B', w['bloody'])
            self.write(VEH + 0x824 + i, '<B', w['muddy'])
            self.write(VEH + 0x968 + 4 * i, '<I', w['state'])
        self.write(ped.MODEL_INFO_PTRS + 4 * (v['model'] & 0xFFFF), '<I', MODELINFO)
        self.write(MODELINFO + 0x40, '<2f', v['wheelSizeFront'], v['wheelSizeRear'])
        self.write(MODELINFO + 0x5C, '<I', STRUC)
        self.write(STRUC + 0x48, '<3f', *v['exhaust'])
        self.write(STRUC + 0x54, '<3f', *v['engine'])
        self.write(STRUC + 0x84, '<3f', *v['exhaustSecondary'])
        # CEntity::GetColModel (0x535300): not a vehicle-typed entity here (type bits 0), so the
        # model info's m_pColModel; its bounding box and CCollisionData (+0x2C).
        col = v['col']
        self.write(MODELINFO + 0x14, '<I', COLMODEL)
        self.uc.mem_write(COLMODEL, bytes(0x30))
        self.write(COLMODEL, '<3f', *col['boxMin'])
        self.write(COLMODEL + 0x2C, '<I', COLDATA)
        self.uc.mem_write(COLDATA, bytes(0x30))
        self.write(COLDATA + 4, '<h', len(col['tris']))
        self.write(COLDATA + 0x14, '<I', COLVERTS)
        self.write(COLDATA + 0x18, '<I', COLTRIS)
        for i, vert in enumerate(col['verts']):
            self.write(COLVERTS + 6 * i, '<3h', *vert)
        for i, tri in enumerate(col['tris']):
            self.write(COLTRIS + 8 * i, '<3HBB', *tri, 0, 0)
        # FindWheelWidth is virtual: CBike's and CBmx's slots for those subclasses.
        width = {9: BIKE_WHEEL_WIDTH, 10: BMX_WHEEL_WIDTH}.get(v['subClass'], AUTOMOBILE_WHEEL_WIDTH)
        self.write(VTABLE + 0xFC, '<I', width)

    def write_bike(self, b):
        """CBike's wheel fields over the automobile layout write_vehicle left."""
        self.write(VEH + 0x648, '<f', b['lean'])
        for i, line in enumerate(b['lines']):
            cp = VEH + 0x660 + 0x2C * i
            self.uc.mem_write(cp, bytes(0x2C))
            self.write(cp, '<3f', *line['point'])
            self.write(cp + 0x23, '<B', line['surface'])
            self.write(VEH + 0x720 + 4 * i, '<f', line['ratio'])
        for i, w in enumerate(b['wheels']):
            self.write(VEH + 0x65C + i, '<B', w['status'])
            self.write(VEH + 0x744 + 4 * i, '<I', w['type'])
            self.write(VEH + 0x74C + i, '<B', w['bloody'])
            self.write(VEH + 0x74E + i, '<B', w['muddy'])
            self.write(VEH + 0x80C + 4 * i, '<I', w['state'])

    def bike_after(self):
        return ' '.join(str(b) for b in self.read(VEH + 0x74C, '<2B'))

    def run_bike_wheels(self, bmx=False):
        start, end = (BMX_WHEELS_FROM, BMX_WHEELS_TO) if bmx else (BIKE_WHEELS_FROM, BIKE_WHEELS_TO)
        self.uc.reg_write(UC_X86_REG_ESP, FRAME_ESP)
        self.uc.reg_write(UC_X86_REG_ESI, VEH)
        self.uc.reg_write(ped.UC_X86_REG_FPCW, 0x7F)
        self.uc.emu_start(start, end, count=20_000_000)
        if self.uc.reg_read(UC_X86_REG_EIP) != end:
            raise RuntimeError('bike wheel block did not finish')

    def vehicle_after(self):
        bloody = self.read(VEH + 0x820, '<4B')
        overheat, = self.read(VEH + 0x578, '<I')
        return f"{' '.join(str(b) for b in bloody)} {int(overheat != 0)}"

    def write_marks(self, marks):
        for i, m in enumerate(marks):
            self.write(MARKS + 0x158 * i, MARK_FMT, *m)

    def read_marks(self):
        return [self.read(MARKS + 0x158 * i, MARK_FMT) for i in range(32)]

    def run(self, address, *args, ecx=None):
        self.call(address, *args, ecx=ecx)

    def run_prerender(self):
        self.uc.reg_write(UC_X86_REG_ESP, FRAME_ESP)
        self.uc.reg_write(UC_X86_REG_ESI, VEH)
        self.uc.reg_write(ped.UC_X86_REG_FPCW, 0x7F)
        self.uc.emu_start(PRERENDER_FROM, PRERENDER_TO, count=20_000_000)
        if self.uc.reg_read(UC_X86_REG_EIP) != PRERENDER_TO:
            raise RuntimeError('PreRender block did not finish')


def fmt_mark(m):
    floats = m[:80]
    ident, last, fade, gone, typ, parts, state, active = m[80:]
    return ' '.join(hx(v) for v in floats) + f' {ident} {last} {fade} {gone} {typ} {parts} {state} {active}'


# --- generated inputs ------------------------------------------------------------------------------

def rnd(rng, lo, hi):
    return f32(rng.uniform(lo, hi))


def pick(rng, values, lo=None, hi=None):
    if lo is not None and rng.random() < 0.3:
        return rnd(rng, lo, hi)
    return f32(rng.choice(values))


def random_matrix(rng):
    import math
    h = rng.uniform(-math.pi, math.pi)
    tilt = rng.choice([0.0, 0.0, rng.uniform(-0.2, 0.2)])
    c, s = math.cos(h), math.sin(h)
    right = (f32(c), f32(s), f32(tilt))
    forward = (f32(-s), f32(c), f32(-tilt * 0.5))
    up = (f32(-tilt * s), f32(tilt * c), f32(1.0 - tilt * tilt * 0.5))
    pos = (rnd(rng, -50, 50), rnd(rng, -50, 50), rnd(rng, 0, 20))
    return (right, forward, up, pos)


def random_world(rng, vehicle_pos):
    distance = rng.choice([1.0, 5.0, 7.9, 8.1, 15.0, 19.9, 20.1, 24.9, 25.1, 40.0, rng.uniform(0, 30)])
    import math
    a = rng.uniform(0, 2 * math.pi)
    camera = (f32(vehicle_pos[0] + distance * math.cos(a)), f32(vehicle_pos[1] + distance * math.sin(a)),
              f32(vehicle_pos[2] + rng.uniform(-1, 3)))
    return {
        'camera': camera, 'time': rng.randrange(30000, 1 << 31), 'frame': rng.randrange(1 << 20),
        'timeStep': pick(rng, [1.0, 1.0, 1.6666666, 0.5], 0.2, 3.0), 'wet': pick(rng, [0.0, 0.0, 0.3, 0.45, 1.0], 0, 1),
        'rain': pick(rng, [0.0, 0.0, 0.01, 0.5], 0, 1), 'area': rng.choice([0, 0, 0, 1]),
        'quality': rng.choice([2, 2, 1, 0, 3]), 'playerVehicle': int(rng.random() < 0.6),
        'camNoRain': int(rng.random() < 0.15), 'playerNoRain': int(rng.random() < 0.15),
        'water': int(rng.random() < 0.3), 'level': rnd(rng, vehicle_pos[2] - 1, vehicle_pos[2] + 1),
        'visible': rng.randrange(1 << 32), 'createOk': int(rng.random() < 0.8),
        'exhaustSet': int(rng.random() < 0.5), 'exhaustFactor': rnd(rng, -1.8, -0.9),
        'dnBalance': pick(rng, [0.0, 1.0, 0.5], 0, 1),
    }


def random_vehicle(rng, surfaces):
    m = random_matrix(rng)
    speed_scale = rng.choice([0.0, 0.02, 0.1, 0.3, 0.6, 1.2])
    speed = tuple(rnd(rng, -speed_scale, speed_scale) for _ in range(2)) + (rnd(rng, -0.05, 0.05),)
    if rng.random() < 0.4:  # mostly forward
        k = rng.uniform(-0.2, 1.0)
        speed = (f32(m[1][0] * k), f32(m[1][1] * k), f32(m[1][2] * k))
    sub = rng.choice([0, 0, 0, 0, 2, 9, 10, 4])
    model = rng.choice([400, 411, 471, 521, 522, 581, 571, 539, 441, 560, 0x1D7])
    wheels = []
    for i in range(4):
        p = m[3]
        wheels.append({
            'state': rng.choice([0, 0, 1, 2, 3]), 'status': rng.choice([0, 0, 0, 1, 2]),
            'compression': pick(rng, [0.5, 0.9, 1.0, 0.99], 0.2, 1.2), 'type': rng.choice([0, 0, 1, 2, 3]),
            'bloody': int(rng.random() < 0.15), 'muddy': int(rng.random() < 0.15),
            'point': (rnd(rng, p[0] - 2, p[0] + 2), rnd(rng, p[1] - 2, p[1] + 2), rnd(rng, p[2] - 1, p[2])),
            'surface': rng.choice(surfaces),
        })
    return {
        'model': model, 'subClass': sub, 'status': rng.choice([0, 0, 1, 3, 4]), 'offscreen': int(rng.random() < 0.05),
        'physicalFlags': rng.choice([0, 0, 0x8000000, 0x100, 0x8000100]),
        'vehicleFlags': rng.choice([0x10, 0x10, 0, 0x40000010]),
        'lowerFlags': rng.choice([0, 0, 0x100, 0x800000]),
        'modelFlags': rng.choice([0, 0x2000, 0x1000, 0]), 'handlingFlags': rng.choice([0, 0x100, 0x200, 0x400, 0x800, 0x1000, 0x2000, 0x4000, 0x8000, 0x1100]),
        'engineType': rng.choice([ord('P'), ord('D'), ord('E')]), 'extra0': rng.choice([0, 1, 2, 3]),
        'driverIsPlayer': int(rng.random() < 0.6), 'hasClump': int(rng.random() < 0.9),
        'middleWheels': int(rng.random() < 0.1), 'gas': pick(rng, [0.0, 1.0, -1.0, 0.6], -1, 1),
        'gear': rng.choice([0, 1, 2, 3, 4]), 'health': pick(rng, [1000.0, 650.0, 649.0, 400.0, 250.0, 249.0], 0, 1000),
        'brightness': pick(rng, [1.0, 0.5], 0, 1.5), 'matrix': m, 'speed': speed,
        'wheelSizeFront': pick(rng, [0.7, 0.68], 0.4, 1.2), 'wheelSizeRear': pick(rng, [0.7, 0.68], 0.4, 1.2),
        'exhaust': rng.choice([(0.0, 0.0, 0.0)] + [tuple(rnd(rng, -2.5, 2.5) for _ in range(3))] * 5),
        'exhaustSecondary': tuple(rnd(rng, -2.5, 2.5) for _ in range(3)),
        'engine': tuple(rnd(rng, -2.5, 2.5) for _ in range(3)),
        'lean': random_matrix(rng) if sub == 9 else m, 'overheat': int(rng.random() < 0.3), 'wheels': wheels,
        'col': random_col(rng),
    }


def random_col(rng):
    """A small collision mesh: compressed vertices (metres * 128) and triangles over them."""
    count = rng.choice([0, 3, 4, 6, 8])
    verts = [tuple(rng.randrange(-400, 400) for _ in range(3)) for _ in range(count)]
    tris = []
    if count:
        for _ in range(rng.choice([0, 1, 2, 5, 9])):
            tris.append(tuple(rng.randrange(count) for _ in range(3)))
    return {'boxMin': (rnd(rng, -2.5, 0), rnd(rng, -3, 0), pick(rng, [-0.5, -1.0, 0.0], -1.5, 0.5)),
            'verts': verts, 'tris': tris}


def random_bike(rng, v, surfaces):
    import math
    p = v['matrix'][3]
    lines = []
    for _ in range(4):
        lines.append({'ratio': pick(rng, [1.0, 1.0, 0.5, 0.99], 0.2, 1.1),
                      'point': (rnd(rng, p[0] - 2, p[0] + 2), rnd(rng, p[1] - 2, p[1] + 2), rnd(rng, p[2] - 1, p[2])),
                      'surface': rng.choice(surfaces)})
    wheels = [{'state': rng.choice([0, 0, 1, 2, 3]), 'status': rng.choice([0, 0, 0, 1, 2]),
               'type': rng.choice([0, 0, 1, 2, 3]), 'bloody': int(rng.random() < 0.15),
               'muddy': int(rng.random() < 0.15)} for _ in range(2)]
    lean = pick(rng, [0.0, 0.0, -0.0, 0.3, -0.6], -math.pi / 2, math.pi / 2)
    return {'lean': lean, 'lines': lines, 'wheels': wheels}


def bike_tokens(b):
    t = [hx(b['lean'])]
    for line in b['lines']:
        t += [hx(line['ratio']), *(hx(x) for x in line['point']), line['surface']]
    for w in b['wheels']:
        t += [w['state'], w['status'], w['type'], w['bloody'], w['muddy']]
    return t


def vehicle_tokens(v):
    t = [v['model'], v['subClass'], v['status'], v['offscreen'], v['physicalFlags'], v['vehicleFlags'],
         v['lowerFlags'], v['modelFlags'], v['handlingFlags'], v['engineType'], v['extra0'], v['driverIsPlayer'],
         v['hasClump'], v['middleWheels'], hx(v['gas']), v['gear'], hx(v['health']), hx(v['brightness'])]
    t += [hx(x) for row in v['matrix'] for x in row]
    t += [hx(x) for x in v['speed']]
    t += [hx(v['wheelSizeFront']), hx(v['wheelSizeRear'])]
    t += [hx(x) for x in (*v['exhaust'], *v['exhaustSecondary'], *v['engine'])]
    t += [hx(x) for row in v['lean'] for x in row]
    t += [v['overheat']]
    col = v['col']
    t += [*(hx(x) for x in col['boxMin']), len(col['verts'])]
    for vert in col['verts']:
        t += list(vert)
    t += [len(col['tris'])]
    for tri in col['tris']:
        t += list(tri)
    for w in v['wheels']:
        t += [w['state'], w['status'], hx(w['compression']), w['type'], w['bloody'], w['muddy'],
              *(hx(x) for x in w['point']), w['surface']]
    return t


def world_tokens(c):
    return [*(hx(x) for x in c['camera']), c['time'], c['frame'], hx(c['timeStep']), hx(c['wet']), hx(c['rain']),
            c['area'], c['quality'], c['playerVehicle'], c['camNoRain'], c['playerNoRain'], c['water'],
            hx(c['level']), c['visible'], c['createOk'], c['exhaustSet'], hx(c['exhaustFactor']), hx(c['dnBalance'])]


def random_marks(rng, time, ids):
    marks = []
    full = rng.random() < 0.3  # every slot taken: RegisterOne reuses an unseen one
    for i in range(32):
        state = rng.choice([1, 2]) if full else rng.choice([0, 0, 1, 1, 2])
        parts = rng.choice([0, 1, 2, 8, 9, 14, 15, rng.randrange(16)])
        base = (rnd(rng, -40, 40), rnd(rng, -40, 40), rnd(rng, 0, 10))
        pos = []
        for k in range(16):
            pos += [f32(base[0] + k * 0.7), f32(base[1] + k * 0.3 * rng.choice([1, -1])), base[2]]
        dx = [rnd(rng, -0.3, 0.3) for _ in range(16)]
        dy = [rnd(rng, -0.3, 0.3) for _ in range(16)]
        ident = rng.choice(ids + [rng.randrange(1 << 32)])
        last = (time - rng.choice([0, 50, 100, 101, 150, 1000, rng.randrange(30000)])) & 0xFFFFFFFF
        fade = (time + rng.choice([-3000, 0, 1, 2500, 9000])) & 0xFFFFFFFF
        gone = (fade + rng.choice([2500, 5000, 10000])) & 0xFFFFFFFF
        marks.append((*pos, *dx, *dy, ident, last, fade, gone, rng.choice([0, 1, 2, 3, 3]), parts, state,
                      rng.choice([0, 1])))
    return marks


def case_line(oracle, kind, v, c, args, before, after=None):
    marks = oracle.read_marks()
    return (f'{kind} ' + ' '.join(str(t) for t in world_tokens(c)) + ' ' + ' '.join(str(t) for t in vehicle_tokens(v)) +
            ' ' + ' '.join(str(a) for a in args) + ' | ' + ' ; '.join(fmt_mark(m) for m in before) +
            ' = ' + ' '.join(str(r) for r in oracle.rands) + ' | ' + ' ; '.join(oracle.events) + ' | ' +
            (after if after is not None else oracle.vehicle_after()) + ' | ' + ' ; '.join(fmt_mark(m) for m in marks))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('data', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--seed', type=int, default=20261116)
    parser.add_argument('--cases', type=int, default=3000)
    args = parser.parse_args()
    oracle = Oracle(args.exe, args.data)
    # Every surface once, then again each one that throws something (the executable's own
    # IsSand, IsWater, CreatesWheelGrass / Gravel / Mud / Dust / Sand / Spray and the sparks'
    # friction effect), so the emitters are reached often.
    surfaces = list(range(0, 179))
    for query in (0x55E6F0, 0x55E710, 0x55E910, 0x55E930, 0x55E950, 0x55E970, 0x55E990, 0x55E9B0):
        found = [s for s in range(179) if oracle.call(query, s, ecx=ped.SURFACE_INFOS) & 0xFF]
        surfaces += found * 3
    surfaces += [s for s in range(179) if oracle.call(0x55E650, s, ecx=ped.SURFACE_INFOS) == 1] * 3
    rng = random.Random(args.seed)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    counts = {}
    with args.fixture.open('w', newline='\n') as out:
        out.write(f'# vehicle fx oracle: exe sha256 {ped.EXE_HASH}, unicorn {UNICORN_VERSION}, seed {args.seed}\n')
        index = 0
        for kind in ('register', 'update', 'render', 'wheel', 'exhaust', 'damaged', 'prerender', 'rain', 'bike', 'bmx'):
            for _ in range(args.cases):
                index += 1
                v = random_vehicle(rng, surfaces)
                c = random_world(rng, v['matrix'][3])
                if kind == 'prerender' and v['status'] == 2:
                    v['status'] = 0
                if kind == 'rain' and rng.random() < 0.5:
                    c['rain'] = pick(rng, [0.02, 0.4999, 0.5, 0.75, 1.0], 0, 1)
                if kind == 'bike':
                    v['subClass'] = 9
                    v['model'] = rng.choice([461, 462, 463, 468, 521, 522, 523, 581, 586])
                elif kind == 'bmx':
                    v['subClass'] = 10
                    v['model'] = rng.choice([481, 509, 510])
                oracle.begin(c, index)
                oracle.write_vehicle(v)
                ids = [VEH + w for w in range(7)] + [0x77000 + rng.randrange(4)]
                marks = random_marks(rng, c['time'], ids)
                oracle.write_marks(marks)
                extra = []
                after = None
                if kind == 'register':
                    ident = rng.choice(ids)
                    point = (rnd(rng, -40, 40), rnd(rng, -40, 40), rnd(rng, 0, 10))
                    if rng.random() < 0.5:
                        same = [m for m in marks if m[80] == ident]
                        if same:
                            m = same[0]
                            k = max(0, min(15, m[81]))
                            point = (f32(m[3 * k] + rng.choice([0.0, 0.5, -0.4])), f32(m[3 * k + 1] + rng.choice([0.0, 0.3])),
                                     m[3 * k + 2])
                    dx, dy = rnd(rng, -1, 1), rnd(rng, -1, 1)
                    if rng.random() < 0.05:
                        dx = dy = 0.0
                    blood = int(rng.random() < 0.3)
                    typ = rng.choice([0, 1, 2, 3])
                    length = pick(rng, [0.25, 0.2], 0.05, 0.5)
                    bp = POINT + 0x100
                    oracle.write(POINT, '<3f', *point)
                    oracle.write(bp, '<B', blood)
                    oracle.run(REGISTER, ident, POINT, struct.unpack('<I', struct.pack('<f', dx))[0],
                               struct.unpack('<I', struct.pack('<f', dy))[0], typ, bp,
                               struct.unpack('<I', struct.pack('<f', length))[0])
                    oracle.events.append(f'B {oracle.read(bp, "<B")[0]}')
                    extra = [ident, *(hx(x) for x in point), hx(dx), hx(dy), typ, blood, hx(length)]
                elif kind == 'update':
                    oracle.run(UPDATE)
                elif kind == 'render':
                    oracle.run(RENDER)
                elif kind == 'wheel':
                    i = rng.randrange(7) if v['middleWheels'] else rng.randrange(4)
                    w = v['wheels'][i % 4 if i < 4 else (1 if i == 5 else 3)]
                    state = rng.choice([0, 1, 2, 3])
                    status = rng.choice([0, 0, 1, 2])
                    susp = pick(rng, [0.5, 0.99, 1.0], 0.2, 1.1)
                    speed = pick(rng, [0.0, 0.02, 0.031, 0.1, 0.11, 0.19, 0.5, 0.99, 1.0, 1.5], 0, 1.5)
                    pos = w['point']
                    if rng.random() < 0.2:
                        pos = (rnd(rng, pos[0] - 1, pos[0] + 1), pos[1], pos[2])
                    typ = rng.choice([0, 1, 2, 3])
                    flags = rng.randrange(8)
                    blood = int(rng.random() < 0.3)
                    surface = rng.choice(surfaces)
                    cp = POINT + 0x200
                    oracle.uc.mem_write(cp, bytes(0x2C))
                    oracle.write(cp, '<3f', *w['point'])
                    oracle.write(cp + 0x23, '<B', surface)
                    oracle.write(POINT, '<3f', *pos)
                    bp = POINT + 0x100
                    oracle.write(bp, '<B', blood)
                    oracle.run(WHEEL, state, status, struct.unpack('<I', struct.pack('<f', susp))[0],
                               struct.unpack('<I', struct.pack('<f', speed))[0], cp, POINT, 0x3F800000, i, typ, bp,
                               flags, ecx=VEH)
                    oracle.events.append(f'B {oracle.read(bp, "<B")[0]}')
                    extra = [state, status, hx(susp), hx(speed), *(hx(x) for x in w['point']), surface,
                             *(hx(x) for x in pos), i, typ, blood, flags]
                elif kind == 'exhaust':
                    oracle.run(EXHAUST, ecx=VEH)
                elif kind == 'damaged':
                    oracle.run(DAMAGED, ecx=VEH)
                elif kind == 'rain':
                    oracle.run(RAIN, ecx=VEH)
                elif kind in ('bike', 'bmx'):
                    b = random_bike(rng, v, surfaces)
                    oracle.write_bike(b)
                    oracle.run_bike_wheels(bmx=kind == 'bmx')
                    extra = bike_tokens(b)
                    after = oracle.bike_after() + ' 0 0 ' + oracle.vehicle_after().split()[-1]
                else:
                    oracle.run_prerender()
                out.write(case_line(oracle, kind, v, c, extra, marks, after) + '\n')
                counts[kind] = counts.get(kind, 0) + 1
    print(f'vehicle fx oracle: {sum(counts.values())} cases -> {args.fixture}')


if __name__ == '__main__':
    main()
