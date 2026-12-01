"""Run the colour filter inputs of CPostEffects::Render (gta_sa.exe 1.0 US) in Unicorn; write a fixture.

Usage: python tools/prepare_colour_filter_oracle.py <gta_sa.exe> <fixture> [--seed N]

The instructions 0x704825..0x704D0B of CPostEffects::Render (0x7046E0): pass 1 times
gfLaRiotsLightMult (0x8CD060), then, with a player, the smoothed player lighting (0xC4032C)
stepped towards CPhysical::GetLightingFromCol by CTimer::ms_fTimeStep (0xB7CB5C) * 0.0005, capped
at 0.35, and both passes' colours multiplied by 1 + (1 - lighting / 0.35), clamped and truncated.
CWorld::FindPlayerPed (0x56E210) and GetLightingFromCol (0x5447B0) are replaced by stubs that
return a synthetic ped and the case's lighting; everything else is the executable's code (its
_ftol at 0x821B40 included). The colours sit where Render keeps them: pass 1 red in BL, the
rest at [esp+0xD..0x13].
Each line: rate cap mult riots step lighting smoothed r1 g1 b1 a1 r2 g2 b2 a2 -> smoothed' r1 g1 b1 a1 r2 g2 b2 a2
(floats as their bit patterns in hex). A "frames" line follows the smoothed value over 120 frames.
The fixture is derived data for tests/colour_filter_comparison.cpp and stays in the build tree.
Needs unicorn.
"""
import argparse
import hashlib
from pathlib import Path
import random
import struct

from exe_disasm import Image
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32
from unicorn.x86_const import UC_X86_REG_EBX, UC_X86_REG_ESP, UC_X86_REG_EIP

EXE_HASH = '237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059'
START, STOP = 0x704825, 0x704D0B
FIND_PLAYER_PED, GET_LIGHTING = 0x56E210, 0x5447B0
RIOTS, TIME_STEP, SMOOTHED = 0x8CD060, 0xB7CB5C, 0xC4032C
CHANGE_RATE = 0x8D5168  # pe_lightchangerate, pe_lightingbasecap, pe_lightingbasemult (stream.ini)
STACK, PED, LIGHTING = 0x2000000, 0x2100000, 0x2200000
# The image's values, the stock stream.ini's, and others.
TUNINGS = [(0.0005, 0.35, 1.0), (0.0005, 0.35, 0.5), (0.001, 0.5, 0.75), (0.0002, 0.2, 2.0)]


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe')
    parser.add_argument('fixture')
    parser.add_argument('--seed', type=int, default=149)
    args = parser.parse_args()
    if hashlib.sha256(Path(args.exe).read_bytes()).hexdigest() != EXE_HASH:
        raise ValueError('Executable bytes differ from the reviewed 1.0 US image')
    image = Image(Path(args.exe))
    uc = Uc(UC_ARCH_X86, UC_MODE_32)
    uc.mem_map(0x400000, 0x1200000)
    for base in (STACK, PED, LIGHTING):
        uc.mem_map(base, 0x10000)
    for va, size, raw in image.sections:
        uc.mem_write(va, image.data[raw:raw + size])

    def stub_player(present):
        # mov eax, PED (or 0); ret  (cdecl, the caller pops its argument)
        uc.mem_write(FIND_PLAYER_PED, b'\xB8' + struct.pack('<I', PED if present else 0) + b'\xC3')

    # fld dword ptr [LIGHTING]; ret 4  (thiscall with one stack argument)
    uc.mem_write(GET_LIGHTING, b'\xD9\x05' + struct.pack('<I', LIGHTING) + b'\xC2\x04\x00')

    def run(tuning, riots, step, lighting, smoothed, colours, present=True):
        stub_player(present)
        uc.mem_write(CHANGE_RATE, struct.pack('<fff', *tuning))
        uc.mem_write(RIOTS, struct.pack('<f', riots))
        uc.mem_write(TIME_STEP, struct.pack('<f', step))
        uc.mem_write(SMOOTHED, struct.pack('<f', smoothed))
        uc.mem_write(LIGHTING, struct.pack('<f', lighting))
        esp = STACK + 0x8000
        frame = bytearray(0x40)
        frame[0xD:0x14] = bytes(colours[1:8])
        uc.mem_write(esp, bytes(frame))
        uc.reg_write(UC_X86_REG_ESP, esp)
        uc.reg_write(UC_X86_REG_EBX, colours[0])
        uc.emu_start(START, STOP, count=4000)
        if uc.reg_read(UC_X86_REG_EIP) != STOP:
            raise RuntimeError(f'{START:x} did not reach {STOP:x}')
        out = list(uc.mem_read(esp + 0xC, 8))
        return struct.unpack('<f', uc.mem_read(SMOOTHED, 4))[0], out

    rng = random.Random(args.seed)
    lightings = [0.0, 0.01, 0.1, 0.2, 0.3, 0.3499, 0.35, 0.36, 0.5, 1.0, 1.4, -0.1]
    smootheds = [0.0, 0.1, 0.2, 0.34, 0.35, 0.3505]
    steps = [0.0, 0.5, 1.0, 1.0 / 1.5, 2.0, 3.0]
    edge_colours = [
        [0, 0, 0, 0, 0, 0, 0, 0], [255] * 8, [66, 66, 48, 254, 166, 129, 60, 254],
        [128, 127, 129, 254, 200, 1, 254, 254], [148, 115, 85, 254, 68, 86, 61, 254],
    ]
    lines = []
    for lighting in lightings:
        for smoothed in smootheds:
            for step in steps:
                for colours in edge_colours:
                    for riots in (1.0, 0.75):
                        for tuning in TUNINGS:
                            lines.append((tuning, riots, step, lighting, smoothed, colours, True))
    for _ in range(6000):
        colours = [rng.randint(0, 255) for _ in range(8)]
        lines.append((rng.choice(TUNINGS), rng.choice([1.0, 1.0, 0.5, 0.9]), rng.choice(steps + [rng.uniform(0, 3)]),
                      rng.uniform(-0.2, 1.2), rng.uniform(0.0, 0.35), colours, True))
    text = []
    for tuning, riots, step, lighting, smoothed, colours, present in lines:
        after, out = run(tuning, riots, step, lighting, smoothed, colours, present)
        text.append(' '.join([f'{bits(v):08x}' for v in tuning] + [f'{bits(riots):08x}', f'{bits(step):08x}', f'{bits(lighting):08x}',
                              f'{bits(smoothed):08x}'] + [str(c) for c in colours] + ['->', f'{bits(after):08x}']
                             + [str(c) for c in out]))
    # Walking from a lit street (0.5) into a dark one (0.05) at 30 FPS from the start value 0.35,
    # with the stock stream.ini.
    smoothed = 0.35
    walk = []
    for frame in range(120):
        smoothed, out = run(TUNINGS[1], 1.0, 1.0, 0.05 if frame >= 10 else 0.5, smoothed, [66, 66, 48, 254, 166, 129, 60, 254])
        walk.append(f'{bits(smoothed):08x}:{out[0]}')
    Path(args.fixture).parent.mkdir(parents=True, exist_ok=True)
    Path(args.fixture).write_text('\n'.join(text) + '\nframes ' + ' '.join(walk) + '\n')
    print(f'{len(text)} cases, a walk of {len(walk)} frames')


if __name__ == '__main__':
    main()
