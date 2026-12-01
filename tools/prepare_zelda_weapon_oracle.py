"""Run CTaskSimplePlayerOnFoot::PlayerControlZeldaWeapon (0x687C20) of the 1.0 US executable in Unicorn.

Usage: python tools/prepare_zelda_weapon_oracle.py <gta_sa.exe> <fixture> [--cases N]

Unmodified: PlayerControlZeldaWeapon and the CPad queries it calls (GetPedWalkUpDown /
GetPedWalkLeftRight with and without a ped, 0x53FD30 / 0x53FC90 / 0x540E20 / 0x540DC0, and
DuckJustDown 0x540720), on a synthetic pad. Substituted and recorded: CPedIntelligence::GetTaskUseGun,
CPlayerPed::GetPadFromPlayer, CGameLogic::IsPlayerUse2PlayerControls (0x442020, a protected stub
in the image; always false: one player), CCamera::Using1stPersonWeaponMode,
CTaskSimpleUseGun::ControlGunMove (its vector is recorded), CTaskSimpleDuck::CanPedDuck and
CPedIntelligence::SetTaskDuckSecondary.

Each fixture line is one case: inputs and outputs as key=value pairs. Derived data; it stays in the
build directory.
"""
import argparse
from pathlib import Path
import random

from surfaces_handling_oracle import Oracle
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP

PED, INTEL, PAD, USEGUN, INFO = 0x6000000, 0x6001000, 0x6002000, 0x6003000, 0x6004000
USE_MOUSE_3RD_PERSON, BYTE_B73403 = 0xB6EC2E, 0xB73403


class ZeldaWeaponOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.uc.mem_map(0x6000000, 0x10000)
        self.case = {}
        self.calls = []
        # (address: bytes the callee pops besides the return address)
        self.pops = {0x600F70: 0, 0x609560: 0, 0x442020: 0, 0x50BFF0: 0, 0x61E0C0: 4, 0x692610: 0, 0x601230: 4}
        for address in self.pops:
            self.uc.hook_add(UC_HOOK_CODE, self.stub, begin=address, end=address)

    def stub(self, uc, address, size, user):
        c = self.case
        sp = uc.reg_read(UC_X86_REG_ESP)
        result = 0
        if address == 0x600F70:
            result = USEGUN if c['useGun'] else 0
        elif address == 0x609560:
            result = PAD
        elif address == 0x442020:
            result = 0
        elif address == 0x50BFF0:
            result = c['using1st']
        elif address == 0x61E0C0:
            vector, = self.read(sp + 4, '<I')
            x, y = self.read(vector, '<II')
            self.calls.append('move:%08x,%08x' % (x, y))
        elif address == 0x692610:
            self.calls.append('canduck')
            result = c['canDuck']
        elif address == 0x601230:
            self.calls.append('duck:%d' % self.read(sp + 4, '<I')[0])
        ret, = self.read(sp, '<I')
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + self.pops[address])
        uc.reg_write(UC_X86_REG_EIP, ret)

    def run(self, c):
        self.case = c
        self.calls = []
        self.uc.mem_write(0x6000000, bytes(0x10000))
        self.write(PED + 0xFC, '<I', INFO if c['attached'] else 0)
        self.write(PED + 0x47C, '<I', INTEL)
        self.write(USEGUN + 0x30, '<I', INFO)
        self.write(INFO + 0x18, '<I', 4 if c['firstPerson'] else 0)
        new = [0] * 24
        old = [0] * 24
        new[0], new[1], new[2], new[3] = c['lx'], c['ly'], c['rx'], c['ry']
        new[18], old[18] = c['duckNew'], c['duckOld']
        self.write(PAD, '<24h', *new)
        self.write(PAD + 0x30, '<24h', *old)
        self.write(PAD + 0x10A, '<hhh', c['mode'], 0, c['disable'])
        self.write(PAD + 0x11A, '<B', c['noDuck'])
        self.write(USE_MOUSE_3RD_PERSON, '<B', c['mouse'])
        self.write(BYTE_B73403, '<B', c['b73403'])
        self.call(0x687C20, PED)
        return self.calls


def stick(rng):
    return rng.choice([0, 0, 128, -128, 128, -128, rng.randrange(-128, 129), rng.randrange(-32768, 32768),
                       rng.choice([1, -1, 50, -50, 90, -90, 127, -127, 32767, -32768])])


def generate(rng):
    return {'useGun': int(rng.random() < 0.92), 'attached': int(rng.random() < 0.06),
            'firstPerson': int(rng.random() < 0.3), 'using1st': int(rng.random() < 0.5),
            'mouse': int(rng.random() < 0.85), 'b73403': int(rng.random() < 0.15),
            'mode': rng.choice([0, 0, 0, 0, 1, 2, 3, 4, -1]), 'disable': rng.choice([0] * 9 + [1, 0x100]),
            'noDuck': int(rng.random() < 0.1), 'canDuck': int(rng.random() < 0.7),
            'lx': stick(rng), 'ly': stick(rng), 'rx': stick(rng), 'ry': stick(rng),
            'duckNew': rng.choice([0, 0, 255]), 'duckOld': rng.choice([0, 0, 255])}


KEYS = ['useGun', 'attached', 'firstPerson', 'using1st', 'mouse', 'b73403', 'mode', 'disable', 'noDuck', 'canDuck',
        'lx', 'ly', 'rx', 'ry', 'duckNew', 'duckOld']


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--cases', type=int, default=6000)
    args = parser.parse_args()
    oracle = ZeldaWeaponOracle(args.exe)
    rng = random.Random(0x687C20)
    lines = []
    for _ in range(args.cases):
        c = generate(rng)
        calls = oracle.run(c)
        fields = ['%s=%d' % (k, c[k]) for k in KEYS]
        fields.append('calls=' + (','.join(calls) if calls else '-'))
        lines.append(' '.join(fields))
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    args.fixture.write_text('\n'.join(lines) + '\n', encoding='utf-8')
    print('%d cases' % len(lines))


if __name__ == '__main__':
    main()
