"""Run CAEAudioUtility::GetBankAndSoundFromScriptSlotAudioEvent of gta_sa.exe 1.0 US in Unicorn.

Usage: python tools/prepare_mission_audio_oracle.py <gta_sa.exe> <fixture> [--seed N]

0x4D9CC0 is cdecl (const int* event, int* bank, int* sound, int slot) and returns a bool in al.
The x87 precision control is 24 bits, as in the game. The CRT floor (0x8219F0) raises an FPU
exception through KERNEL32 in Unicorn, so it is answered with math.floor of its double argument;
_ftol (0x821B40) runs from the image.
Each line: event slot -> result bank sound (bank and sound are -2 when not written).
The fixture is derived data for tests/mission_audio_comparison.cpp and stays in the build tree.
Needs unicorn.
"""
import argparse
import hashlib
import math
from pathlib import Path
import random
import struct

from exe_disasm import Image
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_FPCW

EXE_HASH = '237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059'
FUNCTION = 0x4D9CC0
STACK = 0x3000000
DATA = 0x2000000
RETURN = 0x2F00000
FLOOR = 0x8219F0
DOUBLE_THUNK = RETURN + 0x10
DOUBLE_VALUE = RETURN + 0x20


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe')
    parser.add_argument('fixture')
    parser.add_argument('--seed', type=int, default=1800)
    args = parser.parse_args()
    if hashlib.sha256(Path(args.exe).read_bytes()).hexdigest() != EXE_HASH:
        raise ValueError('Executable bytes differ from the reviewed 1.0 US image')
    image = Image(Path(args.exe))
    uc = Uc(UC_ARCH_X86, UC_MODE_32)
    uc.mem_map(0x400000, 0x1200000)
    uc.mem_map(DATA, 0x1000)
    uc.mem_map(RETURN, 0x1000)
    uc.mem_map(STACK - 0x10000, 0x20000)
    for va, size, raw in image.sections:
        uc.mem_write(va, image.data[raw:raw + size])
    uc.mem_write(RETURN, b'\xF4')  # hlt

    def run(event, slot):
        uc.mem_write(DATA, struct.pack('<iii', event, -2, -2))
        esp = STACK
        esp -= 4; uc.mem_write(esp, struct.pack('<i', slot))
        esp -= 4; uc.mem_write(esp, struct.pack('<I', DATA + 8))
        esp -= 4; uc.mem_write(esp, struct.pack('<I', DATA + 4))
        esp -= 4; uc.mem_write(esp, struct.pack('<I', DATA))
        esp -= 4; uc.mem_write(esp, struct.pack('<I', RETURN))
        uc.reg_write(UC_X86_REG_ESP, esp)
        uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        uc.emu_start(FUNCTION, RETURN, count=20000)
        if uc.reg_read(UC_X86_REG_EIP) != RETURN:
            raise RuntimeError(f'event {event} did not return')
        result = uc.reg_read(UC_X86_REG_EAX) & 0xFF
        bank, sound = struct.unpack('<ii', uc.mem_read(DATA + 4, 8))
        return result, bank, sound

    rng = random.Random(args.seed)
    cases = []
    for event in range(1700, 2300):
        cases.append((event, rng.randint(0, 3)))
    for event in range(2300, 0x10100, 7):
        cases.append((event, rng.randint(0, 3)))
    for slot in (-0x80000000, -2, -1, 0, 1, 2, 3, 4, 5, 255, 0x7FFFFFFF):
        cases.append((0xFFFF, slot))
    for edge in (-0x80000000, -1, 0, 1799, 1800, 1999, 2000, 2199, 2200, 0xFFFE, 0x10000, 0x7FFFFFFF,
                 0x7FFFFFFF - 2000, 2000 + 200 * 1000, 2000 + 200 * 100000 - 1):
        cases.append((edge, 0))
    for _ in range(3000):
        cases.append((rng.randint(-0x80000000, 0x7FFFFFFF), rng.randint(-8, 8)))
    lines = []
    for event, slot in cases:
        result, bank, sound = run(event, slot)
        lines.append(f'{event} {slot} {result} {bank} {sound}')
    Path(args.fixture).parent.mkdir(parents=True, exist_ok=True)
    Path(args.fixture).write_text('\n'.join(lines) + '\n')
    print(f'{len(lines)} cases')


if __name__ == '__main__':
    main()
