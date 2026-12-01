"""Run the 1.0 US CTaskSimpleSwim::ProcessControlInput (0x688A90) in Unicorn on a synthetic player.

The task (m_bFinishedBlending +0x8, m_bAnimBlockRefAdded +0x9, m_nSwimState +0xA, the angles
+0x24..+0x34), the ped (matrix +0x14, CPlayerPedData +0x480, rotations +0x558/+0x55C) and pad 0
(0xB73458) are written from the case; CPad's queries, CPlayerPed::ControlButtonSprint (0x60A610),
HandleSprintEnergy (0x60A550) and CStats::GetFatAndMuscleModifier run unmodified with the x87 at
PC=24 and the CRT's SSE2 maths. Replaced: CPlayerPed::GetPadFromPlayer (pad 0), 0x442020 (false:
one player), CCamera::GetLookDirection (3, looking ahead) and CWaterLevel::GetWaterLevel (no
water). The camera is the PC's mouse-steered one (CCamera::m_bUseMouse3rdPerson = 1); the port
has no pad-steered branch.

Fixture lines, floats as bits in hex:
    swim <state> <finished> <blockRef> <rotationX turningRotationY upperTorsoRotationX aimingRotation
         stateChanger> <current aim mbr timeCanRun moveSpeed> <sprintDisabled adrenaline>
         <front xyz> <timeStep> <ms> <timeCanRunMax> <new pad: 24 shorts> <old pad: 24 shorts>
         = <state> <the five angles> <aim mbr timeCanRun moveSpeed>
Only generated fixture data is written.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import struct

from prepare_collision_oracle import Oracle
from prepare_ped_physics_oracle import EXE_HASH, bits, f32
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_MXCSR

PROCESS_CONTROL_INPUT = 0x688A90
GET_FAT_AND_MUSCLE_MODIFIER = 0x559AF0
GET_PAD_FROM_PLAYER = 0x609560
TWO_PLAYER = 0x442020
GET_LOOK_DIRECTION = 0x50AE90
GET_WATER_LEVEL = 0x6EB690
SSE2_AVAILABLE = 0xC9C400
PADS = 0xB73458
MOUSE_3RD_PERSON = 0xB6EC2E
CAMERA_ACTIVE = 0xB6F081
CAMERA_FRONT = 0xB6F32C          # TheCamera.Cams[0].Front
TIME_STEP, TIME_MS = 0xB7CB5C, 0xB7CB84
PLAYER_IN_FOCUS, DOES_NOT_GET_TIRED = 0xB7CD74, 0xB7CEE4
STATES = (0, 1, 2, 3, 4, 5)      # tread, sprint, sprinting, dive, underwater sprinting, back to surface


class SwimOracle(Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.put(SSE2_AVAILABLE, '<I', 1)

        def ret(value, pop):
            def hook(uc, *_):
                sp = uc.reg_read(UC_X86_REG_ESP)
                uc.reg_write(UC_X86_REG_EAX, value)
                uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
                uc.reg_write(UC_X86_REG_EIP, struct.unpack('<I', uc.mem_read(sp, 4))[0])
            return hook

        for address, hook in ((GET_PAD_FROM_PLAYER, ret(PADS, 0)), (TWO_PLAYER, ret(0, 0)),
                              (GET_LOOK_DIRECTION, ret(3, 0)), (GET_WATER_LEVEL, ret(0, 0))):
            self.uc.hook_add(UC_HOOK_CODE, hook, begin=address, end=address)
        self.result = self.alloc(bytes(4))
        self.store = self.alloc(b'\xd9\x1d' + struct.pack('<I', self.result) + b'\x90\x90')

    def put(self, address, fmt, *values):
        self.uc.mem_write(address, struct.pack(fmt, *values))

    def call(self, address, *args, ecx=None, count=50_000_000):
        self.uc.reg_write(UC_X86_REG_MXCSR, 0x1F80)
        return super().call(address, *args, ecx=ecx, count=count)

    def time_can_run_max(self):
        self.call(GET_FAT_AND_MUSCLE_MODIFIER, 7)
        self.uc.emu_start(self.store, self.store + 6)
        return self.read(self.result, '<f')[0]


def angle(rng):
    return f32(rng.choice([rng.uniform(-math.pi, math.pi), rng.uniform(-0.3, 0.3), 0.0,
                           rng.uniform(-1.4, 1.4), rng.uniform(-4.0, 4.0)]))


def pad_state(rng):
    pad = [0] * 24
    pad[0], pad[1] = rng.choice([(0, 0), (0, -128), (rng.randint(-128, 128), rng.randint(-128, 128)),
                                 (rng.randint(-40, 40), rng.randint(-128, 0))])
    for button in (14, 15, 16, 17, 6, 7, 5, 4):  # square, triangle, cross, circle, R1, R2, L2, L1
        pad[button] = rng.choice([0, 0, 0, 255])
    return pad


def prepare(args):
    o = SwimOracle(args.exe)
    rng = random.Random(0x688A90)
    o.put(MOUSE_3RD_PERSON, '<B', 1)
    o.put(CAMERA_ACTIVE, '<B', 0)
    o.put(PLAYER_IN_FOCUS, '<B', 0)
    o.put(DOES_NOT_GET_TIRED, '<B', 0)
    task = o.alloc(bytes(0x60))
    ped = o.alloc(bytes(0x800))
    matrix = o.alloc(bytes(0x48))
    data = o.alloc(bytes(0x200))
    o.put(ped + 0x14, '<I', matrix)
    o.put(ped + 0x480, '<I', data)
    o.put(matrix + 0x10, '<3f', 0.0, 1.0, 0.0)
    max_run = o.time_can_run_max()
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        for _ in range(args.cases):
            state = rng.choice(STATES + (4, 4, 2, 0))
            finished, block = (1, 1) if rng.random() < 0.93 else (rng.randrange(2), rng.randrange(2))
            angles = [angle(rng) for _ in range(4)] + [f32(rng.choice([0.0, 0.0, rng.uniform(-1.0, 1.0), 0.5]))]
            cur, aim = angle(rng), angle(rng)
            mbr = f32(rng.choice([0.0, 1.0, rng.uniform(0.0, 3.0)]))
            can_run = f32(rng.choice([rng.uniform(-150.0, 150.0), 0.0, -150.0, max_run, rng.uniform(140, 160)]))
            move_speed = f32(rng.choice([0.0, 0.0, rng.uniform(0.0, 10.0), 5.0, 10.0]))
            disabled, adrenaline = int(rng.random() < 0.05), int(rng.random() < 0.05)
            heading = rng.uniform(-math.pi, math.pi)
            pitch = rng.choice([0.0, rng.uniform(-1.2, 1.2), rng.uniform(-0.2, 0.2)])
            front = (f32(-math.sin(heading) * math.cos(pitch)), f32(math.cos(heading) * math.cos(pitch)),
                     f32(math.sin(pitch)))
            step = f32(rng.choice([1.0, 1.0, rng.uniform(0.2, 3.0), 0.5]))
            ms = rng.randint(0, 10_000_000)
            new, old = pad_state(rng), pad_state(rng) if rng.random() < 0.5 else [0] * 24

            o.put(task + 0x8, '<BBh', finished, block, state)
            o.put(task + 0x24, '<5f', *angles)
            o.put(ped + 0x558, '<2f', cur, aim)
            o.put(data + 0x14, '<3f', mbr, can_run, move_speed)
            o.put(data + 0x34, '<I', 2 if adrenaline else 0)
            o.put(data + 0x84, '<B', disabled)
            o.put(CAMERA_FRONT, '<3f', *front)
            o.put(TIME_STEP, '<f', step)
            o.put(TIME_MS, '<I', ms)
            o.put(PADS, '<24h', *new)
            o.put(PADS + 0x30, '<24h', *old)
            o.put(PADS + 0x10A, '<hhh', 0, 0, 0)
            o.put(PADS + 0x11A, '<5B', 0, 0, 0, 0, 0)
            o.call(PROCESS_CONTROL_INPUT, ped, ecx=task)

            after_state, = o.read(task + 0xA, '<h')
            after_angles = o.read(task + 0x24, '<5f')
            after_aim, = o.read(ped + 0x55C, '<f')
            after_data = o.read(data + 0x14, '<3f')
            fields = ([state, finished, block] + [f'{bits(v):08x}' for v in angles + [cur, aim, mbr, can_run, move_speed]]
                      + [disabled, adrenaline] + [f'{bits(v):08x}' for v in front + (step,)] + [ms, f'{bits(max_run):08x}']
                      + new + old)
            result = [after_state] + [f'{bits(v):08x}' for v in after_angles + (after_aim,) + after_data]
            out.write('swim ' + ' '.join(map(str, fields)) + ' = ' + ' '.join(map(str, result)) + '\n')
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'cases': args.cases,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24, CRT SSE2 maths; original ProcessControlInput with CPad, '
                          'ControlButtonSprint, HandleSprintEnergy and GetFatAndMuscleModifier'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{args.cases} swim inputs')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--cases', type=int, default=20000)
    prepare(parser.parse_args())
