"""Run CTaskSimplePlayerOnFoot::PlayerControlFighter (0x687530) of the 1.0 US executable in Unicorn.

Usage: python tools/prepare_fighter_oracle.py <gta_sa.exe> <fixture> [--cases N]

Unmodified: PlayerControlFighter, the CPad queries it calls (GetPedWalkLeftRight / UpDown 0x53FC90 /
0x53FD30, GetTarget 0x540670, GetSprint 0x5407A0, GetDuck 0x540700, DuckJustDown 0x540720),
CGeneral::GetRadianAngleBetweenPoints / LimitRadianAngle and _ftol, on a synthetic pad and ped.
Substituted and recorded: CPedIntelligence::GetTaskFighting (a task whose +0x27 is the last
command), CWeaponInfo::GetWeaponInfo (its m_nWeaponFire), CPlayerPed::GetPadFromPlayer,
CGameLogic::IsPlayerUse2PlayerControls (0x442020, a protected stub in the image; always false: one
player), CTaskSimpleFight::ControlFight (its command), CTaskSimpleDuck::CanPedDuck and
CPedIntelligence::SetTaskDuckSecondary.

A case is a run of frames on the same ped: the stance's step (CPlayerPedData +0x0C / +0x10), the
aiming rotation and the on-foot task's timer (+0x10) carry over. Each fixture line is one frame:
inputs and outputs as key=value pairs. Derived data; it stays in the build directory.
"""
import argparse
import math
from pathlib import Path
import random
import struct

from surfaces_handling_oracle import Oracle
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP

PED, INTEL, PAD, FIGHT, INFO = 0x6000000, 0x6001000, 0x6002000, 0x6003000, 0x6004000
PDATA, MATRIX, TOBJ, TMATRIX, ONFOOT = 0x6005000, 0x6006000, 0x6007000, 0x6008000, 0x6009000
TIME_STEP, CAMERA_ORIENTATION, USE_MOUSE_3RD_PERSON = 0xB7CB5C, 0xB6F178, 0xB6EC2E


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


class FighterOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.uc.mem_map(0x6000000, 0x10000)
        self.frame = {}
        self.calls = []
        # (address: bytes the callee pops besides the return address)
        self.pops = {0x600F30: 0, 0x743C60: 0, 0x609560: 0, 0x442020: 0, 0x61C5E0: 8, 0x692610: 0, 0x601230: 4}
        for address in self.pops:
            self.uc.hook_add(UC_HOOK_CODE, self.stub, begin=address, end=address)

    def stub(self, uc, address, size, user):
        f = self.frame
        sp = uc.reg_read(UC_X86_REG_ESP)
        result = 0
        if address == 0x600F30:
            result = FIGHT
        elif address == 0x743C60:
            result = INFO
        elif address == 0x609560:
            result = PAD
        elif address == 0x61C5E0:
            self.calls.append('control:%d' % self.read(sp + 8, '<I')[0])
        elif address == 0x692610:
            self.calls.append('canduck')
            result = f['canDuck']
        elif address == 0x601230:
            self.calls.append('duck:%d' % self.read(sp + 4, '<I')[0])
        ret, = self.read(sp, '<I')
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + self.pops[address])
        uc.reg_write(UC_X86_REG_EIP, ret)

    def reset(self, c):
        self.uc.mem_write(0x6000000, bytes(0x10000))
        self.write(PED + 0x14, '<I', MATRIX)
        self.write(PED + 0x47C, '<I', INTEL)
        self.write(PED + 0x480, '<I', PDATA)
        self.write(PED + 0x718, '<b', 0)
        self.write(PED + 0x5A0, '<I', 0)
        heading = c['heading']
        right = (math.cos(heading), math.sin(heading), 0.0)
        forward = (-math.sin(heading), math.cos(heading), 0.0)
        self.write(MATRIX, '<3f', *right)
        self.write(MATRIX + 0x10, '<3f', *forward)
        self.write(MATRIX + 0x20, '<3f', 0.0, 0.0, 1.0)
        self.write(MATRIX + 0x30, '<3f', c['px'], c['py'], c['pz'])
        self.write(TOBJ + 0x14, '<I', TMATRIX)
        self.write(TMATRIX + 0x30, '<3f', c['tx'], c['ty'], c['tz'])
        # What the port reads back as floats, as the executable stored them.
        c['right'] = self.read(MATRIX, '<3I')
        c['forward'] = self.read(MATRIX + 0x10, '<3I')

    def run(self, f):
        self.frame = f
        self.calls = []
        self.write(PED + 0x71C, '<I', TOBJ if f['target'] else 0)
        self.write(INFO, '<I', f['fire'])
        self.write(FIGHT + 0x27, '<b', f['last'])
        self.write(TIME_STEP, '<f', f['step'])
        self.write(CAMERA_ORIENTATION, '<I', f['camera'])
        self.write(USE_MOUSE_3RD_PERSON, '<B', f['mouse'])
        self.write(PAD, '<24h', *f['new'])
        self.write(PAD + 0x30, '<24h', *f['old'])
        self.write(PAD + 0x10A, '<hhh', f['mode'], 0, f['disable'])
        self.write(PAD + 0x11A, '<B', f['noDuck'])
        self.call(0x687530, PED, this=ONFOOT)
        moveX, moveY = self.read(PDATA + 0xC, '<II')
        aim, = self.read(PED + 0x55C, '<I')
        timer, = self.read(ONFOOT + 0x10, '<i')
        return self.calls, moveX, moveY, aim, timer


def stick(rng):
    return rng.choice([0, 0, 0, 128, -128, 128, -128, 64, -64, rng.randrange(-128, 129),
                       rng.choice([1, -1, 50, -50, 90, -90, 127, -127, 200, -200])])


def button(rng, chance):
    return rng.choice([255, 128]) if rng.random() < chance else 0


def frame(rng, previous):
    new = [0] * 24
    new[0], new[1] = stick(rng), stick(rng)
    new[6] = button(rng, 0.5)  # right shoulder 1: the target button
    new[4] = button(rng, 0.1)  # left shoulder 1
    new[16] = button(rng, 0.12)  # cross: sprint
    new[18] = button(rng, 0.12)  # left shock: duck
    new[14] = button(rng, 0.05)
    new[21] = button(rng, 0.05)  # ped walk
    return {
        'new': new, 'old': previous,
        'target': int(rng.random() < 0.15), 'fire': rng.choice([0] * 9 + [1, 2]),
        'last': rng.choice([0, 0, 1, 3, 5, 10, 11, 12, 14, 15, -1, -128]),
        'step': rng.choice([1.0, 1.0, 0.5, 1.6666666, rng.uniform(0.1, 3.0)]),
        'camera': bits(rng.uniform(-math.pi, math.pi)),
        'mouse': int(rng.random() < 0.85),
        'mode': rng.choice([0] * 12 + [1, 2, 3, 4]), 'disable': rng.choice([0] * 15 + [1]),
        'noDuck': int(rng.random() < 0.1), 'canDuck': int(rng.random() < 0.7),
    }


FRAME_KEYS = ['target', 'fire', 'last', 'mouse', 'mode', 'disable', 'noDuck', 'canDuck']


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--cases', type=int, default=1500)
    args = parser.parse_args()
    oracle = FighterOracle(args.exe)
    rng = random.Random(0x687530)
    lines = []
    for case in range(args.cases):
        c = {'heading': rng.uniform(-math.pi, math.pi), 'px': rng.uniform(-50, 50), 'py': rng.uniform(-50, 50),
             'pz': rng.uniform(0, 20)}
        c['tx'] = c['px'] + rng.choice([0.5, 1.5, 3.9, 4.1, 8.0, -2.0, -4.5])
        c['ty'] = c['py'] + rng.choice([0.0, 0.5, -3.0, 2.0])
        c['tz'] = c['pz'] + rng.choice([0.0, 0.2, -1.0])
        oracle.reset(c)
        previous = [0] * 24
        # Every twentieth case stands idle with the target button up long enough for the timer to
        # reach 2000 ms (100 frames at a 1.0 time step).
        idle = case % 20 == 0
        for index in range(rng.randrange(95, 110) if idle else rng.randrange(3, 9)):
            f = frame(rng, previous)
            if idle:
                f['new'] = [0] * 24
                f.update(target=0, fire=0, last=0, mode=0, disable=0, step=rng.choice([1.0, 1.0, 0.5, 1.6666666]))
            # Runs of the same stick, so that the step and the timer build up.
            if index and rng.random() < 0.5:
                f['new'][0:2] = previous[0:2]
            calls, moveX, moveY, aim, timer = oracle.run(f)
            fields = ['case=%d' % case, 'frame=%d' % index]
            fields.append('heading=%s' % ','.join('%08x' % v for v in c['right'] + c['forward']))
            fields.append('pos=%s' % ','.join('%08x' % bits(c[k]) for k in ('px', 'py', 'pz', 'tx', 'ty', 'tz')))
            fields += ['%s=%d' % (k, f[k]) for k in FRAME_KEYS]
            fields.append('step=%08x' % bits(f['step']))
            fields.append('camera=%08x' % f['camera'])
            fields.append('new=%s' % ','.join(str(v) for v in f['new']))
            fields.append('old=%s' % ','.join(str(v) for v in f['old']))
            fields.append('calls=' + (','.join(calls) if calls else '-'))
            fields.append('out=%08x,%08x,%08x,%d' % (moveX, moveY, aim, timer))
            lines.append(' '.join(fields))
            previous = f['new']
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    args.fixture.write_text('\n'.join(lines) + '\n', encoding='utf-8')
    print('%d frames' % len(lines))


if __name__ == '__main__':
    main()
