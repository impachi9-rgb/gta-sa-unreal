"""Run the 1.0 US camera view cycling in Unicorn and write a fixture for
tests/camera_zoom_comparison.cpp.

Executes, as original code, pieces of CCamera::CamControl (0x527FA0) with TheCamera (0xB6F028)
and the player's pad (CPad::GetPad(0), 0xB73458) set from generated cases:

  P  CPad::CycleCameraModeUpJustDown (0x5404A0) and CycleCameraModeDownJustDown (0x5404F0)
  C  the car zoom cycle, 0x528160..0x528283 (the zoom steps through 0..5)
  D  the ped zoom cycle, 0x528D19..0x528DBD (1..3)
  Z  the car zoom base by array position and its smoothing, 0x528AE6..0x528CD9
  Q  the ped zoom base and its smoothing, 0x528F8B..0x529136
  K  the cull zone check, 0x52802D..0x528075
  A  CCamera::GetArrPosForVehicleType (0x50AF00)
  W  CPad::GetWeapon(ped) (0x540180), WeaponJustDown(ped) (0x540250) and
     GetDisplayVitalStats(ped) (0x5408B0): left shoulder 1 (Tab) fires with a gun task

CGameLogic::IsCoopGameGoingOn (0x441390, a jump into protected code) and
CCullZones::CamCloseInForPlayer (0x72DD20) are Python stubs returning the case's value; so are
CPedIntelligence::GetTaskUseGun (0x600F70), CTaskManager::GetSimplestActiveTask (0x6819D0) and
that task's GetTaskType for the W lines. Only generated data is written; no executable bytes are stored. Needs unicorn.

Usage: python tools/prepare_camera_zoom_oracle.py <gta_sa.exe> <fixture.txt> [--seed N]
"""
import argparse
import hashlib
from pathlib import Path
import random
import struct

from exe_disasm import Image
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import (UC_X86_REG_EAX, UC_X86_REG_EBP, UC_X86_REG_EBX, UC_X86_REG_ECX, UC_X86_REG_EIP,
                               UC_X86_REG_ESI, UC_X86_REG_ESP, UC_X86_REG_FPCW, UC_X86_REG_MXCSR)

EXE_HASH = '237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059'
RETURN = 0x3000000
STACK = 0x20F0000
CAMERA = 0xB6F028
PAD = 0xB73458
TIME_STEP = 0xB7CB5C
MODE_TO_GO_TO = 0xB70140
REPLAY_MODE = 0xA43088
MODE_CAM_ON_A_STRING = 18
PED = 0x2010000          # a fake ped: +0x47C intelligence, +0xFC m_pAttachedTo
INTELLIGENCE = 0x2011000
TASK = 0x2012000         # the simplest active task, its vtable at TASK + 0x100
TASK_TYPE_STUB = RETURN + 0x200
NO_MODE = 0x7777

# CCamera fields (offsets from 0xB6F028).
CULL_CHECKS_ON, FIRST_PERSON, PLAYER_IN_GARAGE, LOOKING_AT_PLAYER = 0x1E, 0x1F, 0x26, 0x2B
SCRIPT_ZOOM_CAR, WIDE_SCREEN, DISABLE_FIRST_PERSON_IN_CAR, FAILED_CULL = 0x39, 0x3D, 0x45, 0x54
ACTIVE_CAM, SCRIPT_ZOOM_PED = 0x59, 0x38
CHECK_CULL_FRAMES, CULL_FRAME_AT, WHO_IS_IN_CONTROL = 0xA8, 0xAC, 0xB0
CAR_ZOOM, CAR_ZOOM_BASE, CAR_ZOOM_TOTAL, CAR_ZOOM_SMOOTHED = 0xB4, 0xB8, 0xBC, 0xC0
PED_ZOOM, PED_ZOOM_BASE, PED_ZOOM_TOTAL, PED_ZOOM_SMOOTHED = 0xC8, 0xCC, 0xD0, 0xD4
CAM0 = 0xB6F19C


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def hexf(value):
    return f'{bits(value):08x}'


class Oracle:
    def __init__(self, executable):
        if hashlib.sha256(executable.read_bytes()).hexdigest() != EXE_HASH:
            raise ValueError('Executable bytes differ from the reviewed 1.0 US image')
        image = Image(executable)
        self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        self.uc.mem_map(0, 0x1000)
        self.uc.mem_map(0x400000, 0x1200000)
        self.uc.mem_map(0x2000000, 0x100000)
        self.uc.mem_map(RETURN, 0x100000)
        for va, size, raw in image.sections:
            self.uc.mem_write(va, image.data[raw:raw + size])
        self.uc.mem_write(RETURN, b'\xC3' * 0x400)
        # CCamera::Init (0x5BC520) values of Cams[0] the ped zoom reads.
        self.write(CAM0 + 0xDC, '<3f', f32(-0.55), 1.5, f32(3.6))
        self.coop = 0
        self.close_in = 0
        self.calls = {}
        self.use_gun = 0
        self.simplest = 0
        self.task_type = 0
        stubs = {0x441390: lambda uc: self.ret(uc, self.coop, 'coop'),
                 0x72DD20: lambda uc: self.ret(uc, self.close_in, 'closeIn'),
                 0x600F70: lambda uc: self.ret(uc, self.use_gun, 'useGun'),
                 0x6819D0: lambda uc: self.ret(uc, self.simplest, 'simplest'),
                 TASK_TYPE_STUB: lambda uc: self.ret(uc, self.task_type, 'taskType')}
        for address, handler in stubs.items():
            self.uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, d, h=handler: h(uc), begin=address, end=address)

    def read(self, address, fmt):
        return struct.unpack(fmt, self.uc.mem_read(address, struct.calcsize(fmt)))

    def write(self, address, fmt, *values):
        self.uc.mem_write(address, struct.pack(fmt, *values))

    def ret(self, uc, value, name):
        self.calls[name] = self.calls.get(name, 0) + 1
        sp = uc.reg_read(UC_X86_REG_ESP)
        uc.reg_write(UC_X86_REG_EAX, value)
        uc.reg_write(UC_X86_REG_EIP, struct.unpack('<I', uc.mem_read(sp, 4))[0])
        uc.reg_write(UC_X86_REG_ESP, sp + 4)

    def run(self, address, until, **regs):
        self.uc.mem_write(STACK, struct.pack('<I', RETURN))
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        self.uc.reg_write(UC_X86_REG_MXCSR, 0x1F80)
        names = {'eax': UC_X86_REG_EAX, 'ebx': UC_X86_REG_EBX, 'ecx': UC_X86_REG_ECX, 'esi': UC_X86_REG_ESI,
                 'ebp': UC_X86_REG_EBP}
        for name, value in regs.items():
            self.uc.reg_write(names[name], value)
        self.calls = {}
        self.uc.emu_start(address, until, count=200_000)
        if self.uc.reg_read(UC_X86_REG_EIP) != until:
            raise RuntimeError(f'{address:x} did not reach {until:x}')

    def set_pad(self, pad):
        mode, new_select, old_select, new_up, old_up, new_down, old_down = pad
        self.uc.mem_write(PAD, bytes(0x60))
        self.write(PAD + 0x1A, '<h', new_select)
        self.write(PAD + 0x30 + 0x1A, '<h', old_select)
        self.write(PAD + 0x10, '<hh', new_up, new_down)
        self.write(PAD + 0x30 + 0x10, '<hh', old_up, old_down)
        self.write(PAD + 0x10A, '<H', mode)
        self.write(PAD + 0x10E, '<H', 0)

    def pad_queries(self, pad):
        self.set_pad(pad)
        self.run(0x5404A0, RETURN, ecx=PAD)
        up = self.uc.reg_read(UC_X86_REG_EAX) & 0xFF
        self.run(0x5404F0, RETURN, ecx=PAD)
        down = self.uc.reg_read(UC_X86_REG_EAX) & 0xFF
        return int(up != 0), int(down != 0)

    def set_conditions(self, c):
        self.write(REPLAY_MODE, '<B', 1 if c['replay'] else 0)
        self.write(CAMERA + WIDE_SCREEN, '<B', c['wide'])
        self.write(CAMERA + FAILED_CULL, '<B', c['failed'])
        self.write(CAMERA + FIRST_PERSON, '<B', c['firstPerson'])
        self.write(CAMERA + LOOKING_AT_PLAYER, '<B', c['looking'])
        self.write(CAMERA + WHO_IS_IN_CONTROL, '<i', c['who'])
        self.write(CAMERA + DISABLE_FIRST_PERSON_IN_CAR, '<B', c['disable1st'])
        self.coop = c['coop']

    def car_cycle(self, pad, c, zoom):
        self.set_pad(pad)
        self.set_conditions(c)
        self.write(CAMERA + CAR_ZOOM, '<i', zoom)
        self.run(0x528160, 0x528283, esi=CAMERA, ebx=2, ebp=MODE_CAM_ON_A_STRING)
        return self.read(CAMERA + CAR_ZOOM, '<i')[0]

    def ped_cycle(self, pad, c, zoom):
        self.set_pad(pad)
        self.set_conditions(c)
        self.write(CAMERA + PED_ZOOM, '<i', zoom)
        self.run(0x528D19, 0x528DBD, esi=CAMERA, ebx=2)
        return self.read(CAMERA + PED_ZOOM, '<i')[0]

    def car_zoom(self, zoom, arr_pos, garage, failed, base, total, smoothed, time_step):
        self.write(CAMERA + CAR_ZOOM, '<i', zoom)
        self.write(CAMERA + PLAYER_IN_GARAGE, '<B', garage)
        self.write(CAMERA + FAILED_CULL, '<B', failed)
        self.write(CAMERA + SCRIPT_ZOOM_CAR, '<B', 0)
        self.write(CAMERA + CAR_ZOOM_BASE, '<3f', base, total, smoothed)
        self.write(TIME_STEP, '<f', time_step)
        self.write(MODE_TO_GO_TO, '<H', NO_MODE)
        self.uc.mem_write(STACK, struct.pack('<I', RETURN))
        self.write(STACK + 0x5C, '<i', arr_pos)
        self.run(0x528AE6, 0x528CD9, esi=CAMERA, ebx=2)
        first_person = int(self.read(MODE_TO_GO_TO, '<H')[0] == 16)
        return (first_person,) + self.read(CAMERA + CAR_ZOOM_BASE, '<3f')

    def ped_zoom(self, zoom, failed, smoothed, time_step):
        self.write(CAMERA + PED_ZOOM, '<i', zoom)
        self.write(CAMERA + FAILED_CULL, '<B', failed)
        self.write(CAMERA + SCRIPT_ZOOM_PED, '<B', 0)
        self.write(CAMERA + ACTIVE_CAM, '<B', 0)
        self.write(CAMERA + PED_ZOOM_SMOOTHED, '<f', smoothed)
        self.write(TIME_STEP, '<f', time_step)
        self.run(0x528F8B, 0x529136, esi=CAMERA, ebx=2)
        return self.read(CAMERA + PED_ZOOM_BASE, '<f')[0], self.read(CAMERA + PED_ZOOM_SMOOTHED, '<f')[0]

    def cull(self, frames, at, failed, close_in):
        self.write(CAMERA + CHECK_CULL_FRAMES, '<II', frames, at)
        self.write(CAMERA + FAILED_CULL, '<B', failed)
        self.close_in = close_in
        self.run(0x52802D, 0x528075, esi=CAMERA)
        at, = self.read(CAMERA + CULL_FRAME_AT, '<I')
        on, = self.read(CAMERA + CULL_CHECKS_ON, '<B')
        failed, = self.read(CAMERA + FAILED_CULL, '<B')
        return at, on, failed

    def call_this(self, address, arg):
        self.uc.mem_write(STACK, struct.pack('<II', RETURN, arg & 0xFFFFFFFF))
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        self.uc.reg_write(UC_X86_REG_ECX, PAD)
        self.calls = {}
        self.uc.emu_start(address, RETURN, count=10_000)
        return self.uc.reg_read(UC_X86_REG_EAX)

    def weapon_queries(self, case):
        mode, buttons, disable, fire_off, l1_off, vital_off, present, use_gun, simplest, attached = case
        self.uc.mem_write(PAD, bytes(0x120))
        new_circle, old_circle, new_cross, old_cross, new_l1, old_l1, new_r1, old_r1 = buttons
        for base, circle, cross, l1, r1 in ((PAD, new_circle, new_cross, new_l1, new_r1),
                                            (PAD + 0x30, old_circle, old_cross, old_l1, old_r1)):
            self.write(base + 0x22, '<h', circle)
            self.write(base + 0x20, '<h', cross)
            self.write(base + 0x08, '<h', l1)
            self.write(base + 0x0C, '<h', r1)
        self.write(PAD + 0x10A, '<H', mode & 0xFFFF)
        self.write(PAD + 0x10E, '<H', disable)
        self.write(PAD + 0x11B, '<B', fire_off)
        self.write(PAD + 0x11C, '<B', l1_off)
        self.write(PAD + 0x11F, '<B', vital_off)
        self.uc.mem_write(PED, bytes(0x500))
        self.write(PED + 0x47C, '<I', INTELLIGENCE)
        self.write(PED + 0xFC, '<I', 0x2013000 if attached else 0)
        self.use_gun = 0x2014000 if use_gun else 0
        self.simplest = TASK if simplest else 0
        self.task_type = simplest
        self.write(TASK, '<I', TASK + 0x100)
        self.write(TASK + 0x100 + 0x10, '<I', TASK_TYPE_STUB)
        ped = PED if present else 0
        weapon = self.call_this(0x540180, ped)
        just = self.call_this(0x540250, ped) & 0xFF
        vital = self.call_this(0x5408B0, ped) & 0xFFFF
        return struct.unpack('<i', struct.pack('<I', weapon))[0], int(just != 0), int(vital != 0)

    def arr_pos(self, appearance, start):
        self.write(STACK + 0x10, '<i', start)
        self.uc.mem_write(STACK, struct.pack('<III', RETURN, appearance & 0xFFFFFFFF, STACK + 0x10))
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        self.calls = {}
        self.uc.emu_start(0x50AF00, RETURN, count=1000)
        found = self.uc.reg_read(UC_X86_REG_EAX) & 0xFF
        return int(found != 0), self.read(STACK + 0x10, '<i')[0]


def random_pad(rng):
    mode = rng.choice([0, 0, 0, 1, 1, 2, 3, 4, 0xFFFF])
    edge = lambda: rng.choice([0, 0, 255, rng.randrange(-32768, 32768)])
    return (mode, edge(), edge(), edge(), edge(), edge(), edge())


def pressed_pad(rng):
    """A pad on which a cycle button just went down."""
    mode = rng.choice([0, 0, 2, 3, 1, 1])
    if mode == 1:
        if rng.random() < 0.5:
            return (mode, 0, 0, 255, 0, 0, 0)
        return (mode, 0, 0, 0, 0, 255, 0)
    return (mode, 255, 0, 0, 0, 0, 0)


def random_conditions(rng):
    rare = lambda: int(rng.random() < 0.12)
    return {'replay': rare(), 'wide': rare(), 'failed': rare(), 'firstPerson': rare(),
            'looking': int(rng.random() < 0.85), 'who': rng.choice([0, 0, 1, 2, 2, 3, -1]),
            'coop': rare(), 'disable1st': int(rng.random() < 0.3)}


def cond_text(c):
    return ' '.join(str(c[k]) for k in ('replay', 'wide', 'failed', 'firstPerson', 'looking', 'who', 'coop',
                                       'disable1st'))


def zoom_float(rng):
    return f32(rng.choice([0.0, 1.0, -1.0, 6.0, 1.4, 15.9, -0.65, rng.uniform(-4.0, 17.0)]))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--seed', type=int, default=20261116)
    parser.add_argument('--cases', type=int, default=3000)
    args = parser.parse_args()
    oracle = Oracle(args.exe)
    rng = random.Random(args.seed)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    lines = 0
    with args.fixture.open('w', newline='\n') as out:
        out.write(f'# camera zoom oracle: exe sha256 {EXE_HASH}, unicorn {UNICORN_VERSION}, seed {args.seed}\n')

        def pad_text(pad):
            return ' '.join(str(v) for v in pad)

        for _ in range(args.cases):
            pad = random_pad(rng)
            up, down = oracle.pad_queries(pad)
            out.write(f'P {pad_text(pad)} = {up} {down}\n')
            lines += 1
        # Every zoom and condition with a pressed and an unpressed pad.
        for _ in range(args.cases):
            pad = pressed_pad(rng) if rng.random() < 0.8 else random_pad(rng)
            c = random_conditions(rng)
            zoom = rng.choice([0, 1, 2, 3, 4, 5, rng.randrange(-3, 9)])
            result = oracle.car_cycle(pad, c, zoom)
            out.write(f'C {pad_text(pad)} {cond_text(c)} {zoom} = {result}\n')
            ped = rng.choice([1, 2, 3, rng.randrange(-2, 6)])
            result = oracle.ped_cycle(pad, c, ped)
            out.write(f'D {pad_text(pad)} {cond_text(c)} {ped} = {result}\n')
            lines += 2
        # The cycle order from the start zoom, pressing the up button (V) again and again.
        for disable in (0, 1):
            c = {'replay': 0, 'wide': 0, 'failed': 0, 'firstPerson': 0, 'looking': 1, 'who': 0, 'coop': 0,
                 'disable1st': disable}
            for mode, pad in ((0, (0, 255, 0, 0, 0, 0, 0)), (1, (1, 0, 0, 0, 0, 255, 0))):
                zoom, ped = 2, 2
                for _ in range(8):
                    result = oracle.car_cycle(pad, c, zoom)
                    out.write(f'C {pad_text(pad)} {cond_text(c)} {zoom} = {result}\n')
                    ped_result = oracle.ped_cycle(pad, c, ped)
                    out.write(f'D {pad_text(pad)} {cond_text(c)} {ped} = {ped_result}\n')
                    zoom, ped = result, ped_result
                    lines += 2
        for _ in range(args.cases):
            zoom = rng.choice([0, 1, 2, 3, 4, 5])
            arr_pos = rng.randrange(0, 5)
            garage, failed = int(rng.random() < 0.15), int(rng.random() < 0.15)
            base, total, smoothed = zoom_float(rng), rng.choice([0.0, 0.0, zoom_float(rng)]), zoom_float(rng)
            time_step = f32(rng.choice([1.0, 1.0, 0.5, rng.uniform(0.01, 3.0)]))
            first, b, t, s = oracle.car_zoom(zoom, arr_pos, garage, failed, base, total, smoothed, time_step)
            out.write(f'Z {zoom} {arr_pos} {garage} {failed} {hexf(base)} {hexf(total)} {hexf(smoothed)} '
                      f'{hexf(time_step)} = {first} {hexf(b)} {hexf(t)} {hexf(s)}\n')
            ped = rng.choice([1, 2, 3])
            smoothed = f32(rng.choice([0.0, 1.5, -0.55, 3.6, 0.5, rng.uniform(-1.0, 4.0)]))
            b, s = oracle.ped_zoom(ped, failed, smoothed, time_step)
            out.write(f'Q {ped} {failed} {hexf(smoothed)} {hexf(time_step)} = {hexf(b)} {hexf(s)}\n')
            lines += 2
        # Smoothing runs, frame after frame, for every car array position and zoom.
        for arr_pos in range(5):
            for zoom in range(6):
                base = total = smoothed = 0.0
                for frame in range(40):
                    time_step = f32(rng.choice([1.0, 1.0, 0.8, rng.uniform(0.2, 2.0)]))
                    first, b, t, s = oracle.car_zoom(zoom, arr_pos, 0, int(frame >= 30), base, total, smoothed,
                                                     time_step)
                    out.write(f'Z {zoom} {arr_pos} 0 {int(frame >= 30)} {hexf(base)} {hexf(total)} {hexf(smoothed)} '
                              f'{hexf(time_step)} = {first} {hexf(b)} {hexf(t)} {hexf(s)}\n')
                    base, total, smoothed = b, t, s
                    lines += 1
        for _ in range(args.cases // 3):
            frames = rng.choice([6, 6, 1, 0, 3, rng.randrange(-2, 10)]) & 0xFFFFFFFF
            at = rng.choice([0, 5, 6, 7, rng.randrange(-3, 12)]) & 0xFFFFFFFF
            failed, close_in = int(rng.random() < 0.5), int(rng.random() < 0.5)
            new_at, on, new_failed = oracle.cull(frames, at, failed, close_in)
            out.write(f'K {frames} {at} {failed} {close_in} = {new_at} {on} {new_failed}\n')
            lines += 1
        for appearance in range(-1, 8):
            for start in (0, 7):
                found, pos = oracle.arr_pos(appearance, start)
                out.write(f'A {appearance} {start} = {found} {pos}\n')
                lines += 1
        for _ in range(args.cases):
            edge = lambda: rng.choice([0, 0, 255, 255, rng.randrange(-32768, 32768)])
            case = (rng.choice([0, 0, 0, 1, 2, 3, 4, 0xFFFF]), tuple(edge() for _ in range(8)),
                    int(rng.random() < 0.1), int(rng.random() < 0.1), int(rng.random() < 0.15),
                    int(rng.random() < 0.15), int(rng.random() < 0.85), int(rng.random() < 0.5),
                    rng.choice([0, 0, 0x3FE, 0x3FC, 0x3FD, 700]), int(rng.random() < 0.2))
            weapon, just, vital = oracle.weapon_queries(case)
            mode, buttons, *rest = case
            out.write(f"W {mode} {' '.join(str(b) for b in buttons)} {' '.join(str(v) for v in rest)} = "
                      f"{weapon} {just} {vital}\n")
            lines += 1
    print(f'wrote {lines} cases to {args.fixture}')


if __name__ == '__main__':
    main()
