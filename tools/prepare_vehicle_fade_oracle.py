"""Vehicle fade x86 oracle (tests/vehicle_fade_comparison.cpp, docs/notes/car-fade.ru.md).

Runs the executable's own instructions:
- CVehicle::UpdateClumpAlpha (0x6D2980);
- CCarCtrl::PossiblyRemoveVehicle (0x424F80) up to its distance decision: the faded-out removal,
  the removal distance and the fade-out or removal past it.

Substituted: CVisibilityPlugins::GetClumpAlpha / SetClumpAlpha (the case's alpha, recorded),
CVehicle::CanBeDeleted (true), CCranes::IsThisCarBeingTargettedByAnyCrane (false),
CWorld::FindPlayerCentreOfWorld (the case's centre), CEntity::GetIsOnScreen (the case's answer),
CCamera::GetLookDirection (3, forwards), CGarages::IsPointWithinHideOutGarage and
CCarCtrl::IsThisVehicleInteresting (false), CWorld::Remove and the deleting destructor (recorded).
The car is upright (matrix at.z 1), status 2 (simple) with its physics switch time equal to the
clock, so the later stuck-car and wreck rules of the function do not apply. Everything else is the
original instructions, x87 PC=24.

Fixture lines:
  A alpha fadeOut result
  R fadeOut alpha onscreen cx cy px py gen camz ext -> removed fadeout_after
  L gen -> ms_vehicleLod0Dist (CVisibilityPlugins::SetRenderWareCamera 0x73291E..0x732936)
"""
import argparse
import math
import random
from pathlib import Path

from surfaces_handling_oracle import Oracle, bits, f32, identity
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_FPCW

SOURCES = {}
VEHICLE = 0x3060000
CLUMP = 0x3061000
MATRIX = 0x3062000
PLAYER_POS = 0x3063000
VTABLE = 0x3064000
DESTRUCTOR = 0x3064100
TIME = 0xB7CB84
GEN_MULT = 0xB6F11C
CAM_FRONT_Z = 0xB6F9B4
ACTIVE_CAM = 0xB6F081


class VehicleFadeOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.alpha = 255
        self.set_alpha = None
        self.on_screen = 0
        self.removed = False
        self.uc.mem_write(DESTRUCTOR, b'\xc3')
        for address in (0x732B20, 0x732B00, 0x6D1180, 0x6F4000, 0x56E250, 0x534540, 0x50AE90,
                        0x448900, 0x423EA0, 0x563280, DESTRUCTOR):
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
        elif address == 0x6D1180:    # CVehicle::CanBeDeleted, thiscall
            result = 1
        elif address == 0x56E250:    # FindPlayerCentreOfWorld(player), cdecl
            result = PLAYER_POS
        elif address == 0x534540:    # CEntity::GetIsOnScreen, thiscall
            result = self.on_screen
        elif address == 0x50AE90:    # CCamera::GetLookDirection, thiscall
            result = 3
        elif address == 0x563280:    # CWorld::Remove(entity), cdecl
            self.removed = True
        elif address == DESTRUCTOR:  # the deleting destructor, thiscall (flags)
            pop = 4
        ret = self.read(sp, '<I')[0]
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def step_alpha(self, alpha, fade_out):
        self.uc.mem_write(VEHICLE, bytes(0x800))
        self.alpha = alpha
        self.set_alpha = None
        self.write(VEHICLE + 0x18, '<I', CLUMP)
        self.write(VEHICLE + 0x42A, '<B', 4 if fade_out else 0)
        self.call(0x6D2980, this=VEHICLE)
        return self.set_alpha

    def lod0(self, gen):
        self.write(GEN_MULT, '<f', gen)
        self.uc.reg_write(UC_X86_REG_ESP, 0x20f0000)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7f)
        self.uc.emu_start(0x73291E, 0x732936)
        return self.read(0xC88040, '<I')[0]

    def possibly_remove(self, case):
        fade, alpha, screen, cx, cy, px, py, gen, camz, ext = case
        self.uc.mem_write(VEHICLE, bytes(0x800))
        self.uc.mem_write(MATRIX, bytes(0x48))
        self.write(VEHICLE, '<I', VTABLE)
        self.write(VTABLE, '<I', DESTRUCTOR)
        self.write(VEHICLE + 0x14, '<I', MATRIX)
        self.write(MATRIX + 0x28, '<f', 1.0)
        self.write(MATRIX + 0x30, '<3f', cx, cy, 0.0)
        self.write(VEHICLE + 0x18, '<I', CLUMP)
        self.write(VEHICLE + 0x22, '<H', 400)
        self.write(VEHICLE + 0x36, '<B', (2 << 3) | 2)
        self.write(VEHICLE + 0x42A, '<B', 4 if fade else 0)
        self.write(VEHICLE + 0x4A6, '<h', ext)
        self.write(TIME, '<I', 100000)
        self.write(VEHICLE + 0x3B0, '<I', 100000)
        self.write(PLAYER_POS, '<3f', px, py, 0.0)
        self.write(GEN_MULT, '<f', gen)
        self.write(CAM_FRONT_Z, '<f', camz)
        self.write(ACTIVE_CAM, '<B', 0)
        self.write(0xB6F1A3, '<3B', 0, 0, 0)
        self.alpha = alpha
        self.on_screen = screen
        self.removed = False
        self.call(0x424F80, VEHICLE)
        flags = self.read(VEHICLE + 0x42A, '<B')[0]
        return int(self.removed), int(bool(flags & 4))


def prepare(args):
    o = VehicleFadeOracle(args.exe)
    rng = random.Random(0x56464144)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open('w', encoding='ascii', newline='\n') as output:
        emit = lambda *v: output.write(' '.join(map(str, v)) + '\n')
        for alpha in list(range(0, 256)) + [300, -5]:
            for fade in (0, 1):
                result = o.step_alpha(alpha & 0xFFFFFFFF, fade)
                emit('A', alpha, fade, result - (1 << 32) if result >= 1 << 31 else result)
        for n in range(6000):
            px, py = f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-3000, 3000))
            gen = f32(rng.choice([1.0, 1.0, rng.uniform(0.5, 1.5)]))
            camz = f32(rng.choice([0.0, -0.2, -0.9, f32(-0.9) - 1e-7, -0.95, rng.uniform(-1, 1)]))
            ext = rng.choice([0, 0, 0, 100, 170, 171, 300, -20])
            limits = [45.0, 70.0, 170.0 * gen, max(ext, 170) * 45.0 / 170.0, max(ext, 170) * gen]
            if n % 3 == 0:
                # Right at a limit: the strict comparison and the rounding of 170 * d / 170.
                d = f32(rng.choice(limits) + rng.choice([0.0, 1e-5, -1e-5, 2e-5]))
                a = rng.choice([0.0, math.pi / 2, math.pi, -math.pi / 2])
            else:
                d = rng.uniform(0, 260)
                a = rng.uniform(0, 6.283)
            cx, cy = f32(px + d * math.cos(a)), f32(py + d * math.sin(a))
            fade = rng.randrange(2)
            alpha = rng.choice([0, 0, 8, 128, 255])
            case = (fade, alpha, rng.randrange(2), cx, cy, px, py, gen, camz, ext)
            removed, fade_after = o.possibly_remove(case)
            emit('R', *(bits(v) if isinstance(v, float) else v for v in case), removed, fade_after)
        for n in range(2000):
            gen = f32(rng.choice([1.0, 0.5, 2.0, rng.uniform(0.2, 3.0), rng.uniform(0.9, 1.1)]))
            emit('L', bits(gen), o.lod0(gen))
    identity(args.exe, [], args.output, SOURCES, None)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    prepare(parser.parse_args())
