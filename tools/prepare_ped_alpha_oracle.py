"""Ped fade and placement x86 oracle (tests/ped_alpha_comparison.cpp, docs/notes/ped-appear.ru.md).

Runs the executable's own instructions:
- CPed::ProcessControl's clump alpha step (0x5E8E49..0x5E8E89);
- CPopulation::ManagePed (0x611FC0) with CPopulation::PedCreationDistMultiplier (0x6116C0);
- the sector list walk of CWorld::FindObjectsKindaColliding (0x565000) that
  CPedPlacement::IsPositionClearForPed (0x616860) runs with the 2D flag.

Substituted: CVisibilityPlugins::GetClumpAlpha / SetClumpAlpha (the case's alpha, recorded),
CPed::IsPlayer (false), CPed::CanBeDeleted (true), CDarkel::FrenzyOnGoing and
CGangWars::GangWarFightingGoingOn (false), CWorld::FindPlayerVehicle (the case's vehicle),
CEntity::GetIsOnScreen (the case's answer), CPopulation::RemovePed (recorded) and
CEntity::GetBoundCentre (the case's centre). Everything else is the original instructions,
x87 PC=24.

Fixture lines:
  A alpha fadeOut result
  M x y px py mult genmult type cull extra fadeout alpha onscreen time till speedx speedy look
    -> removed fadeout_after till_after
  C px py pz r count (cx cy cz er)*count -> found
"""
import argparse
import math
import random
import struct
from pathlib import Path

from surfaces_handling_oracle import Oracle, bits, f32, identity
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_ESI

SOURCES = {}
PED = 0x3060000
CLUMP = 0x3061000
VEHICLE = 0x3062000
PLAYER_POS = 0x3063000
NODES = 0x3064000
ENTITIES = 0x3068000
MODELS = 0x306C000
COLS = 0x306E000
POINT = 0x3050000
COUNT = 0x3050100
STACK = 0x20e0000
TIME = 0xB7CB84
GEN_MULT = 0xB6F11C
ACTIVE_CAM = 0xB6F081
SCAN_CODE = 0xB7CD78


class PedAlphaOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.alpha = 255
        self.set_alpha = None
        self.on_screen = 0
        self.vehicle = 0
        self.removed = False
        self.centres = {}
        for address in (0x732B20, 0x732B00, 0x5DF8F0, 0x5DF100, 0x43D1F0, 0x443AC0, 0x56E0D0,
                        0x534540, 0x610F20, 0x534250):
            self.uc.hook_add(UC_HOOK_CODE, self.stub, begin=address, end=address)

    def stub(self, uc, address, size, data):
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda i: self.read(sp + 4 + 4 * i, '<I')[0]
        pop = 0
        result = 0
        if address == 0x732B20:      # GetClumpAlpha(clump), cdecl
            result = self.alpha
        elif address == 0x732B00:    # SetClumpAlpha(clump, alpha), cdecl
            self.set_alpha = arg(1)
        elif address == 0x5DF8F0:    # CPed::IsPlayer, thiscall
            result = 0
        elif address == 0x5DF100:    # CPed::CanBeDeleted, thiscall
            result = 1
        elif address in (0x43D1F0, 0x443AC0):
            result = 0
        elif address == 0x56E0D0:    # FindPlayerVehicle(-1, false), cdecl
            result = self.vehicle
        elif address == 0x534540:    # CEntity::GetIsOnScreen, thiscall
            result = self.on_screen
        elif address == 0x610F20:    # CPopulation::RemovePed(ped), cdecl
            self.removed = True
        elif address == 0x534250:    # CEntity::GetBoundCentre(out), thiscall
            self.write(arg(0), '<3f', *self.centres[uc.reg_read(UC_X86_REG_ECX)])
            result = arg(0)
            pop = 4
        ret = self.read(sp, '<I')[0]
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def step_alpha(self, alpha, fade_out):
        self.alpha = alpha
        self.set_alpha = None
        self.write(PED + 0x18, '<I', CLUMP)
        self.write(PED + 0x470, '<I', 8 if fade_out else 0)
        self.uc.reg_write(UC_X86_REG_ESI, PED)
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        self.uc.emu_start(0x5E8E49, 0x5E8E89)
        return self.set_alpha

    def manage(self, case):
        (x, y, px, py, mult, gen, ped_type, cull, extra, fade, alpha, screen, time, till,
         sx, sy, look) = case
        self.uc.mem_write(PED, bytes(0x800))
        self.write(PED + 0x4, '<3f', x, y, 0.0)
        self.write(PED + 0x18, '<I', CLUMP)
        self.write(PED + 0x470, '<I', (8 if fade else 0) | (0x40 if cull else 0))
        self.write(PED + 0x598, '<I', ped_type)
        self.write(PED + 0x790, '<f', mult)
        self.write(PED + 0x54C, '<I', till)
        self.write(PED + 0x530, '<I', 1)
        self.write(PLAYER_POS, '<3f', px, py, 0.0)
        self.write(TIME, '<I', time)
        self.write(GEN_MULT, '<f', gen)
        self.vehicle = VEHICLE if (sx or sy) else 0
        self.write(VEHICLE + 0x44, '<2f', sx, sy)
        self.write(ACTIVE_CAM, '<B', 0)
        self.write(0xB6F1A8, '<H', 39 if look else 4)
        self.write(0xB6F1A3, '<3B', 0, 0, 0)
        self.alpha = alpha
        self.on_screen = screen
        self.removed = False
        self.call(0x611FC0, PED, PLAYER_POS)
        flags = self.read(PED + 0x470, '<I')[0]
        return int(self.removed), int(bool(flags & 8)), self.read(PED + 0x54C, '<I')[0]

    def colliding(self, point, radius, entities):
        self.write(POINT, '<3f', *point)
        self.write(COUNT, '<h', 0)
        self.centres = {}
        head = 0
        for i, (centre, entity_radius) in enumerate(entities):
            entity = ENTITIES + 0x100 * i
            self.uc.mem_write(entity, bytes(0x100))
            self.write(entity + 0x22, '<h', 1000 + i)
            self.write(0xA9B0C8 + 4 * (1000 + i), '<I', MODELS + 0x40 * i)
            self.write(MODELS + 0x40 * i + 0x14, '<I', COLS + 0x40 * i)
            self.write(COLS + 0x40 * i + 0x24, '<f', entity_radius)
            self.centres[entity] = centre
            node = NODES + 8 * i
            self.write(node, '<II', entity, head)
            head = node
        self.write(NODES + 0x3000, '<I', head)
        code = (self.read(SCAN_CODE, '<H')[0] + 1) & 0xFFFF
        self.write(SCAN_CODE, '<H', code)
        # (list, point, radius, 2D, &count, maxNum 2, list out none)
        self.call(0x565000, NODES + 0x3000, POINT, bits(radius), 1, COUNT, 2, 0)
        return self.read(COUNT, '<h')[0]


def prepare(args):
    o = PedAlphaOracle(args.exe)
    rng = random.Random(0x50454441)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open('w', encoding='ascii', newline='\n') as output:
        emit = lambda *v: output.write(' '.join(map(str, v)) + '\n')
        for alpha in list(range(0, 256)) + [300, -5]:
            for fade in (0, 1):
                result = o.step_alpha(alpha & 0xFFFFFFFF, fade)
                emit('A', alpha, fade, result - (1 << 32) if result >= 1 << 31 else result)
        for _ in range(4000):
            px, py = f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-3000, 3000))
            d = rng.choice([rng.uniform(0, 30), rng.uniform(20, 120), rng.uniform(50, 70)])
            a = rng.uniform(0, 6.283)
            x, y = f32(px + d * math.cos(a)), f32(py + d * math.sin(a))
            mult = f32(rng.choice([1.0, 1.0, 0.5, 2.0, rng.uniform(0.3, 3)]))
            gen = f32(rng.choice([1.0, 1.0, rng.uniform(0.5, 1.5)]))
            ped_type = rng.choice([4, 5, 6, 7, 8, 12, 16, 17, 18])
            time = rng.randrange(0, 1 << 30)
            till = time + rng.choice([-5000, -1, 0, 1, 3000, 10000])
            moving = rng.randrange(3) == 0
            sx = f32(rng.uniform(-1, 1)) if moving else 0.0
            sy = f32(rng.uniform(-1, 1)) if moving else 0.0
            case = (x, y, px, py, mult, gen, ped_type, rng.randrange(2), 0, rng.randrange(2),
                    rng.choice([0, 0, 8, 255]), rng.randrange(2), time, till & 0xFFFFFFFF, sx, sy,
                    rng.randrange(2))
            removed, fade_after, till_after = o.manage(case)
            emit('M', *(bits(v) if isinstance(v, float) else v for v in case), removed, fade_after, till_after)
        for _ in range(3000):
            point = tuple(f32(rng.uniform(-50, 50)) for _ in range(3))
            radius = f32(rng.choice([1.0, 0.75, rng.uniform(0.1, 3)]))
            count = rng.randrange(0, 6)
            entities = []
            for _ in range(count):
                centre = tuple(f32(point[k] + rng.uniform(-6, 6)) for k in range(3))
                entities.append((centre, f32(rng.choice([1.0, rng.uniform(0.2, 5)]))))
            if rng.randrange(4) == 0 and entities:
                # Exactly touching: an integer offset of the summed radii (sqrt is exact).
                er = float(rng.choice([1, 2, 3]))
                r_ = float(rng.choice([1, 2]))
                radius = r_
                sign = rng.choice([-1, 1])
                centre = (f32(point[0] + sign * (er + r_)), point[1], point[2]) if rng.randrange(2) else                     (point[0], f32(point[1] + sign * (er + r_)), point[2])
                entities[0] = (centre, er)
            found = o.colliding(point, radius, entities)
            emit('C', *(bits(v) for v in point), bits(radius), count,
                 *(b for centre, r in entities for b in (*(bits(v) for v in centre), bits(r))), found)
    identity(args.exe, [], args.output, SOURCES, None)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    prepare(parser.parse_args())
