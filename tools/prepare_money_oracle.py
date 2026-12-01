"""Run CPlayerInfo::Process's money code of gta_sa.exe 1.0 US in Unicorn and write a fixture.

Usage: python tools/prepare_money_oracle.py <gta_sa.exe> <fixture> [--seed N]

Two instruction ranges of CPlayerInfo::Process (0x56F8D0), run on a synthetic CPlayerInfo in esi
with ebp = 0 (the zero the function keeps there):
  step   0x5700F5..0x57015B  m_nDisplayMoney moves toward m_nMoney (12345/1234/123/42/1)
  clamp  0x57177B..0x5717AB  m_nMoney and m_nDisplayMoney kept below 999999999
Each line: money display -> step_display, then clamped money and display (as written).
The fixture is derived data for tests/money_comparison.cpp and stays in the build tree.
Needs unicorn.
"""
import argparse
import hashlib
from pathlib import Path
import random
import struct

from exe_disasm import Image
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32
from unicorn.x86_const import UC_X86_REG_EBP, UC_X86_REG_ESI, UC_X86_REG_EIP

EXE_HASH = '237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059'
INFO = 0x2000000
MONEY, DISPLAY = 0xB8, 0xBC


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe')
    parser.add_argument('fixture')
    parser.add_argument('--seed', type=int, default=89)
    args = parser.parse_args()
    if hashlib.sha256(Path(args.exe).read_bytes()).hexdigest() != EXE_HASH:
        raise ValueError('Executable bytes differ from the reviewed 1.0 US image')
    image = Image(Path(args.exe))
    uc = Uc(UC_ARCH_X86, UC_MODE_32)
    uc.mem_map(0x400000, 0x1200000)
    uc.mem_map(INFO, 0x1000)
    for va, size, raw in image.sections:
        uc.mem_write(va, image.data[raw:raw + size])

    def run(start, stop, money, display):
        uc.mem_write(INFO + MONEY, struct.pack('<ii', money, display))
        uc.reg_write(UC_X86_REG_ESI, INFO)
        uc.reg_write(UC_X86_REG_EBP, 0)
        uc.emu_start(start, stop, count=200)
        if uc.reg_read(UC_X86_REG_EIP) != stop:
            raise RuntimeError(f'{start:x} did not reach {stop:x}')
        return struct.unpack('<ii', uc.mem_read(INFO + MONEY, 8))

    rng = random.Random(args.seed)
    edges = [0, 1, 50, 51, 1000, 1001, 10000, 10001, 100000, 100001, 250000, 999999998, 999999999,
             1000000000, 0x7FFFFFFF, -0x80000000, -1, -50, -51, -1001]
    cases = []
    for a in edges:
        for b in edges:
            cases.append((a, b))
    for _ in range(4000):
        base = rng.randint(-0x80000000, 0x7FFFFFFF)
        cases.append((base, base + rng.choice([1, -1]) * rng.randint(0, 200000)))
        cases.append((rng.randint(-0x80000000, 0x7FFFFFFF), rng.randint(-0x80000000, 0x7FFFFFFF)))
    # A HESOYAM roll-up: 250000 over a 350 display until it meets, the exe's frames.
    lines = []
    for money, display in cases:
        money = ((money + 0x80000000) & 0xFFFFFFFF) - 0x80000000
        display = ((display + 0x80000000) & 0xFFFFFFFF) - 0x80000000
        _, stepped = run(0x5700F5, 0x57015B, money, display)
        clamped_money, clamped_display = run(0x57177B, 0x5717AB, money, stepped)
        lines.append(f'{money} {display} {stepped} {clamped_money} {clamped_display}')
    money, display = 250350, 350
    roll = []
    for _ in range(200):
        _, display = run(0x5700F5, 0x57015B, money, display)
        roll.append(str(display))
        if display == money:
            break
    Path(args.fixture).parent.mkdir(parents=True, exist_ok=True)
    Path(args.fixture).write_text('\n'.join(lines) + '\nroll ' + ' '.join(roll) + '\n')
    print(f'{len(lines)} cases, roll-up of 250000 in {len(roll)} frames')


if __name__ == '__main__':
    main()
