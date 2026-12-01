"""Run the 1.0 US vehicle cinematic camera in Unicorn and write a fixture for
tests/obbe_camera_comparison.cpp.

Each case is a run of camera frames. A frame with the cinematic camera on runs, as original code,
the car part of CCamera::CamControl (0x5267C0) with CCamera::IsItTimeForNewcam (0x51D770),
CCamera::TryToStartNewCamMode (0x51E560), CCam::Process_DW_HeliChaseCam (0x51A740) with
CHandShaker (0x50D860, 0x50D930), Finalise_DW_CineyCams (0x50DD70),
IsTimeToExitThisDWCineyCamMode (0x517400), GetCoreDataForDWCineyCamMode (0x517130) and
CCamera::SetCamPositionForFixedMode (0x50BEC0); then CCam::Process's second DW call
(0x527BEF) or CCam::Process_Fixed (0x51D470) for the mode the last TakeControl chose. A frame
with the camera off clears bDidWeProcessAnyCinemaCam as CamControl 0x52A750 does.

Python stubs stand in for the world and the player: FindPlayerCoors/Speed/Vehicle/Entity/Ped,
GetWantedLevel, the vehicle pool, CEntity::GetIsOnScreen, CCamera::TakeControl (recorded),
RwCameraSetNearClipPlane (recorded), CText::Get, CHud::SetHelpMessage (recorded), rand() (the CRT
LCG, seeded per case). The world queries (GetIsLineOfSightClear, FindGroundZFor3DCoord,
FindRoofZFor3DCoord, GetWaterLevel, TestSphereAgainstWorld, ProcessLineOfSight) answer from an
FNV-1a hash of their arguments' bits, which the test computes the same way. Only generated data
is written; no executable bytes are stored. Needs unicorn.

Usage: python tools/prepare_obbe_camera_oracle.py <gta_sa.exe> <fixture.txt> [--seed N]
"""
import argparse
import hashlib
import math
from pathlib import Path
import random
import struct

from exe_disasm import Image
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import (UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_FPCW,
                               UC_X86_REG_MXCSR)

EXE_HASH = '237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059'
RETURN = 0x3000000
CAVE = RETURN + 0x100      # fld dword [FLOAT_OUT]; ret
FLOAT_OUT = RETURN + 0x200
STACK = 0x20F0000
HEAP = 0x2000000           # fake entities

CAMERA = 0xB6F028
CAM0 = 0xB6F19C
PAD = 0xB73458
TIME_MS, FRAME, STEP_NON_CLIPPED = 0xB7CB84, 0xB7CB4C, 0xB7CB58
RW_CAMERA_PTR = 0xC1703C
POOL_PTR = 0xB74494
MODEL_INFO_PTRS = 0xA9B0C8

PLAYER_VEHICLE = HEAP + 0x0000
PLAYER_PED = HEAP + 0x1000
SPEED_VEC = HEAP + 0x1800
RW_CAMERA = HEAP + 0x1900
POOL = HEAP + 0x1A00
MODEL_INFO = HEAP + 0x1B00
COL_MODEL = HEAP + 0x1C00
COPS = HEAP + 0x2000       # 0x1000 per vehicle
TEXT = HEAP + 0x8000
TARGET_VEC = HEAP + 0x8100

KIND_LOS, KIND_GROUND, KIND_ROOF, KIND_WATER, KIND_SPHERE, KIND_PLOS = 1, 2, 3, 4, 5, 6


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def hexf(value):
    return f'{bits(value):08x}'


def fnv(kind, words):
    h = 0x811C9DC5
    for byte in bytes([kind]) + b''.join(struct.pack('<I', w) for w in words):
        h = ((h ^ byte) * 0x01000193) & 0xFFFFFFFF
    return h


class Oracle:
    def __init__(self, executable):
        if hashlib.sha256(executable.read_bytes()).hexdigest() != EXE_HASH:
            raise ValueError('Executable bytes differ from the reviewed 1.0 US image')
        image = Image(executable)
        self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        self.uc.mem_map(0, 0x1000)
        self.uc.mem_map(0x400000, 0x1200000)
        self.uc.mem_map(HEAP, 0x100000)
        self.uc.mem_map(RETURN, 0x100000)
        for va, size, raw in image.sections:
            self.uc.mem_write(va, image.data[raw:raw + size])
        self.uc.mem_write(RETURN, b'\xC3' * 0x100)
        self.uc.mem_write(CAVE, b'\xD9\x05' + struct.pack('<I', FLOAT_OUT) + b'\xC3')
        self.write(RW_CAMERA_PTR, '<I', RW_CAMERA)
        self.write(POOL_PTR, '<I', POOL)
        self.write(MODEL_INFO_PTRS + 4 * 400, '<I', MODEL_INFO)
        self.write(MODEL_INFO_PTRS + 4 * 460, '<I', MODEL_INFO)
        self.write(MODEL_INFO + 0x14, '<I', COL_MODEL)
        self.write(COL_MODEL + 0x24, '<f', 3.0)
        stubs = {
            0x56E010: (self.find_player_coors, 0), 0x56E090: (lambda: SPEED_VEC, 0),
            0x56E0D0: (lambda: PLAYER_VEHICLE if self.frame['inVehicle'] else 0, 0),
            0x56E120: (lambda: PLAYER_VEHICLE, 0), 0x56E210: (lambda: PLAYER_PED, 0),
            0x41BE60: (lambda: self.frame['wanted'], 0), 0x534540: (lambda: self.frame['onScreen'], 0),
            0x41CC10: (self.pool_at, 4), 0x50C7C0: (self.take_control, 0x10),
            0x7EE1D0: (self.near_clip, 0), 0x6A0050: (lambda: TEXT, 4), 0x588BE0: (self.help, 0),
            0x821B1E: (self.rand, 0), 0x56A490: (self.los, 0), 0x6EB690: (self.water, 0),
            0x569E20: (self.sphere, 0), 0x56BA00: (self.plos, 0), 0x534250: (self.bound_centre, 4),
            0x40FD10: (lambda: 0, 0x14),
        }
        for address, (handler, pop) in stubs.items():
            self.uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, d, h=handler, p=pop: self.stub(uc, h, p),
                             begin=address, end=address)
        for address in (0x5696C0, 0x569750):
            self.uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, d, k=address: self.float_stub(uc, k),
                             begin=address, end=address)

    def read(self, address, fmt):
        return struct.unpack(fmt, self.uc.mem_read(address, struct.calcsize(fmt)))

    def write(self, address, fmt, *values):
        self.uc.mem_write(address, struct.pack(fmt, *values))

    def arg(self, index):
        sp = self.uc.reg_read(UC_X86_REG_ESP)
        return self.read(sp + 4 + 4 * index, '<I')[0]

    def farg(self, index):
        return f32(struct.unpack('<f', struct.pack('<I', self.arg(index)))[0])

    def vec_words(self, address):
        return list(self.read(address, '<3I'))

    def stub(self, uc, handler, pop):
        value = handler()
        sp = uc.reg_read(UC_X86_REG_ESP)
        uc.reg_write(UC_X86_REG_EAX, value & 0xFFFFFFFF)
        uc.reg_write(UC_X86_REG_EIP, self.read(sp, '<I')[0])
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)

    def float_stub(self, uc, address):
        x, y, z = self.farg(0), self.farg(1), self.farg(2)
        found_ptr = self.arg(3)
        words = [bits(x), bits(y), bits(z)]
        if address == 0x5696C0:
            h = fnv(KIND_GROUND, words)
            found = h % 4 != 0
            value = f32(z - ((h >> 8) % 2000) / 100.0)
        else:
            h = fnv(KIND_ROOF, words)
            found = h % 3 == 0
            value = f32(z + ((h >> 8) % 2000) / 100.0)
        if found_ptr:
            self.write(found_ptr, '<B', 1 if found else 0)
        self.write(FLOAT_OUT, '<f', value if found else 0.0)
        uc.reg_write(UC_X86_REG_EIP, CAVE)

    # --- stubs ---
    def find_player_coors(self):
        out = self.arg(0)
        self.write(out, '<3f', *self.frame['P'])
        return out

    def pool_at(self):
        index = self.arg(0)
        cops = self.frame['cops']
        return COPS + 0x1000 * index if index < len(cops) and cops[index] is not None else 0

    def take_control(self):
        entity = self.arg(0)
        self.taken = (self.arg(1) & 0xFFFF, -1 if entity == PLAYER_VEHICLE else self.cop_id(entity))
        return 0

    def cop_id(self, entity):
        return self.frame['cops'][(entity - COPS) // 0x1000]['id']

    def near_clip(self):
        value = self.farg(1)
        self.write(RW_CAMERA + 0x80, '<f', value)
        self.clip = value
        self.clip_set = 1
        return self.arg(0)

    def help(self):
        self.help_shown = 1
        return 0

    def rand(self):
        self.rand_state = (self.rand_state * 214013 + 2531011) & 0xFFFFFFFF
        return (self.rand_state >> 16) & 0x7FFF

    def los(self):
        h = fnv(KIND_LOS, self.vec_words(self.arg(0)) + self.vec_words(self.arg(1)))
        return 1 if h % 100 < self.case['los'] else 0

    def water(self):
        x, y, z = self.farg(0), self.farg(1), self.farg(2)
        h = fnv(KIND_WATER, [bits(x), bits(y), bits(z)])
        if h % 8 != 0:
            return 0
        self.write(self.arg(3), '<f', f32(z + ((h >> 8) % 400 - 200) / 100.0))
        return 1

    def sphere(self):
        words = [self.arg(0), self.arg(1), self.arg(2), self.arg(3)]
        return 1 if fnv(KIND_SPHERE, words) % 100 < self.case['sphere'] else 0

    def plos(self):
        h = fnv(KIND_PLOS, self.vec_words(self.arg(0)) + self.vec_words(self.arg(1)))
        return 1 if h % 100 < self.case['plos'] else 0

    def bound_centre(self):
        out = self.arg(0)
        self.write(out, '<3f', *self.frame['P'])
        return out

    # --- running ---
    def run(self, address, args=(), ecx=0):
        sp = STACK
        self.write(sp, '<I', RETURN)
        for i, a in enumerate(args):
            self.write(sp + 4 + 4 * i, '<I', a)
        self.uc.reg_write(UC_X86_REG_ESP, sp)
        self.uc.reg_write(UC_X86_REG_ECX, ecx)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        self.uc.reg_write(UC_X86_REG_MXCSR, 0x1F80)
        self.uc.emu_start(address, RETURN, count=2_000_000)

    def write_matrix(self, base, right, fwd, up, pos):
        self.write(base + 0x14, '<I', base + 0x800)
        self.write(base + 0x800, '<3f', *right)
        self.write(base + 0x810, '<3f', *fwd)
        self.write(base + 0x820, '<3f', *up)
        self.write(base + 0x830, '<3f', *pos)

    def setup_frame(self, frame):
        self.frame = frame
        self.write(TIME_MS, '<I', frame['time'])
        self.write(FRAME, '<I', frame['frameCounter'])
        self.write(STEP_NON_CLIPPED, '<f', frame['step'])
        self.write(PAD + 4, '<h', frame['stick'])
        v = PLAYER_VEHICLE
        self.write(v + 0x36, '<B', 2)
        self.write(v + 0x22, '<h', 460 if frame['skimmer'] else 400)
        self.write(v + 0x590, '<i', 5 if frame['boat'] else 0)
        self.write(v + 0x44, '<3f', *frame['V'])
        self.write(v + 0x50, '<3f', 0.0, 0.0, 0.0)
        self.write_matrix(v, frame['right'], frame['fwd'], frame['up'], frame['P'])
        self.write(SPEED_VEC, '<3f', *frame['V'])
        self.write(CAMERA + 0x958, '<I', v)
        self.write(CAMERA + 0x59, '<B', 0)
        self.write(CAMERA + 0xCF0, '<B', 0)
        self.write(CAM0 + 0x21C, '<I', v)
        self.write(CAM0 + 0x19C, '<3f', *frame['camSource'])
        self.write(POOL + 8, '<i', len(frame['cops']))
        for i, cop in enumerate(frame['cops']):
            base = COPS + 0x1000 * i
            self.write(base + 0x590, '<i', 0 if cop['automobile'] else 3)
            self.write(base + 0x428, '<I', 1 if cop['law'] else 0)
            self.write(base + 0x36, '<B', (3 << 3 | 2) if cop['ai'] else (4 << 3 | 2))
            self.write_matrix(base, cop['right'], cop['fwd'], cop['up'], cop['pos'])
        self.taken_before = self.taken
        self.clip_set = 0
        self.help_shown = 0

    def frame_step(self, frame):
        self.setup_frame(frame)
        if frame['active']:
            self.run(0x5267C0, ecx=CAMERA)
            mode = self.taken[0]
            if mode == 0x38:
                self.run(0x51A740, (0,), ecx=CAM0)
            elif mode == 15:
                self.uc.mem_write(CAM0 + 0x160, bytes(self.uc.mem_read(CAMERA + 0x86C, 12)))
                self.write(CAM0 + 0x16C, '<3f', 0.0, 0.0, 0.0)
                self.write(TARGET_VEC, '<3f', *frame['P'])
                self.run(0x51D470, (TARGET_VEC, 0, 0, 0), ecx=CAM0)
        else:
            self.write(0xB6EC2D, '<B', 0)
        return self.outputs()

    def outputs(self):
        r = self.read
        out = [r(0x8CCEEC, '<i')[0], r(0x8CC471, '<b')[0], r(0x8CCDF4, '<B')[0], r(0x8CC381, '<b')[0],
               r(0xB70120, '<I')[0], r(0xB6EC2D, '<B')[0], r(CAMERA + 0xC34, '<i')[0], self.help_shown,
               self.taken[0], self.taken[1]]
        out += [hexf(x) for x in r(CAMERA + 0x86C, '<3f')]
        out += [r(CAMERA + 0x31, '<B')[0], hexf(r(CAMERA + 0x138, '<f')[0]), self.clip_set, hexf(self.clip)]
        out += [self.rand_state, r(0x8CC488, '<i')[0], r(0x8CCB9C, '<I')[0], r(0x8CCBA0, '<I')[0],
                r(0x8CCBA4, '<I')[0], r(0xB6EC70, '<B')[0]]
        out += [hexf(x) for x in r(0xB70058, '<3f')]
        out += [r(0x8CCD24, '<i')[0]]
        out += [hexf(x) for x in r(0xB6ECA0, '<3f')]
        out += [hexf(x) for x in r(0xB6ECA0 + 0x24, '<3f')]
        view = 1 if self.taken[0] in (15, 0x38) else 0
        out.append(view)
        for offset in (0x19C, 0x190, 0x1B4):
            out += [hexf(x) for x in r(CAM0 + offset, '<3f')]
        out.append(hexf(r(CAM0 + 0xB4, '<f')[0]))
        return out

    def reset_case(self, case, seed):
        self.case = case
        self.rand_state = seed
        self.taken = (-1, -1)
        self.clip = 0.0
        # The executable's initial values of the statics this run touches.
        self.write(0x8CCEEC, '<i', -1)
        self.write(0x8CC471, '<b', 1)
        self.write(0x8CCDF4, '<B', 1)
        self.write(0x8CC381, '<b', 2)
        self.write(0xB70120, '<I', 0)
        self.write(0xB6EC2D, '<B', 0)
        self.write(CAMERA + 0xC34, '<i', 30)
        self.write(CAMERA + 0x31, '<B', 0)
        self.write(CAMERA + 0x138, '<f', 0.0)
        self.write(CAMERA + 0x86C, '<3f', 0.0, 0.0, 0.0)
        self.write(0x8CC488, '<i', 0)
        self.write(0x8CCB9C, '<I', 0)
        self.write(0x8CCBA0, '<II', 0, 0)
        self.uc.mem_write(0xB6EC5C, bytes(29))
        self.write(0xB70058, '<3f', 0.0, 0.0, 0.0)
        self.write(0xB70064, '<I', 1)
        self.write(0x8CCD24, '<i', 100)
        self.write(RW_CAMERA + 0x80, '<f', 0.0)
        self.uc.mem_write(0xB6FE8C, bytes(0x30))
        # gHandShaker[0] after SetDefaults without its Reset (the test starts from the same values).
        hs = 0xB6ECA0
        self.write(hs, '<3f', 0.0, 0.0, 0.0)
        self.write(hs + 0x0C, '<3f', f32(0.02), f32(0.02), f32(0.01))
        self.write(hs + 0x18, '<3f', f32(0.0002), f32(0.0002), f32(0.0001))
        self.write(hs + 0x24, '<3f', 0.0, 0.0, 0.0)
        self.write(hs + 0x30, '<3f', f32(1.3), f32(1.3), f32(1.4))
        self.write(hs + 0x84, '<ffif', f32(0.3), 1.0, 20, f32(0.001))
        self.uc.mem_write(0xB6FEC0, bytes(0x9C))
        self.write(CAM0 + 0x190, '<3f', 0.0, 0.0, -1.0)
        self.write(CAM0 + 0x1B4, '<3f', 0.0, 0.0, 1.0)
        self.write(CAM0 + 0xB4, '<f', 70.0)


def unit(rng):
    while True:
        v = [rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-0.2, 0.2)]
        n = math.sqrt(sum(c * c for c in v))
        if n > 0.1:
            return [f32(c / n) for c in v]


def frames_for_case(rng, count):
    frames = []
    pos = [rng.uniform(-2000, 2000), rng.uniform(-2000, 2000), rng.uniform(0, 60)]
    time = rng.randrange(1000, 3_000_000)
    counter = rng.randrange(10, 1_000_000)
    fwd = unit(rng)
    wanted = rng.choice([0, 0, 1, 3])
    for i in range(count):
        if rng.random() < 0.05:
            fwd = unit(rng)
        speed = rng.choice([0.0, rng.uniform(0.05, 1.2)])
        V = [f32(fwd[0] * speed), f32(fwd[1] * speed), f32(rng.uniform(-0.05, 0.05))]
        pos = [f32(pos[0] + V[0] * 1.5), f32(pos[1] + V[1] * 1.5), f32(pos[2] + V[2])]
        right = [f32(fwd[1]), f32(-fwd[0]), 0.0]
        up = [0.0, 0.0, 1.0]
        time += rng.choice([16, 17, 33, 33, 50, rng.randrange(1, 400), rng.randrange(1000, 22000)])
        counter += 1 if rng.random() < 0.95 else rng.randrange(2, 5)
        stick = rng.choice([0, 0, 0, 0, rng.randrange(-128, 128), 128 if rng.random() < 0.5 else -128])
        cops = []
        for c in range(rng.choice([0, 0, 1, 3])):
            cf = fwd if rng.random() < 0.6 else unit(rng)
            back = rng.uniform(-40, 40)
            cops.append({'id': 100 + c, 'automobile': rng.random() < 0.85, 'law': rng.random() < 0.8,
                         'ai': rng.random() < 0.8,
                         'pos': [f32(pos[0] - fwd[0] * back + rng.uniform(-3, 3)),
                                 f32(pos[1] - fwd[1] * back + rng.uniform(-3, 3)), f32(pos[2])],
                         'right': [f32(cf[1]), f32(-cf[0]), 0.0], 'fwd': cf, 'up': [0.0, 0.0, 1.0]})
        frames.append({
            'active': 1 if rng.random() < 0.93 or i < 3 else 0, 'time': time & 0xFFFFFFFF,
            'frameCounter': counter, 'step': f32(rng.choice([1.0, 1.66, 0.5, rng.uniform(0.2, 3.0)])),
            'stick': stick, 'inVehicle': 1, 'boat': 1 if rng.random() < 0.05 else 0,
            'skimmer': 1 if rng.random() < 0.3 else 0, 'onScreen': 1 if rng.random() < 0.7 else 0,
            'wanted': wanted, 'P': pos, 'V': V,
            'camSource': [f32(pos[0] + rng.uniform(-30, 30)), f32(pos[1] + rng.uniform(-30, 30)),
                          f32(pos[2] + rng.uniform(-2, 20))],
            'right': right, 'fwd': fwd, 'up': up, 'cops': cops})
    return frames


def frame_inputs(f):
    out = [f['active'], f['time'], f['frameCounter'], hexf(f['step']), f['stick'], f['inVehicle'], f['boat'],
           f['skimmer'], f['onScreen'], f['wanted']]
    for key in ('P', 'V', 'camSource', 'right', 'fwd', 'up'):
        out += [hexf(x) for x in f[key]]
    out.append(len(f['cops']))
    for c in f['cops']:
        out += [c['id'], int(c['automobile']), int(c['law']), int(c['ai'])]
        for key in ('pos', 'right', 'fwd', 'up'):
            out += [hexf(x) for x in c[key]]
    return out


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('executable', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--seed', type=int, default=197)
    parser.add_argument('--cases', type=int, default=120)
    args = parser.parse_args()
    rng = random.Random(args.seed)
    oracle = Oracle(args.executable)
    lines = ['# obbe camera oracle: C los sphere plos randSeed frames / F inputs | outputs']
    for case_index in range(args.cases):
        case = {'los': rng.choice([30, 60, 85, 100]), 'sphere': rng.choice([0, 10, 40]),
                'plos': rng.choice([0, 15, 50])}
        seed = rng.randrange(0, 1 << 32)
        frames = frames_for_case(rng, rng.randrange(20, 90))
        oracle.reset_case(case, seed)
        lines.append(f"C {case['los']} {case['sphere']} {case['plos']} {seed} {len(frames)}")
        for f in frames:
            outputs = oracle.frame_step(f)
            lines.append('F ' + ' '.join(str(x) for x in frame_inputs(f)) + ' | '
                         + ' '.join(str(x) for x in outputs))
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    args.fixture.write_text('\n'.join(lines) + '\n')
    print(f'{args.cases} cases written to {args.fixture}')


if __name__ == '__main__':
    main()
