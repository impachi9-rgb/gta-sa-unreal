"""Player motion group oracle: CPlayerPed::ProcessAnimGroups (0x6098F0) of the 1.0 US executable.

The function runs unmodified on a synthetic CPlayerPed (+0x480 CPlayerPedData, +0x4D4
m_nAnimGroup, +0x4F4 m_pWeaponObject, +0x598 m_nPedType, +0x22 model index). The services it
calls answer from the case: CCam::Using3rdPersonMouseCam, CPed::CanStrafeOrMouseControl,
CVisibilityPlugins::GetClumpModelInfo (a fake model info whose GetModelType, vtable +0x10,
returns the case's type and whose +0x24 holds the weapon type), CPedIntelligence::GetTaskJetPack,
CPedClothesDesc::GetIsWearingBalaclava, CClothes::GetDefaultPlayerMotionGroup and the ped model
info's m_nAnimType (CModelInfo::ms_modelInfoPtrs, 0xA9B0C8). ReApplyMoveAnims (0x609650) is
recorded, not run. The weapon info of the second half is a non-melee one, with both anim block
references 0, so the melee block code (not ported) makes no call; any call to it fails the run.

Each line: current group, heading bits, mouse cam, can strafe, has weapon object, model type,
weapon type, jetpack, balaclava, ped type, model anim type, default motion group, then the
group the function leaves and whether it called ReApplyMoveAnims.
"""
import argparse
import math
import random
import struct
from pathlib import Path

from surfaces_handling_oracle import Oracle, bits, f32, identity
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP

PROCESS_ANIM_GROUPS = 0x6098F0
REAPPLY = 0x609650
PED = 0x4000000
PLAYER_DATA = 0x4001000
WEAPON_MI = 0x4002000
WEAPON_VTABLE = 0x4002100
GET_MODEL_TYPE = 0x4002200
PED_MI = 0x4003000
WEAPON_INFO = 0x4004000
CLOTHES = 0x4005000
INTELLIGENCE = 0x4006000
WEAPON_OBJECT = 0x4007000
MODEL_INFO_PTRS = 0xA9B0C8

SERVICES = {
    0x50A850: 'mousecam', 0x5DF090: 'strafe', 0x732AC0: 'clumpmi', 0x601110: 'jetpack',
    0x5A7950: 'balaclava', 0x5A81B0: 'default', REAPPLY: 'reapply', 0x5E6580: 'skill',
    0x743C60: 'weaponinfo', GET_MODEL_TYPE: 'modeltype',
}
FORBIDDEN = (0x4D3A30, 0x4087E0, 0x4D3FB0, 0x4D3FD0, 0x4D3940)


class AnimGroupsOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.uc.mem_map(0x4000000, 0x10000)
        self.case = {}
        self.reapplied = 0
        for address in SERVICES:
            self.uc.hook_add(UC_HOOK_CODE, self.service, begin=address, end=address)
        for address in FORBIDDEN:
            self.uc.hook_add(UC_HOOK_CODE, self.forbidden, begin=address, end=address)

    def forbidden(self, uc, address, size, data):
        raise RuntimeError(f'melee anim block call {address:x}')

    def service(self, uc, address, size, data):
        c = self.case
        name = SERVICES[address]
        result = 0
        if name == 'mousecam':
            result = c['mouse']
        elif name == 'strafe':
            result = c['strafe']
        elif name == 'clumpmi':
            result = WEAPON_MI
        elif name == 'modeltype':
            result = c['model_type']
        elif name == 'jetpack':
            result = INTELLIGENCE if c['jetpack'] else 0
        elif name == 'balaclava':
            result = c['balaclava']
        elif name == 'default':
            result = c['default']
        elif name == 'reapply':
            self.reapplied += 1
        elif name == 'skill':
            result = 1
        elif name == 'weaponinfo':
            result = WEAPON_INFO
        sp = uc.reg_read(UC_X86_REG_ESP)
        uc.reg_write(UC_X86_REG_EAX, result & 0xFFFFFFFF)
        uc.reg_write(UC_X86_REG_ESP, sp + 4)
        uc.reg_write(UC_X86_REG_EIP, self.read(sp, '<I')[0])

    def run(self, c):
        self.case = c
        self.reapplied = 0
        self.uc.mem_write(0x4000000, bytes(0x8000))
        self.write(PED + 0x480, '<I', PLAYER_DATA)
        self.write(PED + 0x47C, '<I', INTELLIGENCE)
        self.write(PED + 0x4D4, '<i', c['current'])
        self.write(PED + 0x4F4, '<I', WEAPON_OBJECT if c['object'] else 0)
        self.write(PED + 0x598, '<i', c['ped_type'])
        self.write(PED + 0x22, '<h', 0)
        self.write(PED + 0x718, '<b', 0)
        self.write(PED + 0x5A0, '<i', 22)
        self.write(PLAYER_DATA + 0x4, '<I', CLOTHES)
        self.write(PLAYER_DATA + 0x50, '<I', c['heading'])
        self.write(WEAPON_MI, '<I', WEAPON_VTABLE)
        self.write(WEAPON_VTABLE + 0x10, '<I', GET_MODEL_TYPE)
        self.write(WEAPON_MI + 0x24, '<i', c['weapon'])
        self.write(PED_MI + 0x24, '<i', c['model_anim'])
        self.write(MODEL_INFO_PTRS, '<I', PED_MI)
        self.write(WEAPON_INFO, '<I', 1)  # eWeaponFire: instant hit
        self.call(PROCESS_ANIM_GROUPS, this=PED)
        return self.read(PED + 0x4D4, '<i')[0], self.reapplied


HEADINGS = [0.0, f32(-0.8726646304130554), f32(0.8726646304130554), 1.0, -1.0, math.pi, -math.pi / 2,
            float('inf'), float('-inf')]


def heading_bits(rng):
    r = rng.random()
    if r < 0.05:
        return 0x7FC00000  # NaN
    if r < 0.45:
        value = rng.choice(HEADINGS)
        b = bits(value)
        if rng.random() < 0.3 and math.isfinite(value) and value != 0.0:
            b += rng.choice((-1, 1))  # the neighbouring floats of the limits
        return b & 0xFFFFFFFF
    return bits(f32(rng.uniform(-3.2, 3.2)))


def main():
    p = argparse.ArgumentParser()
    p.add_argument('exe', type=Path)
    p.add_argument('output', type=Path)
    a = p.parse_args()
    o = AnimGroupsOracle(a.exe)
    rng = random.Random(0x6098F0)
    weapons = [0, 1, 4, 5, 6, 7, 8, 9, 0x16, 0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1E, 0x1F, 0x20, 0x21, 0x22, 0x23,
               0x24, 0x25, 0x26, 0x27, 0x2E]
    a.output.parent.mkdir(parents=True, exist_ok=True)
    with a.output.open('w', encoding='ascii') as out:
        for case in range(6000):
            c = {
                'current': rng.choice(list(range(0x36, 0x47)) + [0, 0x4C, rng.randrange(0, 130)]),
                'heading': heading_bits(rng),
                'mouse': rng.randrange(2),
                'strafe': rng.randrange(2),
                'object': int(rng.random() < 0.7),
                'model_type': rng.choice([4, 4, 4, 1, 5]),
                'weapon': rng.choice(weapons) if rng.random() < 0.9 else rng.randrange(-2, 60),
                'jetpack': int(rng.random() < 0.15),
                'balaclava': int(rng.random() < 0.2),
                'ped_type': rng.choice([0, 0, 1, 2]),
                'model_anim': rng.choice([0x36, 0x36, 0x37, 0x38, 0x3C, 0]),
                'default': rng.choice([0x36, 0x36, 0x37, 0x38]),
            }
            group, reapplied = o.run(c)
            fields = [c['current'], c['heading'], c['mouse'], c['strafe'], c['object'], c['model_type'], c['weapon'],
                      c['jetpack'], c['balaclava'], c['ped_type'], c['model_anim'], c['default'], group, reapplied]
            out.write(' '.join(map(str, fields)) + '\n')
    identity(a.exe, [], a.output, {}, None)


if __name__ == '__main__':
    main()
