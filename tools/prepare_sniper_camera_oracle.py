"""Run the first-person weapon cameras of gta_sa.exe 1.0 US in Unicorn and write a fixture.

Usage: python tools/prepare_sniper_camera_oracle.py <gta_sa.exe> <fixture> [--seed N]

CCam::Process_M16_1stPerson (0x5105C0) in MODE_SNIPER, MODE_M16_1STPERSON and MODE_CAMERA and
CCam::Process_Rocket (0x511B50) in MODE_ROCKETLAUNCHER and MODE_ROCKETLAUNCHER_HS run on
TheCamera.Cams[0] for sequences of frames over a synthetic player on foot (not attached): the
zoom by wheel and keys, WellBufferMe, ClipBeta, GetVectorsReadyForRW, the CRT pow and the CPad
mouse state run as they are. Substituted and recorded: CPed::IsPlayer, GetBonePosition (the
head), CPad::SniperZoomIn/Out and LookAroundLeftRight/UpDown, the controller's mouse buttons for
the zoom actions, CEntity::UpdateRwFrame/UpdateRpHAnim, CWorld::GetIsLineOfSightClear (a
scripted answer per call), RwCameraSetNearClipPlane and, for the heat seeker,
PickTargetForHeatSeekingMissile (no target; its lock-on is not ported and not compared).
The fixture is derived data for tests/sniper_camera_comparison.cpp. Needs unicorn.
"""
import argparse
import math
from pathlib import Path
import random
import struct

from prepare_area_effect_oracle import Emu, HEAP, f32, bits, hx, STEP, TIME
from unicorn.x86_const import UC_X86_REG_ECX

CAM = 0xB6F19C
PADS = 0xB73458
MOUSE_Z, MOUSE_X, MOUSE_Y = 0xB73420, 0xB73424, 0xB73428
TARGET_FOV, LINE_BLOCKED = 0xB6FFE8, 0xB6FFF4
FIELDS = [('reset', 'B', 0xA), ('checks', 'B', 0x3), ('initial', 'f', 0xA8), ('alpha', 'f', 0xAC),
          ('alphaSpeed', 'f', 0xB0), ('fov', 'f', 0xB4), ('fovSpeed', 'f', 0xB8), ('beta', 'f', 0xBC),
          ('betaSpeed', 'f', 0xC0), ('front', '3f', 0x190), ('source', '3f', 0x19C), ('up', '3f', 0x1B4)]


class CameraOracle:
    def __init__(self, emu):
        self.emu = e = emu
        e.hook(0x5DF8F0, lambda uc: e.ret(uc, 1, 0))
        e.hook(0x52F580, self.mouse_button)
        e.hook(0x540B30, lambda uc: e.ret(uc, int(self.frame['zoomIn']), 0))
        e.hook(0x540B80, lambda uc: e.ret(uc, int(self.frame['zoomOut']), 0))
        e.hook(0x540BD0, lambda uc: e.ret(uc, self.frame['stickX'], 4))
        e.hook(0x540CC0, lambda uc: e.ret(uc, self.frame['stickY'], 4))
        e.hook(0x532B00, lambda uc: e.ret(uc, 0, 0))
        e.hook(0x532B20, lambda uc: e.ret(uc, 0, 0))
        e.hook(0x5E4280, self.bone)
        e.hook(0x56A490, self.line)
        e.hook(0x7EE1D0, self.near_clip)
        e.hook(0x73E560, lambda uc: e.ret(uc, 0, 0))  # PickTargetForHeatSeekingMissile

    def mouse_button(self, uc):
        action = self.emu.arg(0)
        self.emu.ret(uc, self.frame['zoomInButton'] if action == 8 else self.frame['zoomOutButton'], 4)

    def bone(self, uc):
        e = self.emu
        if e.arg(1) != 5 or e.arg(2) != 1:
            raise RuntimeError('unexpected GetBonePosition')
        e.write(e.arg(0), '<3f', *self.frame['head'])
        e.ret(uc, 0, 0xC)

    def line(self, uc):
        e = self.emu
        flags = [e.arg(i) & 0xFF for i in range(2, 9)]
        if flags != [1, 1, 0, 1, 0, 1, 1]:
            raise RuntimeError('unexpected line flags %r' % flags)
        index = len(self.lines)
        clear = self.frame['clear'][index] if index < 3 else True
        self.lines.append([*e.read(e.arg(0), '<3I'), *e.read(e.arg(1), '<3I')])
        e.ret(uc, int(clear), 0)

    def near_clip(self, uc):
        self.near = self.emu.arg(1)
        self.emu.ret(uc, self.emu.arg(0), 0)

    def state(self):
        out = []
        for _, fmt, offset in FIELDS:
            out += self.emu.read(CAM + offset, '<' + fmt.replace('f', 'I'))
        out += self.emu.read(TARGET_FOV, '<I') + self.emu.read(LINE_BLOCKED, '<B')
        return [hx(v) for v in out]

    def sequence(self, index, rng, out):
        e = self.emu
        e.top = HEAP
        mode = rng.choice([7, 7, 7, 34, 46, 8, 51])
        ped = e.alloc(0x800)
        matrix = e.alloc(0x48)
        data = e.alloc(0x200)
        e.write(ped + 0x36, '<B', 3)
        e.write(ped + 0x14, '<I', matrix)
        e.write(ped + 0x480, '<I', data)
        e.write(CAM + 0x21C, '<I', ped)
        e.write(0xB6F980, '<I', ped)
        e.hook(0x56E210, lambda uc: e.ret(uc, ped, 0))
        e.write(CAM + 0xC, '<h', mode)
        e.write(CAM + 0x120, '<I', 0)
        use_mouse = rng.random() < 0.8
        targeted = rng.random() < 0.15
        e.write(0xB6EC2E, '<B', int(use_mouse))
        e.write(ped + 0x71C, '<I', 0x1234 if targeted else 0)
        e.write(ped + 0xFC, '<I', 0)
        accel = [f32(rng.choice([0.0025, rng.uniform(0.0003, 0.005)])), f32(rng.choice([0.0015, rng.uniform(0.0003, 0.005)]))]
        e.write(0xB6EC1C, '<f', accel[0])
        e.write(0xB6EC18, '<f', accel[1])
        start = {'reset': 1, 'checks': rng.choice([0, 1]), 'alpha': f32(rng.uniform(-1.6, 1.6)),
                 'beta': f32(rng.uniform(-4, 4)), 'fov': f32(rng.choice([70.0, rng.uniform(10, 80)])),
                 'fovSpeed': f32(rng.uniform(-1, 1)), 'alphaSpeed': f32(rng.uniform(-0.1, 0.1)),
                 'betaSpeed': f32(rng.uniform(-0.1, 0.1)), 'targetFov': f32(rng.uniform(10, 80)),
                 'blocked': rng.choice([0, 1])}
        e.write(CAM + 0xA, '<B', start['reset'])
        e.write(CAM + 0x3, '<B', start['checks'])
        e.write(CAM + 0xAC, '<ff', start['alpha'], start['alphaSpeed'])
        e.write(CAM + 0xB4, '<ff', start['fov'], start['fovSpeed'])
        e.write(CAM + 0xBC, '<ff', start['beta'], start['betaSpeed'])
        e.write(TARGET_FOV, '<f', start['targetFov'])
        e.write(LINE_BLOCKED, '<B', start['blocked'])
        head = 'Q %s %s %d %d %s %s ' % (hx(index), hx(mode), use_mouse, targeted, hx(bits(accel[0])), hx(bits(accel[1])))
        head += ' '.join([str(start['checks']), *[hx(bits(start[k])) for k in ('alpha', 'beta', 'fov', 'fovSpeed',
                          'alphaSpeed', 'betaSpeed', 'targetFov')], str(start['blocked'])])
        out.append(head)
        centre = [f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-3000, 3000)), f32(rng.uniform(0, 100))]
        for _ in range(rng.choice([1, 10, 40])):
            heading = rng.uniform(-7, 7)
            fr = {
                # 12 passes WellBufferMe's cap of 10 (CTimer never gives more than 3).
                'step': f32(rng.choice([1.0, rng.uniform(0.0, 3.0), 0.0, -0.5, 12.0])),
                'time': rng.randrange(0, 1 << 32),
                'wheel': f32(rng.choice([0.0, 0.0, 1.0, -1.0, 3.0, -2.0, 0.5])),
                'mouseX': f32(rng.choice([0.0, 0.0, rng.uniform(-30, 30)])),
                'mouseY': f32(rng.choice([0.0, 0.0, rng.uniform(-30, 30)])),
                'zoomIn': rng.random() < 0.25, 'zoomOut': rng.random() < 0.25,
                'zoomInButton': rng.choice([4, 4, 5, 0]), 'zoomOutButton': rng.choice([5, 5, 4, 0]),
                'stickX': rng.choice([0, 1, -1, 2, -128, 127, rng.randrange(-128, 128)]),
                'stickY': rng.choice([0, 1, -1, 2, -128, 127, rng.randrange(-128, 128)]),
                'disabled': rng.choice([0, 0, 0, 1]), 'disabled2': rng.choice([0, 0, 0, 1]),
                'ducking': rng.random() < 0.3, 'rotation': f32(rng.uniform(-7, 7)),
                'head': [f32(c + rng.uniform(-1, 1)) for c in centre],
                'forward': [f32(-math.sin(heading)), f32(math.cos(heading)), 0.0],
                'right': [f32(math.cos(heading)), f32(math.sin(heading)), 0.0],
                'clear': [rng.random() < 0.85 for _ in range(3)],
            }
            self.frame, self.lines, self.near = fr, [], None
            e.write(STEP, '<f', fr['step'])
            e.write(TIME, '<I', fr['time'])
            e.write(MOUSE_Z, '<3f', fr['wheel'], fr['mouseX'], fr['mouseY'])
            e.write(PADS + 0x10E, '<h', fr['disabled'])
            e.write(PADS + 0x117, '<B', fr['disabled2'])
            e.write(ped + 0x46C, '<I', 0x4000000 if fr['ducking'] else 0)
            e.write(ped + 0x558, '<ff', fr['rotation'], fr['rotation'])
            e.write(matrix, '<3f', *fr['right'])
            e.write(matrix + 0x10, '<3f', *fr['forward'])
            vec = e.alloc(0x10)
            if mode in (8, 51):
                e.call(0x511B50, [vec, 0, 0, 0, int(mode == 51)], ecx=CAM)
            else:
                e.call(0x5105C0, [vec, 0, 0, 0], ecx=CAM)
            heading_after = e.read(ped + 0x558, '<II')
            line = ['F', hx(bits(fr['step'])), hx(fr['time']), hx(bits(fr['wheel'])), hx(bits(fr['mouseX'])),
                    hx(bits(fr['mouseY'])), str(int(fr['zoomIn'])), str(int(fr['zoomOut'])), str(fr['zoomInButton']),
                    str(fr['zoomOutButton']), str(fr['stickX']), str(fr['stickY']), str(fr['disabled']),
                    str(fr['disabled2']), str(int(fr['ducking'])), hx(bits(fr['rotation'])),
                    *[hx(bits(v)) for v in fr['head'] + fr['forward'] + fr['right']],
                    ''.join('1' if c else '0' for c in fr['clear']), '=', *self.state(), *map(hx, heading_after),
                    'N', hx(self.near) if self.near is not None else '-', 'L', str(len(self.lines))]
            line += [':'.join(map(hx, l)) for l in self.lines]
            out.append(' '.join(line))


def pad_cases(emu, rng, out, count):
    """CPad::SniperZoomIn/Out and LookAroundLeftRight/UpDown on generated pad states."""
    for name in (0x540B30, 0x540B80, 0x540BD0, 0x540CC0):
        emu.hook(name, lambda uc: None)  # run as they are here (the camera part stubs them)
    ped = emu.alloc(0x200)
    for _ in range(count):
        state = [rng.choice([0, 0, 255, rng.randrange(-128, 128), 35, -35, 36, -36, 127, -128]) for _ in range(24)]
        mode = rng.choice([0, 0, 1, 2, 3, 4])
        disabled = rng.choice([0, 0, 0, 1])
        swap, mouse, flag, attached = (rng.random() < 0.3, rng.random() < 0.6, rng.random() < 0.5, rng.random() < 0.3)
        emu.write(PADS, '<24h', *state)
        emu.write(PADS + 0x10A, '<hhhh', mode, 0, disabled, 0)
        emu.write(0x8CD782, '<B', int(swap))
        emu.write(0xB6EC2E, '<B', int(mouse))
        emu.write(0xB73403, '<B', int(flag))
        emu.write(ped + 0xFC, '<I', 0x1234 if attached else 0)
        zin = emu.call(0x540B30, [], ecx=PADS) & 0xFF
        zout = emu.call(0x540B80, [], ecx=PADS) & 0xFF
        lr = emu.call(0x540BD0, [ped], ecx=PADS) & 0xFFFF
        ud = emu.call(0x540CC0, [ped], ecx=PADS) & 0xFFFF
        out.append(' '.join(['K', *map(str, state), str(mode), str(disabled), str(int(swap)), str(int(mouse)),
                             str(int(flag)), str(int(attached)), hx(zin), hx(zout), hx(lr), hx(ud)]))


def buffer_cases(emu, rng, out, count):
    """WellBufferMe (0x509AE0) called directly, the angle variant too, steps beyond its cap of 10."""
    cur, speed = emu.alloc(4), emu.alloc(4)
    for _ in range(count):
        target, current = f32(rng.uniform(-10, 80)), f32(rng.uniform(-10, 80))
        sp = f32(rng.uniform(-2, 2))
        maxs, acc = f32(rng.choice([0.5, rng.uniform(0, 1)])), f32(rng.choice([0.25, rng.uniform(0, 1)]))
        angle = rng.random() < 0.3
        step = f32(rng.choice([1.0, rng.uniform(0, 3), 12.0, rng.uniform(5, 20)]))
        emu.write(STEP, '<f', step)
        emu.write(cur, '<f', current)
        emu.write(speed, '<f', sp)
        emu.call(0x509AE0, [bits(target), cur, speed, bits(maxs), bits(acc), int(angle)])
        out.append(' '.join(['W', *[hx(bits(v)) for v in (target, current, sp, maxs, acc, step)], str(int(angle)),
                             hx(emu.read(cur, '<I')[0]), hx(emu.read(speed, '<I')[0])]))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe')
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--seed', type=int, default=7)
    parser.add_argument('--sequences', type=int, default=600)
    args = parser.parse_args()
    emu = Emu(args.exe)
    oracle = CameraOracle(emu)
    rng = random.Random(args.seed)
    lines = []
    for i in range(args.sequences):
        oracle.sequence(i, rng, lines)
    pad_cases(emu, rng, lines, 3000)
    buffer_cases(emu, rng, lines, 3000)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    args.fixture.write_text('\n'.join(lines) + '\n', encoding='ascii')
    print('wrote %d lines to %s' % (len(lines), args.fixture))


if __name__ == '__main__':
    main()
