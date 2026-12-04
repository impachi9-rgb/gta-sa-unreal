"""CRoadBlocks::CreateRoadBlockBetween2Points (0x4619C0) and the cop half of
GenerateRoadBlockPedsForCar's placement in gta_sa.exe 1.0 US, run unmodified in Unicorn.

The function runs as original code with CVector::Normalise, the CMatrix rotations,
SetTranslateOnly/SetUnity/SetTranslate, operator=, Multiply3x3, _ftol2 and
CDamageManager::GetCarNodeIndexFromDoor. Replaced by Python stubs that answer from the case or
from a fixed function of their arguments (tests/roadblock_comparison.cpp computes the same):
FindPlayerCoors/FindPlayerWanted, CWanted::AreArmy/Fbi/SwatRequired, GetDefaultCopCarModel,
PickRiotRoadBlockCar, rand (the MSVC LCG), ClearSpaceForRoadBlockObject, the CObject and
CAutomobile operator new and constructors (fake objects with a fake vtable whose
GetHeightAboveRoad, SetIsStatic, BlowUpCarCutSceneNoExtras, OpenDoor and destructor are stubs),
PlaceOnRoadProperly, CWorld::Add, CFireManager::StartFire, JoinCarWithRoadSystem,
SetTotalDamage, UsesSiren, SetClumpAlpha, DeleteAllTempObjectsInArea and
FindGroundZFor3DCoord. Only generated data is written; no executable bytes are stored.
"""

import argparse
import random
import struct
from pathlib import Path

from surfaces_handling_oracle import Oracle
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

HEAP, VTABLE, STUBS, MODELS, WANTED = 0x5000000, 0x2010000, 0x3000200, 0x6000000, 0x2030000
FLOAT_RETURN, FLOAT_SLOT = 0x3000100, 0x3020080
BARRIER_MODEL, WRECK_MODEL = 1459, 3593


def f32(v):
    return struct.unpack('<f', struct.pack('<f', v))[0]


def bits(v):
    return struct.unpack('<I', struct.pack('<f', v))[0]


def clear_space(mn, mx):
    """The case's world: 7 in 8 boxes are clear (tests/roadblock_comparison.cpp: ClearSpace)."""
    h = (bits(mn[0]) + 3 * bits(mx[2]) + bits(mx[1])) & 0xFFFFFFFF
    return ((h >> 5) & 7) != 0


def ground_found(x, y):
    return (((bits(x) ^ bits(y)) >> 7) & 3) != 0


class RoadBlockOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.uc.mem_map(0, 0x1000)               # FS:[0], the SEH chain
        self.write(0, '<I', 0xFFFFFFFF)
        self.uc.mem_map(HEAP, 0x400000)
        self.uc.mem_map(MODELS, 0x200000)
        self.case = {}
        self.seed = 1
        self.heap = HEAP
        self.events = []
        self.entities = []
        hooks = {
            0x56E010: self.player_coors,
            0x56E230: lambda uc: self.ret(uc, WANTED),
            0x561F80: lambda uc: self.ret(uc, int(self.case['army'])),
            0x561F60: lambda uc: self.ret(uc, int(self.case['fbi'])),
            0x561F40: lambda uc: self.ret(uc, int(self.case['swat'])),
            0x407C50: lambda uc: self.ret(uc, self.case['default']),
            0x6144B0: lambda uc: self.ret(uc, self.case['riot'] & 0xFFFFFFFF),
            0x821B1E: self.rand,
            0x461020: self.clear,
            0x5A1EE0: lambda uc: self.ret(uc, self.alloc()),
            0x6E2D50: lambda uc: self.ret(uc, self.alloc()),
            0x5A1D70: self.new_object,
            0x6B0A90: self.new_car,
            0x6AF420: self.place,
            0x563220: self.world_add,
            0x53A050: lambda uc: self.ret(uc, 0, 0x18),
            0x42F5A0: lambda uc: self.ret(uc, 0),
            0x6A27F0: self.total_damage,
            0x6D8470: lambda uc: self.ret(uc, int(self.case['siren'])),
            0x732B00: lambda uc: self.ret(uc, 0),
            0x5A1980: self.delete_temp,
            0x5696C0: self.ground,
            0x59AD70: lambda uc: self.ret(uc, 0, 4),
            0x54EF40: lambda uc: self.ret(uc, 0, 4),
            # vtable stubs
            STUBS + 0x00: self.destroy,
            STUBS + 0x10: lambda uc: self.ret(uc, 0, 4),     # SetIsStatic
            STUBS + 0x20: self.height,                       # GetHeightAboveRoad
            STUBS + 0x30: self.blow_up,                      # BlowUpCarCutSceneNoExtras
            STUBS + 0x40: lambda uc: self.ret(uc, 0, 0x14),  # OpenDoor
            STUBS + 0x50: lambda uc: self.ret(uc, 0),        # other slots: not expected
        }
        self.hooks = hooks
        for address in hooks:
            self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=address, end=address)
        self.uc.mem_write(STUBS, b'\xc3' * 0x60)
        for slot in range(0, 0x100, 4):
            self.write(VTABLE + slot, '<I', STUBS + 0x50)
        self.write(VTABLE + 0x00, '<I', STUBS + 0x00)
        self.write(VTABLE + 0x10, '<I', STUBS + 0x10)
        self.write(VTABLE + 0xD4, '<I', STUBS + 0x20)
        self.write(VTABLE + 0xA8, '<I', STUBS + 0x30)
        self.write(VTABLE + 0x6C, '<I', STUBS + 0x40)
        self.write(0x8CD57C, '<H', BARRIER_MODEL)
        self.write(0x8CD580, '<H', WRECK_MODEL)

    def dispatch(self, uc, address, size, user):
        self.hooks[address](uc)

    def arg(self, uc, i):
        return self.read(uc.reg_read(UC_X86_REG_ESP) + 4 + 4 * i, '<I')[0]

    def farg(self, uc, i):
        return self.read(uc.reg_read(UC_X86_REG_ESP) + 4 + 4 * i, '<f')[0]

    def ret(self, uc, value, pop=0):
        sp = uc.reg_read(UC_X86_REG_ESP)
        uc.reg_write(UC_X86_REG_EAX, value)
        uc.reg_write(UC_X86_REG_EIP, self.read(sp, '<I')[0])
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)

    def ret_float(self, uc, value):
        # The stub at 0x3000100 is FLD QWORD [0x3020080]; RET.
        self.write(FLOAT_SLOT, '<d', value)
        uc.reg_write(UC_X86_REG_EIP, FLOAT_RETURN)

    def rand(self, uc):
        self.seed = (self.seed * 214013 + 2531011) & 0xFFFFFFFF
        self.ret(uc, (self.seed >> 16) & 0x7FFF)

    def alloc(self):
        address = self.heap
        self.heap += 0x1000
        self.uc.mem_write(address, bytes(0x1000))
        return address

    def player_coors(self, uc):
        out = self.arg(uc, 0)
        self.write(out, '<3f', *self.case['player'])
        self.ret(uc, out)

    def clear(self, uc):
        mn = [self.farg(uc, i) for i in range(3)]
        mx = [self.farg(uc, i) for i in range(3, 6)]
        self.ret(uc, int(clear_space(mn, mx)))

    def new_object(self, uc):
        this = uc.reg_read(UC_X86_REG_ECX)
        self.write(this, '<I', VTABLE)
        self.write(this + 0x14, '<I', this + 0x800)
        self.entities.append({'kind': 'O', 'this': this, 'model': self.arg(uc, 0)})
        self.ret(uc, this, 8)

    def new_car(self, uc):
        this = uc.reg_read(UC_X86_REG_ECX)
        self.write(this, '<I', VTABLE)
        self.write(this + 0x14, '<I', this + 0xA00)
        self.write(this + 0x22, '<H', self.arg(uc, 0))
        for i in range(20):
            self.write(this + 0x648 + 4 * i, '<I', 1)
        self.entities.append({'kind': 'C', 'this': this, 'model': self.arg(uc, 0), 'added': False,
                              'total': False, 'blown': False})
        self.ret(uc, this, 0xC)

    def entity(self, this):
        return next(e for e in self.entities if e.get('this') == this)

    def height(self, uc):
        self.ret_float(uc, self.case['height'])

    def place(self, uc):
        matrix = self.read(uc.reg_read(UC_X86_REG_ECX) + 0x14, '<I')[0]
        z = self.read(matrix + 0x38, '<f')[0]
        self.write(matrix + 0x38, '<f', f32(z + self.case['dz']))
        if self.case['upz'] is not None:
            self.write(matrix + 0x28, '<f', self.case['upz'])
        self.ret(uc, 0)

    def world_add(self, uc):
        this = self.arg(uc, 0)
        e = self.entity(this)
        e['added'] = True
        self.ret(uc, 0)

    def total_damage(self, uc):
        self.entity(uc.reg_read(UC_X86_REG_ECX))['total'] = True
        self.ret(uc, 0, 4)

    def blow_up(self, uc):
        self.entity(uc.reg_read(UC_X86_REG_ECX))['blown'] = True
        self.ret(uc, 0, 0x10)

    def destroy(self, uc):
        self.entity(uc.reg_read(UC_X86_REG_ECX))['deleted'] = True
        self.ret(uc, 0, 4)

    def delete_temp(self, uc):
        self.entities.append({'kind': 'D', 'values': [self.read(uc.reg_read(UC_X86_REG_ESP) + 4 + 4 * i, '<I')[0]
                                                      for i in range(4)]})
        self.ret(uc, 0)

    def ground(self, uc):
        x, y, z = self.farg(uc, 0), self.farg(uc, 1), self.farg(uc, 2)
        found = ground_found(x, y)
        out = self.arg(uc, 3)
        self.write(out, '<B', int(found))
        self.ret_float(uc, f32(z - self.case['drop']))

    def matrix_hex(self, this):
        m = self.read(this + 0x14, '<I')[0]
        values = self.read(m, '<3I') + self.read(m + 0x10, '<3I') + self.read(m + 0x20, '<3I') + self.read(m + 0x30, '<3I')
        return ' '.join('%x' % v for v in values)

    def describe(self):
        lines = []
        for e in self.entities:
            if e['kind'] == 'D':
                lines.append('D ' + ' '.join('%x' % v for v in e['values']))
            elif e['kind'] == 'O':
                kind = 'W' if e['model'] == WRECK_MODEL else 'B'
                lines.append('%s %d %s %x' % (kind, e['model'], self.matrix_hex(e['this']),
                                              self.read(e['this'] + 0x150, '<I')[0]))
            else:
                t = e['this']
                kept = e['added'] and not e.get('deleted')
                siren = (self.read(t + 0x42D, '<B')[0] >> 7) & 1
                lines.append('C %d %s %d %d %d %d %d %d %x' % (
                    e['model'], self.matrix_hex(t), int(kept), siren, int(e['total']), int(e['blown']),
                    self.read(t + 0x4AE, '<B')[0], self.read(t + 0x4AD, '<B')[0], self.read(t + 0x4D0, '<I')[0]))
        return lines


def make_case(rng):
    player = [f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-3000, 3000)), f32(rng.uniform(0, 60))]
    centre = [player[0] + rng.uniform(-90, 90), player[1] + rng.uniform(-90, 90), player[2] + rng.uniform(-5, 5)]
    width = rng.choice([0.0, 3.0, 5.0, 7.5, 10.0, 12.5, 15.0, 20.0, 25.0, 30.0, 45.0, rng.uniform(0, 50)])
    angle = rng.uniform(-3.2, 3.2)
    import math
    half = [math.cos(angle) * width * 0.5, math.sin(angle) * width * 0.5, rng.choice([0.0, 0.0, rng.uniform(-1, 1)])]
    a = [f32(centre[i] + half[i]) for i in range(3)]
    b = [f32(centre[i] - half[i]) for i in range(3)]
    if rng.random() < 0.03:
        b = list(a)
    boxes = {
        596: ([-1.21, -2.60, -0.85], [1.21, 2.64, 1.02]),
        597: ([-1.20, -2.58, -0.86], [1.20, 2.60, 1.00]),
        598: ([-1.24, -2.70, -0.88], [1.24, 2.70, 1.05]),
        599: ([-1.30, -2.80, -1.00], [1.30, 2.80, 1.30]),
        427: ([-1.41, -3.33, -1.20], [1.41, 3.33, 1.50]),
        490: ([-1.37, -3.10, -1.05], [1.37, 3.10, 1.30]),
        433: ([-1.60, -4.80, -1.30], [1.60, 4.80, 1.80]),
        523: ([-0.50, -1.10, -0.70], [0.50, 1.10, 0.80]),
        BARRIER_MODEL: ([-0.92, -0.13, -0.05], [0.92, 0.13, 1.05]),
    }
    riot_models = [-1, 400, 404, 466, 467]
    case = {
        'player': player, 'a': a, 'b': b, 'gang': rng.random() < 0.25,
        'army': rng.random() < 0.15, 'fbi': rng.random() < 0.2, 'swat': rng.random() < 0.25,
        'default': rng.choice([596, 597, 598, 599, 523, 596]),
        'riot': rng.choice(riot_models),
        'height': f32(rng.choice([0.0, 0.6, 0.85, 1.0, rng.uniform(0, 1.5)])),
        'dz': f32(rng.choice([0.0, -0.2, 0.1, rng.uniform(-0.5, 0.5)])),
        'upz': rng.choice([None, None, f32(1.0), f32(0.94), f32(0.9400001), f32(0.93), f32(0.5)]),
        'siren': rng.random() < 0.7,
        'drop': f32(rng.choice([0.0, 2.0, 1.95, rng.uniform(0, 4)])),
        'time': rng.getrandbits(31),
        'seed': rng.getrandbits(32),
        'loaded': {},
        'boxes': {},
    }
    for model, (mn, mx) in boxes.items():
        jitter = rng.random() < 0.2
        mn = [f32(v * (rng.uniform(0.7, 1.3) if jitter else 1.0)) for v in mn]
        mx = [f32(v * (rng.uniform(0.7, 1.3) if jitter else 1.0)) for v in mx]
        case['boxes'][model] = (mn, mx)
        case['loaded'][model] = rng.random() < 0.7
    for model in riot_models[1:]:
        mn, mx = ([-1.1, -2.5, -0.8], [1.1, 2.5, 1.0])
        case['boxes'][model] = ([f32(v) for v in mn], [f32(v) for v in mx])
        case['loaded'][model] = True
    return case


def main():
    p = argparse.ArgumentParser()
    p.add_argument('exe', type=Path)
    p.add_argument('fixture', type=Path)
    p.add_argument('--cases', type=int, default=3000)
    args = p.parse_args()
    o = RoadBlockOracle(args.exe)
    rng = random.Random(0x4619C0)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    with args.fixture.open('w', encoding='ascii', newline='\n') as f:
        f.write('%d\n' % args.cases)
        for _ in range(args.cases):
            case = make_case(rng)
            o.case = case
            o.seed = case['seed']
            o.entities = []
            o.heap = HEAP
            o.write(0xB7CB84, '<I', case['time'])
            for model, (mn, mx) in case['boxes'].items():
                info, col = MODELS + model * 0x40, MODELS + 0x100000 + model * 0x40
                o.write(0xA9B0C8 + 4 * model, '<I', info)
                o.write(info + 0x14, '<I', col)
                o.write(col, '<6f', *mn, *mx)
                o.write(0x8E4CD0 + 20 * model, '<B', 1 if case['loaded'][model] else 0)
            o.call(0x4619C0, *[bits(v) for v in case['a'] + case['b']], int(case['gang']))
            lines = o.describe()
            upz = case['upz']
            f.write('%s %s %s %d %d %d %d %d %d %x %x %s %d %x %x %x %x\n' % (
                ' '.join('%x' % bits(v) for v in case['player']),
                ' '.join('%x' % bits(v) for v in case['a']), ' '.join('%x' % bits(v) for v in case['b']),
                int(case['gang']), int(case['army']), int(case['fbi']), int(case['swat']), case['default'],
                case['riot'], bits(case['height']), bits(case['dz']),
                '-' if upz is None else '%x' % bits(upz), int(case['siren']), bits(case['drop']), case['time'],
                case['seed'], len(case['boxes'])))
            for model, (mn, mx) in sorted(case['boxes'].items()):
                f.write('%d %d %s\n' % (model, int(case['loaded'][model]),
                                        ' '.join('%x' % bits(v) for v in mn + mx)))
            f.write('%x %d\n' % (o.seed, len(lines)))
            for line in lines:
                f.write(line + '\n')


if __name__ == '__main__':
    main()
