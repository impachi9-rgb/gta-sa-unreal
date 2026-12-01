"""Ped shadows x86 oracle (tests/ped_shadows_comparison.cpp, docs/notes/ped-shadows.ru.md).

Runs the executable's own CShadows::CalcPedShadowValues (0x7076C0),
CShadows::StoreShadowForPedObject (0x707B40), CShadows::StoreRealTimeShadow (0x707CA0) with
CRealTimeShadow::SetLightProperties, RwFrameRotate and RenderWare's reciprocal square root table
built by its own start-up code (0x7EDE90), and CRealTimeShadowManager::DoShadowThisFrame,
GetRealTimeShadow, ReturnRealTimeShadow and Update (0x706BA0, 0x706970, 0x705B30, 0x706AB0).

Substituted: CPed::GetBonePosition (the case's bone), FindPlayerPed, CCamera::IsSphereVisible
and Fx_c::GetFxQuality (the case's answers), CRealTimeShadow::DrawBorderAroundTexture,
CShadowCamera::SetLight and CRealTimeShadow::Update (raster work), CRealTimeShadow's
SetShadowedObject (0x706520) only as far as it sets m_pOwner (its bounding spheres are RW
geometry), StoreRealTimeShadow inside Update (recorded, run separately above), and the RW
allocator the table builder calls. Everything else is the original instructions, x87 PC=24.
"""
import argparse
import math
import random
import struct
from pathlib import Path

from surfaces_handling_oracle import Oracle, bits, f32, identity
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

PED = 0x3060000
OTHER_PED = 0x3061000
RT_SHADOW = 0x3070000
LIGHT = 0x3071000
FRAME = 0x3072000
ENGINE = 0x3080000
RSQRT_MODULE = 0x100
MATRIX_MODULE = 0x200
ALLOC_STUB = 0x3000300
HEAP = 0x30C0000
SCRATCH = 0x3050000
SLOTS = 0x30B0000          # sixteen fake CRealTimeShadow objects, 0x100 apart
OWNERS = 0x30D0000         # fake owners, 0x800 apart
VEHICLE = 0x30E0000
MANAGER = 0xC40350
SUN = 0xB7CA50
STORED = 0xB79FD0
STRENGTH = 0xB7C4E8
CAMERA_MATRIX = 0xB6F03C
CAMERA_POS = 0xB6F02C
SHADOW_COUNT = 0xC403DC


class ShadowOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.bone = (0.0, 0.0, 0.0)
        self.player = PED
        self.visible = 1
        self.fx = 2
        self.heap = HEAP
        self.stores = []
        hooks = [0x5E4280, 0x56E210, 0x420D40, 0x705A00, 0x705520, ALLOC_STUB, 0x49EA50, 0x706520, 0x706600]
        for address in hooks:
            self.uc.hook_add(UC_HOOK_CODE, self.stub, begin=address, end=address)
        self.store_hook = None
        # The RW engine: the matrix module's flags and the generic multiply (0x7F16FC..0x7F1741),
        # the vector module's tables from its own open (0x7EDE90).
        self.write(0xC97B24, '<I', ENGINE)
        self.write(0xC97934, '<I', RSQRT_MODULE)
        self.write(0xC979BC, '<I', MATRIX_MODULE)
        self.write(ENGINE + 0x134, '<I', ALLOC_STUB)
        self.write(ENGINE + MATRIX_MODULE + 4, '<I', 0x20000)
        self.write(ENGINE + MATRIX_MODULE + 8, '<I', 0x7F12F0)
        self.call(0x7EDE90, 0, RSQRT_MODULE)
        # The static initialiser that squares MAX_DISTANCE_PED_SHADOWS into 0xC4B6B0.
        self.call(0x854A60)
        # The light's frame is its own root, already in the dirty list (RwFrameUpdateObjects).
        self.write(RT_SHADOW + 0x28, '<I', LIGHT)
        self.write(LIGHT + 4, '<I', FRAME)
        self.write(FRAME + 0xA0, '<I', FRAME)
        self.write(FRAME + 3, '<B', 3)
        self.write(RT_SHADOW + 0x10, '<B', 1)
        self.write(RT_SHADOW + 0x18, '<I', 0x1234)
        self.write(CAMERA_MATRIX, '<I', 0)
        self.write(STORED, '<I', 0)

    def stub(self, uc, address, size, data):
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda i: self.read(sp + 4 + 4 * i, '<I')[0]
        pop = 0
        result = 0
        if address == 0x5E4280:      # CPed::GetBonePosition(out, bone, update), thiscall
            self.write(arg(0), '<3f', *self.bone)
            result = arg(0)
            pop = 12
        elif address == 0x56E210:    # FindPlayerPed(-1), cdecl
            result = self.player
        elif address == 0x420D40:    # CCamera::IsSphereVisible(centre, radius), thiscall
            result = self.visible
            pop = 8
        elif address == 0x705A00:    # DrawBorderAroundTexture(colour), thiscall
            pop = 4
        elif address == 0x705520:    # CShadowCamera::SetLight(light), thiscall
            pop = 4
        elif address == ALLOC_STUB:  # RwMalloc(size, hint), cdecl
            result = self.heap
            self.heap += arg(0)
        elif address == 0x49EA50:    # Fx_c::GetFxQuality, thiscall
            result = self.fx
        elif address == 0x706520:    # SetShadowedObject(entity): m_pOwner only
            self.write(uc.reg_read(UC_X86_REG_ECX), '<I', arg(0))
            result = 1
            pop = 4
        elif address == 0x706600:    # CRealTimeShadow::Update: raster work
            result = 0
        ret = self.read(sp, '<I')[0]
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def record_store(self, uc, address, size, data):
        sp = uc.reg_read(UC_X86_REG_ESP)
        owner = self.read(sp + 4, '<I')[0]
        shadow = self.read(owner + 0x134, '<I')[0]
        slot = (shadow - SLOTS) // 0x100 if shadow else -1
        self.stores.append((slot, (owner - OWNERS) // 0x800, self.read(shadow + 5, '<b')[0] if shadow else 0))
        uc.reg_write(UC_X86_REG_ESP, sp + 4)
        uc.reg_write(UC_X86_REG_EIP, self.read(sp, '<I')[0])

    def stored(self):
        return (self.read(SHADOW_COUNT, '<H')[0], *self.read(0xC40430, '<3I'), *self.read(0xC4043C, '<4I'),
                self.read(0xC4045C, '<h')[0], *self.read(0xC4045E, '<4B'), *self.read(0xC4044C, '<2I'),
                self.read(0xC40454, '<I')[0], self.read(0xC40458, '<I')[0], self.read(0xC40462, '<B')[0] & 5)

    def ped(self, address, position, ped_type=3):
        self.uc.mem_write(address, bytes(0x800))
        self.write(address + 4, '<3f', *position)
        self.write(address + 0x36, '<B', ped_type)


def sun_vector(rng):
    kind = rng.randrange(10)
    if kind < 6:
        # CTimeCycle::CalcColoursForPoint's vector for a minute of the day (0x560A7A).
        angle = f32(rng.randrange(1440) * f32(math.pi * 2 / 1440))
        v = [f32(f32(math.sin(angle)) + f32(0.7)), f32(-0.7), f32(f32(0.2) - f32(math.cos(angle)))]
        n = f32(1.0 / math.sqrt(f32(f32(v[0] * v[0]) + f32(v[1] * v[1]) + f32(v[2] * v[2]))))
        return [f32(n * c) for c in v]
    if kind < 9:
        return [f32(rng.uniform(-1, 1)) for _ in range(3)]
    return rng.choice([[0.0, 0.0, 1.0], [1.0, 0.0, 0.0], [0.0, -1.0, 0.0], [-0.5, 0.5, 0.0]])


def main():
    p = argparse.ArgumentParser()
    p.add_argument('exe', type=Path)
    p.add_argument('output', type=Path)
    p.add_argument('--upstream', type=Path)
    a = p.parse_args()
    o = ShadowOracle(a.exe)
    rng = random.Random(0x50ED5AD0)
    a.output.parent.mkdir(parents=True, exist_ok=True)
    with a.output.open('w', encoding='ascii') as out:
        # CalcPedShadowValues.
        for _ in range(3000):
            sun = sun_vector(rng)
            o.call(0x7076C0, *[bits(c) for c in sun], *[SCRATCH + 4 * i for i in range(6)])
            out.write('V ' + ' '.join(str(bits(c)) for c in sun) + ' ' +
                      ' '.join(map(str, o.read(SCRATCH, '<6I'))) + '\n')
        # StoreShadowForPedObject.
        for case in range(4000):
            camera = [f32(rng.uniform(-3000, 3000)) for _ in range(3)]
            radius = rng.choice([rng.uniform(0, 20), rng.uniform(7, 8), 7.5, 15.0, rng.uniform(14.9, 15.1)])
            heading = rng.uniform(0, 2 * math.pi)
            bone = [f32(camera[0] + radius * math.cos(heading)), f32(camera[1] + radius * math.sin(heading)),
                    f32(camera[2] + rng.uniform(-5, 5))]
            if case % 8 == 0:
                # Exactly on the fade start or the limit: whole-metre camera, axis-aligned offset.
                camera = [float(rng.randrange(-3000, 3000)) for _ in range(3)]
                d = rng.choice([7.5, 15.0, 7.5 - 2 ** -20, 15.0 - 2 ** -19])
                axis = rng.randrange(4)
                bone = [camera[0] + (d if axis == 0 else -d if axis == 1 else 0.0),
                        camera[1] + (d if axis == 2 else -d if axis == 3 else 0.0), camera[2]]
            values = [f32(rng.uniform(-2, 2)) for _ in range(6)]
            strength = rng.choice([0, 1, 40, 64, 80, 100, 128, 200, 255, rng.randrange(256), 300, 32767])
            is_player = rng.randrange(3) == 0
            visible = rng.randrange(4) != 0
            o.ped(PED, [f32(bone[0] + 0.1), f32(bone[1] - 0.2), f32(bone[2] - 1.0)])
            o.bone = bone
            o.player = PED if is_player else OTHER_PED
            o.visible = int(visible)
            o.write(CAMERA_POS, '<3f', *camera)
            o.write(STRENGTH, '<h', strength)
            o.write(SHADOW_COUNT, '<H', 0)
            o.call(0x707B40, PED, *[bits(v) for v in values])
            out.write('B ' + ' '.join(map(str, [*map(bits, camera), *map(bits, bone), *map(bits, values), strength,
                                                int(is_player), int(visible), *o.stored()])) + '\n')
        # StoreRealTimeShadow.
        for case in range(4000):
            camera = [f32(rng.uniform(-3000, 3000)) for _ in range(3)]
            radius = rng.choice([rng.uniform(0, 20), rng.uniform(7, 8), 7.5, 15.0])
            heading = rng.uniform(0, 2 * math.pi)
            position = [f32(camera[0] + radius * math.cos(heading)), f32(camera[1] + radius * math.sin(heading)),
                        f32(camera[2] + rng.uniform(-5, 5))]
            if case % 8 == 0:
                camera = [float(rng.randrange(-3000, 3000)) for _ in range(3)]
                d = rng.choice([7.5, 15.0, 7.5 - 2 ** -20])
                position = [camera[0] + d, camera[1], camera[2]]
            is_ped = rng.randrange(4) != 0
            bone = [f32(position[0] + rng.uniform(-0.3, 0.3)), f32(position[1] + rng.uniform(-0.3, 0.3)),
                    f32(position[2] + rng.uniform(-1, 1))]
            sun = sun_vector(rng)
            strength = rng.choice([0, 40, 80, 100, 128, 255, rng.randrange(256)])
            fade = rng.choice([0, 3, 50, 99, 100, rng.randrange(101), -3])
            is_player = rng.randrange(3) == 0
            visible = rng.randrange(4) != 0
            o.ped(PED, position, 3 if is_ped else 2)
            o.write(PED + 0x134, '<I', RT_SHADOW)
            o.write(RT_SHADOW + 5, '<b', fade)
            o.bone = bone
            o.player = PED if is_player else OTHER_PED
            o.visible = int(visible)
            o.write(CAMERA_POS, '<3f', *camera)
            o.write(STRENGTH, '<h', strength)
            o.write(SUN, '<3f', *sun)
            o.write(SHADOW_COUNT, '<H', 0)
            o.call(0x707CA0, PED, *[0] * 6)
            frame = o.read(FRAME + 0x10, '<16I')
            out.write('R ' + ' '.join(map(str, [*map(bits, camera), *map(bits, position), int(is_ped), *map(bits, bone),
                                                *map(bits, sun), strength, fade, int(is_player), int(visible),
                                                *frame[0:3], *frame[4:7], *frame[8:11], *o.stored()])) + '\n')
        # CRealTimeShadowManager over sequences of frames.
        o.store_hook = o.uc.hook_add(UC_HOOK_CODE, o.record_store, begin=0x707CA0, end=0x707CA0)
        for sequence in range(300):
            owners = rng.randrange(1, 24)
            kinds = []
            for i in range(owners):
                kinds.append(1 if rng.randrange(8) else 0)
                o.uc.mem_write(OWNERS + 0x800 * i, bytes(0x800))
                o.write(OWNERS + 0x800 * i + 0x36, '<B', 3 if kinds[-1] else 2)
                o.write(OWNERS + 0x800 * i + 0x598, '<I', 0 if i == 0 else rng.choice([4, 5, 6, 7]))
            o.write(MANAGER, '<2B', 1, 0)
            for slot in range(16):
                o.uc.mem_write(SLOTS + 0x100 * slot, bytes(0x100))
                o.write(MANAGER + 4 + 4 * slot, '<I', SLOTS + 0x100 * slot)
            o.uc.mem_write(VEHICLE, bytes(0x100))
            o.write(0xB7CD74, '<B', 0)
            o.write(0xB7CD98, '<I', OWNERS)
            out.write(f'S {owners} ' + ' '.join(map(str, kinds)) + '\n')
            # Owners asked for every frame (they reach full fade), the rest at random.
            steady = [i for i in range(owners) if rng.randrange(3) == 0]
            for frame in range(rng.randrange(10, 120)):
                o.fx = rng.choice([3, 3, 3, 2, 2, 1, 0]) if frame % 17 == 0 or frame == 0 else o.fx
                driving = rng.randrange(6) == 0
                speed = rng.choice([0.0, 0.2, 0.3, 0.31, 1.0])
                o.write(OWNERS + 0x46C, '<I', 0x100 if driving else 0)
                o.write(OWNERS + 0x58C, '<I', VEHICLE if rng.randrange(5) else 0)
                o.write(VEHICLE + 0x44, '<3f', f32(speed), 0.0, 0.0)
                calls = []
                for who in steady:
                    if frame < 60 or rng.randrange(4):
                        o.call(0x706BA0, OWNERS + 0x800 * who, this=MANAGER)
                        calls.append(who)
                for _ in range(rng.randrange(0, owners + 3)):
                    who = rng.randrange(owners)
                    o.call(0x706BA0, OWNERS + 0x800 * who, this=MANAGER)
                    calls.append(who)
                returned = -1
                if rng.randrange(12) == 0:
                    who = rng.randrange(owners)
                    shadow = o.read(OWNERS + 0x800 * who + 0x134, '<I')[0]
                    if shadow:
                        o.call(0x705B30, shadow, this=MANAGER)
                        returned = who
                o.stores.clear()
                o.call(0x706AB0, this=MANAGER)
                state = []
                for slot in range(16):
                    owner = o.read(SLOTS + 0x100 * slot, '<I')[0]
                    state += [(owner - OWNERS) // 0x800 if owner else -1, o.read(SLOTS + 0x100 * slot + 5, '<b')[0]]
                held = [o.read(OWNERS + 0x800 * i + 0x134, '<I')[0] for i in range(owners)]
                held = [(h - SLOTS) // 0x100 if h else -1 for h in held]
                out.write('F ' + ' '.join(map(str, [o.fx, int(driving), int(o.read(OWNERS + 0x58C, '<I')[0] != 0),
                                                    bits(f32(speed)), len(calls), *calls, returned, len(o.stores),
                                                    *[x for s in o.stores for x in s], *state, *held])) + '\n')
    # No upstream code is adapted; gta-reversed served as a name map only.
    identity(a.exe, [], a.output, {}, None)


if __name__ == '__main__':
    main()
