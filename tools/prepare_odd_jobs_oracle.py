"""Run the odd jobs' systems of gta_sa.exe 1.0 US in Unicorn and write a fixture.

Usage: python tools/prepare_odd_jobs_oracle.py <gta_sa.exe> <fixture> [--seed N]

Every case runs one function with the x87 precision control at 24 bits and an empty x87 stack:
  atan   CGeneral::GetATanOfXY(x, y) (0x53CC70)          -> the float it returns (FSTP'd)
  clock  COnscreenTimerEntry::Process (0x44CB10) on a clock entry at a scratch address, its
         variable in CTheScripts::ScriptSpace (0xA49960), CTimer::ms_fTimeStep (0xB7CB5C) and
         the byte at 0xB6F065 set -> the variable, the entry's var id, label[0], m_bEnabled
         and m_nTimerDirection, whether CAudioEngine::ReportFrontendAudioEvent (0x506EA0, a
         recorded stub) was called
  fire   CFireManager::StartScriptFire (0x53A270) on gFireManager (0xB71F80) whose sixty fires
         get random flags and script ids, no target, the cap of generations
         m_nMaxFireGenerationsAllowed (0xB728E0) random -> the handle, then each fire's flags,
         script id, generations, strength and position. CFire::CreateFxSysForStrength
         (0x539360) is a stub; the fires have no FX system and no entities.
The fixture is derived data for tests/odd_jobs_comparison.cpp and stays in the build tree.
Needs unicorn.
"""
import argparse
import hashlib
from pathlib import Path
import random
import struct

from exe_disasm import Image
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ECX, UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_FPCW

EXE_HASH = '237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059'
RETURN = 0x3000000
STACK = 0x20F0000
SCRATCH = 0x2080000
SCRIPT_SPACE = 0xA49960
TIME_STEP = 0xB7CB5C
BEEP_OFF = 0xB6F065
FRONTEND_EVENT = 0x506EA0
FIRE_MANAGER = 0xB71F80
MAX_GENERATIONS = 0xB728E0
CREATE_FX = 0x539360


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def fbits(raw):
    return struct.unpack('<I', raw)[0]


class Emu:
    def __init__(self, executable):
        if hashlib.sha256(Path(executable).read_bytes()).hexdigest() != EXE_HASH:
            raise ValueError('Executable bytes differ from the reviewed 1.0 US image')
        image = Image(Path(executable))
        self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        self.uc.mem_map(0x400000, 0x1200000)
        self.uc.mem_map(0x2000000, 0x100000)
        self.uc.mem_map(RETURN, 0x100000)
        for va, size, raw in image.sections:
            self.uc.mem_write(va, image.data[raw:raw + size])
        self.uc.mem_write(RETURN, b'\xC3' * 0x400)
        self.beeps = 0
        self.uc.hook_add(UC_HOOK_CODE, self.frontend, begin=FRONTEND_EVENT, end=FRONTEND_EVENT)
        self.uc.hook_add(UC_HOOK_CODE, self.fx, begin=CREATE_FX, end=CREATE_FX)

    def frontend(self, uc, address, size, user):
        # __thiscall (event, volume, speed): ret 0xC.
        sp = uc.reg_read(UC_X86_REG_ESP)
        ret = struct.unpack('<I', uc.mem_read(sp, 4))[0]
        self.beeps += 1
        uc.reg_write(UC_X86_REG_EIP, ret)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + 12)

    def fx(self, uc, address, size, user):
        # __thiscall (position, matrix): ret 8.
        sp = uc.reg_read(UC_X86_REG_ESP)
        ret = struct.unpack('<I', uc.mem_read(sp, 4))[0]
        uc.reg_write(UC_X86_REG_EIP, ret)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + 8)

    def call(self, address, args, ecx=0, float_result=False):
        # A stub: FNINIT, FLDCW 24-bit, CALL target, then FSTP the float result if asked.
        cw, target, out, back = RETURN + 0x7F0, RETURN + 0x7F4, RETURN + 0x7F8, RETURN + 0x7FC
        self.uc.mem_write(cw, struct.pack('<HxxI', 0x7F, address))
        self.uc.mem_write(back, struct.pack('<I', RETURN))
        code = b'\xDB\xE3' + b'\xD9\x2D' + struct.pack('<I', cw) + b'\xFF\x15' + struct.pack('<I', target)
        if float_result:
            code += b'\xD9\x1D' + struct.pack('<I', out)
        code += b'\xFF\x25' + struct.pack('<I', back)
        entry = RETURN + 0x800
        self.uc.mem_write(entry, code)
        self.uc.mem_write(STACK, b''.join(struct.pack('<I', a & 0xFFFFFFFF) for a in args) + bytes(64))
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        self.uc.reg_write(UC_X86_REG_ECX, ecx)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        self.uc.emu_start(entry, RETURN, count=500_000)
        if self.uc.reg_read(UC_X86_REG_EIP) != RETURN:
            raise RuntimeError(f'{address:x} did not return')
        if float_result:
            return fbits(self.uc.mem_read(out, 4))
        return self.uc.reg_read(UC_X86_REG_EAX)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe')
    parser.add_argument('fixture')
    parser.add_argument('--seed', type=int, default=124)
    args = parser.parse_args()
    emu = Emu(args.exe)
    rng = random.Random(args.seed)
    lines = []

    def coord():
        return rng.choice([0.0, -0.0, 1.0, -1.0, rng.uniform(-1, 1), rng.uniform(-3000, 3000),
                           rng.randint(-20, 20) * 0.5, 1e-30, -1e-30])

    for _ in range(4000):
        x, y = coord(), coord()
        if rng.random() < 0.1:
            y = x if rng.random() < 0.5 else -x  # |x| == |y|
        result = emu.call(0x53CC70, [bits(x), bits(y)], float_result=True)
        lines.append(f'atan {bits(x):x} {bits(y):x} {result:x}')

    var = 0x400
    entry = SCRATCH
    for _ in range(3000):
        value = rng.choice([0, 1, 20, 33, 999, 1000, 11999, 12000, 12033, 13000, 59999, 360000,
                            rng.randint(-100, 400000), -1])
        down = rng.choice([0, 1, 1])
        beep_secs = rng.choice([0, 5, 12, 12, 30])
        step = rng.choice([1.0, 50.0 / 30.0, 0.5, 3.0, rng.uniform(0.0, 3.0), 0.0299])
        beep_off = rng.choice([0, 0, 1])
        has_var = 0 if rng.random() < 0.05 else 1
        emu.uc.mem_write(entry, bytes(0x40))
        emu.uc.mem_write(entry, struct.pack('<I', var if has_var else 0))
        emu.uc.mem_write(entry + 4, b'TX_TIME\0')
        emu.uc.mem_write(entry + 0x38, bytes([1, down]))
        emu.uc.mem_write(entry + 0x3C, struct.pack('<I', beep_secs))
        emu.uc.mem_write(SCRIPT_SPACE + var, struct.pack('<i', value))
        emu.uc.mem_write(TIME_STEP, struct.pack('<f', step))
        emu.uc.mem_write(BEEP_OFF, bytes([beep_off]))
        emu.beeps = 0
        emu.call(0x44CB10, [], ecx=entry)
        after = struct.unpack('<i', emu.uc.mem_read(SCRIPT_SPACE + var, 4))[0]
        var_id = struct.unpack('<I', emu.uc.mem_read(entry, 4))[0]
        label0 = emu.uc.mem_read(entry + 4, 1)[0]
        enabled, direction = emu.uc.mem_read(entry + 0x38, 2)
        lines.append(f'clock {value} {down} {beep_secs} {bits(step):x} {beep_off} {has_var} ; '
                     f'{after} {var_id} {label0} {enabled} {direction} {emu.beeps}')

    for _ in range(1500):
        fires = []
        for i in range(60):
            flags = rng.choice([0, 0x14, 0x01, 0x03, 0x13, 0x17, 0x02, 0x12, 0x11, 0x15, rng.randint(0, 0x1F)])
            if rng.random() < 0.7:
                flags |= rng.choice([0x03, 0x13])  # mostly busy, so the steal path runs
            ident = rng.choice([1, 2, 0xFFFE, 0xFFFD, rng.randint(1, 0xFFFE)])
            fires.append((flags, ident))
        max_generations = rng.choice([999999, 0, 1, 5, 100, -1])
        position = (coord(), coord(), coord())
        generations = rng.randint(-128, 127)
        strength = rng.choice([1, 2, 3, 0, -1, rng.randint(-5, 10)])
        manager = bytearray(60 * 0x28)
        for i, (flags, ident) in enumerate(fires):
            struct.pack_into('<BxH', manager, i * 0x28, flags, ident)
            struct.pack_into('<f', manager, i * 0x28 + 0x1C, 1.0)
            struct.pack_into('<b', manager, i * 0x28 + 0x20, 100)
        emu.uc.mem_write(FIRE_MANAGER, bytes(manager))
        emu.uc.mem_write(MAX_GENERATIONS, struct.pack('<i', max_generations))
        emu.uc.mem_write(SCRATCH, struct.pack('<fff', *position))
        # (position*, target, unused float 0.8, unused byte 1, generations, strength)
        handle = emu.call(0x53A270, [SCRATCH, 0, bits(0.8), 1, generations & 0xFF, strength], ecx=FIRE_MANAGER)
        out = bytes(emu.uc.mem_read(FIRE_MANAGER, 60 * 0x28))
        state = []
        for i in range(60):
            flags, ident = struct.unpack_from('<BxH', out, i * 0x28)
            px, py, pz = struct.unpack_from('<III', out, i * 0x28 + 4)
            strength_bits = struct.unpack_from('<I', out, i * 0x28 + 0x1C)[0]
            gens = struct.unpack_from('<b', out, i * 0x28 + 0x20)[0]
            state.append(f'{flags:x} {ident:x} {gens} {strength_bits:x} {px:x} {py:x} {pz:x}')
        head = ' '.join(f'{f:x} {d:x}' for f, d in fires)
        lines.append(f'fire {head} ; {max_generations} ' + ' '.join(f'{bits(v):x}' for v in position) +
                     f' {generations} {strength} ; {handle & 0xFFFFFFFF:x} ; ' + ' | '.join(state))

    Path(args.fixture).parent.mkdir(parents=True, exist_ok=True)
    Path(args.fixture).write_text('\n'.join(lines) + '\n')
    print(f'{len(lines)} cases')


if __name__ == '__main__':
    main()
