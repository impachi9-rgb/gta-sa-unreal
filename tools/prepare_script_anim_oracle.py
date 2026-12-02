"""Run the flag block of CRunningScript::PlayAnimScriptCommand (0x1569513..0x1569576) of
gta_sa.exe 1.0 US over every TASK_PLAY_ANIM parameter combination and write the flags it builds.

The block reads ScriptParams[1..5] (0xA43C7C loop, 0xA43C80 lockX, 0xA43C84 lockY, 0xA43C88
lockFinal, 0xA43C8C time) and the command number at [ESP+0x5C], and leaves the association
flags in EDI. tests/script_anim_comparison.cpp replays the fixture against sa::PlayAnimScriptFlags.

PLAY_OBJECT_ANIM's flag block (case 0x46E9FC, 0x46EA65..0x46EA84) reads ScriptParams[1] (loop)
and ScriptParams[2] (play once) and leaves the association flags in EBX: the "O" rows, replayed
against sa::PlayObjectAnimFlags.
Usage: prepare_script_anim_oracle.py <gta_sa.exe> <fixture.txt>
"""
import argparse
from pathlib import Path

from surfaces_handling_oracle import Oracle, identity
from unicorn.x86_const import UC_X86_REG_EBX, UC_X86_REG_EDI, UC_X86_REG_ESP

STACK = 0x2080000
PARAMS = 0xA43C78
BEGIN, END = 0x1569513, 0x1569576
OBJECT_BEGIN, OBJECT_END = 0x46EA65, 0x46EA84


def flags(o, command, loop, lock_x, lock_y, lock_final, time):
    o.write(PARAMS, '<f5i', 4.0, loop, lock_x, lock_y, lock_final, time)
    o.write(STACK + 0x5C, '<i', command)
    o.uc.reg_write(UC_X86_REG_ESP, STACK)
    o.uc.reg_write(UC_X86_REG_EDI, 0xDEADBEEF)
    o.uc.emu_start(BEGIN, END, count=200)
    return o.uc.reg_read(UC_X86_REG_EDI)


def object_flags(o, loop, play_once):
    o.write(PARAMS + 4, '<2i', loop, play_once)
    o.uc.reg_write(UC_X86_REG_ESP, STACK)
    o.uc.reg_write(UC_X86_REG_EBX, 0xDEADBEEF)
    o.uc.emu_start(OBJECT_BEGIN, OBJECT_END, count=20)
    return o.uc.reg_read(UC_X86_REG_EBX)


def main():
    p = argparse.ArgumentParser()
    p.add_argument('exe', type=Path)
    p.add_argument('output', type=Path)
    a = p.parse_args()
    o = Oracle(a.exe)
    a.output.parent.mkdir(parents=True, exist_ok=True)
    cases = 0
    with a.output.open('w', encoding='ascii', newline='\n') as f:
        for command in (0x0605, 0x0812, 0x0A1A):
            for loop in (0, 1, 7):
                for lock_x in (0, 1):
                    for lock_y in (0, 1):
                        for lock_final in (0, 1, 2):
                            for time in (-2, -1, 0, 1, 2500):
                                value = flags(o, command, loop, lock_x, lock_y, lock_final, time)
                                f.write(f'F {command} {loop} {lock_x} {lock_y} {lock_final} {time} {value}\n')
                                cases += 1
        for loop in (0, 1, -1, 7):
            for play_once in (0, 1, -1, 2):
                f.write(f'O {loop} {play_once} {object_flags(o, loop, play_once)}\n')
                cases += 1
    identity(a.exe, [], a.output, {}, None)
    print(f'{cases} PlayAnimScriptCommand and PLAY_OBJECT_ANIM flag cases')


if __name__ == '__main__':
    main()
