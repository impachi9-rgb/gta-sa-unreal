"""Run the 1.0 US heading turn of a ped in Unicorn and write a fixture for
tests/ped_heading_comparison.cpp (bug 320, docs/notes/ped-heading.ru.md).

Executes CPed::CalculateNewVelocity from 0x5E4C50 to 0x5E4F3D (the heading turn, before the
slope and the anim shift) and CTaskSimpleAchieveHeading::ProcessPed's end test on a synthetic
ped: m_fHeadingCurrent, m_fHeadingGoal, m_fHeadingChangeRate, the turn factor (+0x564),
m_nMoveState, m_nPedType, m_ePedState and the in-the-air flags, with CTimer::ms_fTimeStep
set. CGeneral::LimitRadianAngle runs as original code; CPedIntelligence::GetTaskUseGun and
GetTaskFighting are Python stubs answering the case's flags. Single steps over random states,
then sequences of steps towards goals that flip side, as a ped wedged between two cars sees
them. Only generated data is written; no executable bytes are stored. Needs unicorn.

Usage: python tools/prepare_ped_heading_oracle.py <gta_sa.exe> <fixture.txt> [--seed N]
"""
import argparse
import hashlib
import math
from pathlib import Path
import random
import struct

from exe_disasm import Image
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_FPCW

EXE_HASH = '237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059'
CALCULATE_NEW_VELOCITY, HEADING_END = 0x5E4C50, 0x5E4F3D
LIMIT_RADIAN_ANGLE = 0x53CB50
GET_TASK_FIGHTING, GET_TASK_USE_GUN = 0x600F30, 0x600F70
TIME_STEP = 0xB7CB5C
RETURN = 0x3000000
STACK = 0x20F0000
PED = 0x5000000
INTELLIGENCE = 0x5001000


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


class Oracle:
    def __init__(self, executable):
        if hashlib.sha256(executable.read_bytes()).hexdigest() != EXE_HASH:
            raise ValueError('Executable bytes differ from the reviewed 1.0 US image')
        image = Image(executable)
        self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        self.uc.mem_map(0x400000, 0x1200000)
        self.uc.mem_map(0x2000000, 0x100000)
        self.uc.mem_map(RETURN, 0x1000)
        self.uc.mem_map(PED, 0x10000)
        for va, size, raw in image.sections:
            self.uc.mem_write(va, image.data[raw:raw + size])
        self.uc.mem_write(RETURN, b'\xC3' * 0x10)
        self.flags = {'useGun': False, 'fighting': False}
        for address, name in ((GET_TASK_FIGHTING, 'fighting'), (GET_TASK_USE_GUN, 'useGun')):
            self.uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, _, n=name: self.task(uc, n), begin=address, end=address)

    def task(self, uc, name):
        sp = uc.reg_read(UC_X86_REG_ESP)
        uc.reg_write(UC_X86_REG_EAX, 0x7000 if self.flags[name] else 0)
        uc.reg_write(UC_X86_REG_EIP, struct.unpack('<I', uc.mem_read(sp, 4))[0])
        uc.reg_write(UC_X86_REG_ESP, sp + 4)

    def run(self, address, until, ecx=None, args=()):
        self.uc.mem_write(STACK, struct.pack('<' + 'I' * (len(args) + 1), RETURN, *args))
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        if ecx is not None:
            self.uc.reg_write(UC_X86_REG_ECX, ecx)
        self.uc.emu_start(address, until, count=100_000)
        if self.uc.reg_read(UC_X86_REG_EIP) != until:
            raise RuntimeError(f'{address:x} did not reach {until:x}')

    def step(self, case, state):
        """One turn: case inputs, state (current, goal, factor, moveState) -> new state."""
        self.flags = {'useGun': case['useGun'], 'fighting': case['fighting']}
        self.uc.mem_write(PED, bytes(0x800))
        air = (0x200 if case['air'] == 1 else 0x400 if case['air'] == 2 else 0)
        self.uc.mem_write(PED + 0x46C, struct.pack('<I', air))
        self.uc.mem_write(PED + 0x47C, struct.pack('<I', INTELLIGENCE))
        self.uc.mem_write(PED + 0x530, struct.pack('<ii', case['pedState'], state['moveState']))
        self.uc.mem_write(PED + 0x558, struct.pack('<4f', state['current'], state['goal'], case['rate'], state['factor']))
        self.uc.mem_write(PED + 0x598, struct.pack('<i', case['pedType']))
        self.uc.mem_write(TIME_STEP, struct.pack('<f', case['timeStep']))
        self.run(CALCULATE_NEW_VELOCITY, HEADING_END, ecx=PED)
        current, goal, _, factor = struct.unpack('<4f', self.uc.mem_read(PED + 0x558, 16))
        move, = struct.unpack('<i', self.uc.mem_read(PED + 0x534, 4))
        return {'current': current, 'goal': goal, 'factor': factor, 'moveState': move}

    def limit(self, angle):
        """CGeneral::LimitRadianAngle (cdecl float, returns on the x87 stack) as a float."""
        self.run(LIMIT_RADIAN_ANGLE, RETURN, args=(bits(angle),))
        # The result is in ST0; store it through a tiny stub: FSTP dword [STACK+0x40]; RET.
        self.uc.mem_write(RETURN + 0x8, b'\xD9\x1D' + struct.pack('<I', STACK + 0x40) + b'\xC3')
        self.uc.reg_write(UC_X86_REG_ESP, STACK + 0x20)
        self.uc.mem_write(STACK + 0x20, struct.pack('<I', RETURN))
        self.uc.emu_start(RETURN + 0x8, RETURN, count=10)
        return struct.unpack('<f', self.uc.mem_read(STACK + 0x40, 4))[0]


def random_case(rng):
    return {
        'rate': f32(rng.choice([7.5, 9.0, 10.0, 15.0, rng.uniform(1.0, 20.0)])),
        'timeStep': f32(rng.choice([1.0, 1.6666666, 0.8333333, rng.uniform(0.1, 3.0)])),
        'pedType': rng.choice([0, 1, 4, 5, 7, 8, 20]),
        'pedState': rng.choice([1, 1, 1, 1, 0x36, 0x37, 0x3F, 7]),
        'air': rng.choice([0] * 8 + [1, 2]),
        'useGun': rng.random() < 0.1,
        'fighting': rng.random() < 0.1,
    }


def random_state(rng):
    current = f32(rng.uniform(-7.0, 7.0))
    near = rng.random() < 0.3
    goal = f32(current + rng.uniform(-0.05, 0.05)) if near else f32(rng.uniform(-7.0, 7.0))
    return {'current': current, 'goal': goal,
            'factor': f32(rng.choice([0.0, 0.1, -0.1, 1.0, -1.0, rng.uniform(-1.2, 1.2)])),
            'moveState': rng.choice([0, 1, 1, 2, 3, 4, 6, 7])}


def line(kind, case, before, after):
    return (f"{kind} {bits(case['rate']):08x} {bits(case['timeStep']):08x} {case['pedType']} {case['pedState']} "
            f"{case['air']} {int(case['useGun'])} {int(case['fighting'])} "
            f"{bits(before['current']):08x} {bits(before['goal']):08x} {bits(before['factor']):08x} {before['moveState']} "
            f"{bits(after['current']):08x} {bits(after['goal']):08x} {bits(after['factor']):08x} {after['moveState']}\n")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--seed', type=int, default=320)
    parser.add_argument('--random', type=int, default=4000)
    parser.add_argument('--sequences', type=int, default=60)
    parser.add_argument('--steps', type=int, default=90)
    args = parser.parse_args()
    rng = random.Random(args.seed)
    oracle = Oracle(args.exe)
    lines = 0
    with args.fixture.open('w', newline='\n') as out:
        out.write(f'# ped heading oracle, seed {args.seed}\n')
        for _ in range(args.random):
            case, state = random_case(rng), random_state(rng)
            out.write(line('step', case, state, oracle.step(case, state)))
            lines += 1
        # A walking ped whose goal flips between two corners (bug 320): every few steps the goal
        # moves to the other side; the turn carries its state from step to step.
        for _ in range(args.sequences):
            case = random_case(rng)
            case.update(pedType=rng.choice([4, 5, 7]), pedState=1, air=0, useGun=False, fighting=False,
                        timeStep=f32(rng.choice([1.6666666, 1.0, 0.8333333])))
            base = f32(rng.uniform(-math.pi, math.pi))
            spread = rng.uniform(0.5, 3.0)
            state = {'current': base, 'goal': base, 'factor': 0.0, 'moveState': rng.choice([1, 4])}
            period = rng.choice([1, 2, 3, 5, 8, 15])
            for k in range(args.steps):
                if k % period == 0:
                    side = 1.0 if (k // period) % 2 == 0 else -1.0
                    state['goal'] = f32(base + side * spread)
                after = oracle.step(case, state)
                out.write(line('seq', case, state, after))
                lines += 1
                state = dict(after)
        # CTaskSimpleAchieveHeading's end test (0x668060): LimitRadianAngle(|heading - current|).
        for _ in range(args.random // 4):
            heading = f32(rng.uniform(-9.0, 9.0))
            current = f32(heading + rng.choice([rng.uniform(-0.3, 0.3), rng.uniform(-12.0, 12.0)]))
            limited = oracle.limit(f32(abs(f32(heading - current))))
            out.write(f'limit {bits(heading):08x} {bits(current):08x} {bits(limited):08x}\n')
            lines += 1
    print(f'ped heading oracle: {lines} cases -> {args.fixture}')


if __name__ == '__main__':
    main()
