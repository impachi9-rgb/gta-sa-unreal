"""The melee sounds HandlePedSwing/HandlePedHit ask for, by executing them in Unicorn.

tools/prepare_fight_oracle.py writes them into the fight fixture ("soundplan" lines), which
checks Source/SaGameCore/Private/FightAudio.cpp for every weapon, event and selector.
"""

import struct
from prepare_fight_oracle import FightOracle, BASE, PED, TARGET, WEAPON_INFO
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_ECX, UC_X86_REG_EAX, UC_X86_REG_EIP

AUDIO = BASE + 0xD000
HOOKS = {
    0x4D88C0: 8,
    0x506D90: 0,
    0x4D9C10: 0,
    0x4EFE50: 56,
    0x4EF820: 4,
    0x4EFB10: 4,
    0x4EF2B0: 8,
    0x506EB0: 40,
    0x4DA510: 0,
}


class AudioOracle(FightOracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.plays = []
        self.ranges = []
        self.maximum = False
        for a in HOOKS:
            self.uc.hook_add(UC_HOOK_CODE, self.host_audio, begin=a, end=a)
        self.write(0xBD00F8, "<I", BASE + 0xC000)
        self.uc.mem_write(BASE + 0xC000, bytes(256))
        self.write(AUDIO + 0x94, "<I", PED)

    def host_audio(self, uc, a, size, user):
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda n: self.read(sp + 4 + n * 4, "<I")[0]
        result = 0
        if a == 0x4D88C0:
            result = 1
        elif a == 0x4D9C10:
            self.ranges.append((arg(0), arg(1)))
            result = arg(1) if self.maximum else arg(0)
        elif a == 0x4EFE50:
            self.plays.append(list(self.read(sp + 4, "<14I")))
        elif a == 0x4DA510:
            uc.reg_write(UC_X86_REG_EIP, BASE + 0xF000)
            return
        ret = self.read(sp, "<I")[0]
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + HOOKS[a])
        uc.reg_write(UC_X86_REG_EIP, ret)

    def plan(self, w, e, other, maximum=False, swing=61):
        self.plays = []
        self.ranges = []
        self.maximum = maximum
        self.write(PED + 0x5A0, "<I", w)
        self.write(TARGET + 0x36, "<B", 3 if other else 2)
        if e == 60:
            self.call(0x4E1A40, 60, swing, 0, this=AUDIO)
        else:
            self.call(0x4E1CC0, e, TARGET, 0, 0, 0, this=AUDIO)
        return self.plays, self.ranges
