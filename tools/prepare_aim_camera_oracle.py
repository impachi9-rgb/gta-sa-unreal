"""Run the 1.0 US aim camera in Unicorn and write a fixture for tests/follow_camera_behavior.cpp.

Executes CCam::Process (0x526FC0) for TheCamera.Cams[0] in MODE_AIMWEAPON (53) with a synthetic
player on foot as target: the player part of CCam::Process, CCam::Process_AimWeapon (0x521500),
ResetDuckingSystem, HandleCameraMotionForDuckingDuringAim, SetColVarsAimWeapon,
CameraColDetAndReact, Find3rdPersonQuickAimPitch, the CPad queries and the CRT tan/acos/asin/pow
run as original code. The ped's weapon info, IsTypeMelee, the fighting task, the haircut query,
UpdateRpHAnim, SetHeading and UpdateRW are Python stubs that return the case's inputs and
record their arguments; the rest is the follow camera oracle's (prepare_follow_camera_oracle.py).
The ped has no targeted entity, is not in a vehicle and CTheScripts'
fCameraHeadingStepWhenPlayerIsAttached is 0: those branches are not ported.
Only generated data is written; no executable bytes are stored. Needs unicorn and capstone.

Usage: python tools/prepare_aim_camera_oracle.py <gta_sa.exe> <fixture.txt> [--seed N]
"""
import argparse
import math
from pathlib import Path
import random
import struct

from exe_disasm import Image
import prepare_follow_camera_oracle as follow
from prepare_follow_camera_oracle import CAM, INITIAL_STATE, NAN_SENTINEL, STATE, Coverage, f32, fmt
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION

MODE_AIMWEAPON = 0x35
AIM_STATE = STATE + [
    ('aimGuard', 'i', 0xB70110), ('aimLockOnPoint', 'v', 0xB70104), ('meleeAimPitch', 'f', 0xB70100),
    ('meleeAimYaw', 'f', 0xB700FC), ('meleeLockOnSide', 'f', 0xB700F8), ('lockOnBlend', 'f', 0xB700F4),
    ('aimTurnDone', 'b', 0xB6EC44), ('aimTurnTime', 'i', 0xB6EC48), ('aimHeading', 'f', 0x8CC530),
    ('aimEnterTime', 'i', 0xB6EC4C),
]
AIM_INITIAL = {'aimGuard': 0, 'aimLockOnPoint': (0.0, 0.0, 0.0), 'meleeAimPitch': 0.0, 'meleeAimYaw': 0.0,
               'meleeLockOnSide': 0.0, 'lockOnBlend': 0.0, 'aimTurnDone': 0, 'aimTurnTime': 0,
               'aimHeading': -1001.0, 'aimEnterTime': 0}
AIM_INPUTS = [('multX', 'f'), ('multY', 'f'), ('aspect', 'f'), ('accelV', 'f')]
AIM_PED = [('weaponType', 'i'), ('meleeFire', 'b'), ('aimWithArm', 'b'), ('meleeWeapon', 'b'), ('hairCut', 'b'),
           ('fighting', 'b'), ('isDucking', 'b')]
AIM_OUTPUTS = [('rotationSet', 'b'), ('rotation', 'f'), ('headingSet', 'b'), ('heading', 'f'), ('pitchSet', 'b'),
               ('pitch', 'f')]

COVERED = [(0x521500, 0x522C74), (0x50D090, 0x50D15D), (0x50CEF0, 0x50CF99), (0x50AD40, 0x50AD8E)]


class AimOracle(follow.Oracle):
    mode = MODE_AIMWEAPON
    state_spec = AIM_STATE

    def __init__(self, executable):
        super().__init__(executable)
        handlers = {
            0x743C60: lambda uc: self.ret(uc, self.info, 0),
            0x73B1C0: lambda uc: self.ret(uc, int(self.aim['meleeWeapon']), 0),
            0x600F30: lambda uc: self.ret(uc, self.fighting, 0),
            0x5A7970: lambda uc: self.ret(uc, int(self.aim['hairCut']), 4),
            0x532B20: lambda uc: self.record(uc, 'rpHAnim', 0),
            0x446F90: lambda uc: self.record(uc, 'updateRW', 0),
            0x43E0C0: self.set_heading,
            0x5E6580: lambda uc: self.ret(uc, 1, 0),  # CPed::GetWeaponSkill
        }
        for address, handler in handlers.items():
            if address not in self.stubs:
                self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=address, end=address)
            self.stubs[address] = handler

    def weapon_radius(self, case):
        """CPlayerPed::GetWeaponRadiusOnScreen (0x609CD0) on a synthetic player and weapon info."""
        self.top = follow.HEAP
        ped = self.alloc(0x800)
        self.info = self.alloc(0x80)
        self.write(self.info, '<I', case['fire'])
        self.write(self.info + 8, '<f', case['range'])
        self.write(self.info + 0x38, '<f', case['accuracy'])
        self.write(ped + 0x718, '<b', 2)
        self.write(ped + 0x5A0 + 2 * 0x1C, '<I', case['type'])
        self.write(ped + 0x46C, '<I', case['ducking'] << 26)
        data = self.alloc(0x100)
        self.write(data + 0x2C, '<f', case['recoil'])
        self.write(ped + 0x480, '<I', data)
        # A thunk calls it and stores st(0): call 0x609CD0; fstp dword [result]; ret.
        thunk, result = follow.RETURN + 0x800, follow.RETURN + 0x900
        code = (bytes([0xE8]) + struct.pack('<i', 0x609CD0 - (thunk + 5)) + bytes([0xD9, 0x1D])
                + struct.pack('<I', result) + bytes([0xC3]))
        self.uc.mem_write(thunk, code)
        self.run(thunk, follow.RETURN, ecx=ped)
        return self.read(result, '<f')[0]

    def set_heading(self, uc):
        self.heading = self.arg(uc, 0, '<f')
        self.ret(uc, 0, 4)

    def prepare(self, ped):
        uc, aim = self, self.aim
        self.heading = None
        self.info = self.alloc(0x80)
        uc.write(self.info, '<I', 0 if aim['meleeFire'] else aim['fireType'])
        uc.write(self.info + 0x18, '<I', aim['flags'])
        if self.use_gun:
            uc.write(self.use_gun + 0x30, '<I', self.info)
        self.fighting = self.alloc(0x40) if aim['fighting'] else 0
        slot = aim['slot']
        uc.write(ped + 0x718, '<b', slot)
        uc.write(ped + 0x5A0 + slot * 0x1C, '<I', aim['weaponType'])
        uc.write(ped + 0x71C, '<I', 0)       # m_pTargetedObject
        uc.write(ped + 0x534, '<I', aim['moveState'])
        self.player_data = self.alloc(0x100)
        uc.write(self.player_data + 4, '<I', self.alloc(0x40))
        uc.write(self.player_data + 0x54, '<I', NAN_SENTINEL)
        uc.write(ped + 0x480, '<I', self.player_data)
        uc.write(0xB6F980, '<I', ped)        # TheCamera's target entity: the pitch goes to its player data
        uc.write(0xA44498, '<f', 0.0)        # CTheScripts::fCameraHeadingStepWhenPlayerIsAttached
        uc.write(0xB6EC14, '<f', self.inputs['multX'])
        uc.write(0xB6EC10, '<f', self.inputs['multY'])
        uc.write(0xC3EFA4, '<f', self.inputs['aspect'])
        uc.write(0xB6EC18, '<f', self.inputs['accelV'])
        self.ped_address = ped

    def aim_frame(self, inputs, ped_in, aim, pad, world, hooks, state):
        self.aim = aim
        aim['isDucking'] = ped_in['duckBit']
        result = self.frame(inputs, ped_in, pad, world, hooks, state)
        if result is None:
            return None
        after, outputs = result
        rotation, = self.read(self.ped_address + 0x558, '<f')
        pitch_bits, = self.read(self.player_data + 0x54, '<I')
        outputs.update({
            'rotationSet': outputs['aimSet'], 'rotation': rotation if outputs['aimSet'] else 0.0,
            'headingSet': self.heading is not None, 'heading': self.heading if self.heading is not None else 0.0,
            'pitchSet': pitch_bits != NAN_SENTINEL,
            'pitch': struct.unpack('<f', struct.pack('<I', pitch_bits))[0] if pitch_bits != NAN_SENTINEL else 0.0,
        })
        if outputs['headingSet'] != ('updateRW' in self.events):
            raise RuntimeError('SetHeading without UpdateRW')
        if outputs['lookAt'] or outputs['idle'] or outputs['hook']:
            raise RuntimeError('follow-ped only calls in the aim camera')
        return after, outputs


def format_aim_state(s):
    return ' '.join(fmt('i' if kind in ('b', 'g') else kind, s[name]) for name, kind, _ in AIM_STATE)


def format_aim(inputs, ped_in, aim, pad, world, before, after, outputs):
    text = ['aim']
    text += [fmt(kind, inputs[name]) for name, kind in follow.INPUTS + AIM_INPUTS]
    text += [fmt(kind, ped_in[name]) for name, kind in follow.PED]
    text += [fmt(kind, aim[name]) for name, kind in AIM_PED]
    text += [str(pad['mode']), str(pad['disable'])] + [str(v) for v in pad['new']]
    text += [str(int(world['hit'])), fmt('f', world['distance'])]
    text += [format_aim_state(before), '=', format_aim_state(after)]
    text += [fmt(kind, outputs[name]) for name, kind in follow.OUTPUTS + AIM_OUTPUTS]
    return ' '.join(text) + '\n'


WEAPONS = [  # (type, fire type, flags, IsTypeMelee)
    (0, 0, 0x0, True), (4, 0, 0x0, True), (8, 0, 0x0, True), (22, 1, 0x3, False), (24, 1, 0x3, False),
    (25, 1, 0x1, False), (28, 1, 0x3, False), (29, 1, 0x1, False), (30, 1, 0x1, False), (31, 1, 0x1, False),
    (33, 1, 0x5, False), (41, 3, 0x1, False), (42, 3, 0x1, False), (18, 1, 0x0, False),
]


def random_aim(rng, ped_in):
    weapon_type, fire_type, flags, melee = rng.choice(WEAPONS)
    flags |= rng.choice([0, 0, 0, 0x2]) if rng.random() < 0.2 else 0
    melee_fire = fire_type == 0 if rng.random() < 0.9 else rng.random() < 0.5
    return {'weaponType': weapon_type, 'fireType': fire_type or 1, 'flags': flags, 'meleeFire': int(melee_fire),
            'aimWithArm': int(bool(flags & 2)), 'meleeWeapon': int(melee if rng.random() < 0.9 else not melee),
            'hairCut': int(rng.random() < 0.2), 'fighting': int(rng.random() < 0.15), 'slot': rng.randrange(13),
            'moveState': rng.randrange(8)}


def random_aim_inputs(rng):
    inputs = follow.random_inputs(rng)
    inputs.update({'multX': f32(rng.choice([0.53, 0.53, 0.5, rng.uniform(0.3, 0.7)])),
                   'multY': f32(rng.choice([0.4, 0.4, 0.5, rng.uniform(0.2, 0.6)])),
                   'aspect': f32(rng.choice([4 / 3, 4 / 3, 16 / 9, 1.6])),
                   'accelV': f32(rng.choice([0.0015, 0.0015, rng.uniform(0.0005, 0.004)]))})
    return inputs


def random_aim_state(rng, ped_in):
    s = follow.with_target_state(rng, follow.random_state(rng), ped_in)
    s.update(AIM_INITIAL)
    s.update({
        'fov': f32(rng.choice([70.0, 70.0, 50.0, 35.0, rng.uniform(30, 90)])),
        'aimGuard': rng.choice([0, 7, 7, 1, 3, 5]) | rng.choice([0, 0x10, 0x100]),
        'aimLockOnPoint': tuple(f32(c) for c in s['history0']),
        'meleeAimPitch': f32(rng.choice([3.0, rng.uniform(0, 5)])),
        'meleeAimYaw': f32(rng.choice([20.0, rng.uniform(0, 70)])),
        'meleeLockOnSide': f32(rng.uniform(-100, 100)), 'lockOnBlend': f32(rng.choice([0.0, rng.uniform(0, 1)])),
        'aimTurnDone': int(rng.random() < 0.7), 'aimTurnTime': rng.choice([0, 60000, rng.randrange(0, 6000)]),
        'aimHeading': f32(rng.choice([-1001.0, rng.uniform(-4, 4)])), 'aimEnterTime': rng.randrange(0, 1 << 20),
        'colVarsIndex': rng.choice([0, 0, 1, 3, 4, 5]),
    })
    return s


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--seed', type=int, default=20261110)
    parser.add_argument('--random', type=int, default=4000)
    parser.add_argument('--sequences', type=int, default=30)
    parser.add_argument('--frames', type=int, default=120)
    parser.add_argument('--coverage', action='store_true', help='report conditional edges never taken')
    args = parser.parse_args()
    oracle = AimOracle(args.exe)
    if args.coverage:
        follow.COVERED[:] = COVERED
        coverage = Coverage(Image(args.exe), oracle.uc)
    else:
        coverage = None
    rng = random.Random(args.seed)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    lines = skipped = 0
    with args.fixture.open('w', newline='\n') as out:
        out.write(f'# aim camera oracle: exe sha256 {follow.EXE_HASH}, unicorn {UNICORN_VERSION}, seed {args.seed}\n')
        for _ in range(args.random):
            inputs, ped_in, pad = random_aim_inputs(rng), follow.random_ped(rng), follow.random_pad(rng)
            ped_in['inVehicleBit'] = 0
            ped_in['vehicleKind'] = 0
            ped_in['climbing'] = False
            follow.derive_ped(ped_in)
            aim = random_aim(rng, ped_in)
            world = follow.random_world(rng)
            hooks = {'climbOffset': (0.0, 0.0, 0.0), 'addLr': 0.0, 'addUd': 0.0}
            before = random_aim_state(rng, ped_in)
            result = oracle.aim_frame(inputs, ped_in, aim, pad, world, hooks, before)
            if result is None:
                skipped += 1
                continue
            after, outputs = result
            out.write(format_aim(inputs, ped_in, aim, pad, world, before, after, outputs))
            lines += 1
        for _ in range(500):
            case = {'type': rng.choice([22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 33, 34, 0, 4]),
                    'fire': rng.choice([1, 1, 1, 0]),
                    'range': f32(rng.choice([10.0, 15.0, 30.0, 35.0, 40.0, 45.0, 90.0, rng.uniform(1, 100)])),
                    'accuracy': f32(rng.choice([0.5, 1.0, 0.8, 1.2, rng.uniform(0.1, 3)])),
                    'recoil': f32(rng.choice([0.0, 0.0, rng.uniform(0, 3)])), 'ducking': int(rng.random() < 0.3)}
            radius = oracle.weapon_radius(case)
            out.write(f"radius {case['type']} {case['fire']} {fmt('f', case['range'])} {fmt('f', case['accuracy'])} "
                      f"{fmt('f', case['recoil'])} {case['ducking']} {fmt('f', radius)}\n")
        for _ in range(args.sequences):
            # The player aims with one weapon: the camera switches in (reset) and the mouse or
            # stick moves it while the player walks.
            state = dict(INITIAL_STATE)
            state.update(AIM_INITIAL)
            state['resetStatics'] = 1
            heading = rng.uniform(-math.pi, math.pi)
            position = [f32(rng.uniform(-2000, 2000)), f32(rng.uniform(-2000, 2000)), f32(rng.uniform(0, 100))]
            use_mouse = rng.random() < 0.75
            weapon_type, fire_type, flags, melee = rng.choice(WEAPONS)
            aim = {'weaponType': weapon_type, 'fireType': fire_type or 1, 'flags': flags,
                   'meleeFire': int(fire_type == 0), 'aimWithArm': int(bool(flags & 2)), 'meleeWeapon': int(melee),
                   'hairCut': 0, 'fighting': 0, 'slot': 1, 'moveState': 1}
            time_ms = rng.randrange(0, 1 << 20)
            camera_forward = (0.0, 1.0, 0.0)
            intent = None
            for frame in range(args.frames):
                if frame % 20 == 0:
                    intent = {'speed': rng.choice([0.0, 0.0, 0.04]), 'mouseX': rng.choice([0.0, rng.uniform(-15, 15)]),
                              'mouseY': rng.choice([0.0, 0.0, rng.uniform(-8, 8)]),
                              'stickX': rng.choice([0, 0, 128, -128, 60]), 'stickY': rng.choice([0, 0, 128, -40]),
                              'hit': rng.random() < 0.25, 'hitDistance': rng.uniform(0.2, 0.95),
                              'duck': rng.random() < 0.2}
                time_step = f32(rng.choice([1.0, 1.0, 1.6666666, rng.uniform(0.5, 1.7)]))
                time_ms += int(time_step * 20)
                speed = intent['speed']
                move = (f32(-math.sin(heading) * speed), f32(math.cos(heading) * speed), 0.0)
                position = [f32(position[0] + move[0] * time_step), f32(position[1] + move[1] * time_step), position[2]]
                inputs = {'timeStep': time_step, 'timeMs': time_ms, 'useMouse': use_mouse,
                          'mouseX': f32(intent['mouseX'] * rng.uniform(0.5, 1.5)),
                          'mouseY': f32(intent['mouseY'] * rng.uniform(0.5, 1.5)), 'accel': f32(0.0025),
                          'area': 0, 'interior': False, 'garage': False, 'transition': False,
                          'justSwitched': False, 'fading': False, 'fadeOut': False, 'fadeValue': 0,
                          'cameraForward': camera_forward, 'scriptControls': False, 'coop': False,
                          'scriptOverride': False, 'overrideKind': 0, 'multX': f32(0.53), 'multY': f32(0.4),
                          'aspect': f32(4 / 3), 'accelV': f32(0.0015)}
                ped_in = {'position': tuple(position), 'forward': follow.flat_forward(heading), 'moveSpeed': move,
                          'groundNormal': (0.0, 0.0, 1.0), 'currentRotation': f32(heading), 'isStanding': True,
                          'swimming': False, 'swimState': 0, 'jetPack': False, 'parachute': False, 'climbing': False,
                          'enterCar': False, 'otherTaskType': 0x3E8, 'gunKind': 2, 'gunState': 2,
                          'duckTask': intent['duck'], 'duckBit': int(intent['duck']), 'duckTaskByte': 0,
                          'hasStandingOn': False, 'standingType': 1, 'standingSubtype': 0,
                          'standingAttachedTrain': None, 'standingOnSpeed': (0.0, 0.0, 0.0), 'attachedBit': 0,
                          'inVehicleBit': 0, 'vehicleKind': 0}
                follow.derive_ped(ped_in)
                values = [0] * 24
                if not use_mouse:
                    values[2], values[3] = intent['stickX'], intent['stickY']
                pad = {'mode': 0, 'disable': 0, 'new': values}
                world = {'hit': intent['hit'], 'distance': f32(intent['hitDistance'])}
                hooks = {'climbOffset': (0.0, 0.0, 0.0), 'addLr': 0.0, 'addUd': 0.0}
                result = oracle.aim_frame(inputs, ped_in, aim, pad, world, hooks, state)
                if result is None:
                    skipped += 1
                    break
                after, outputs = result
                out.write(format_aim(inputs, ped_in, aim, pad, world, state, after, outputs))
                lines += 1
                state = after
                camera_forward = after['front']
                if outputs['rotationSet']:
                    heading = outputs['rotation']
    print(f'aim camera oracle: {lines} frames -> {args.fixture} '
          f'({skipped} skipped: source equals target, undefined in the original)')
    if coverage:
        coverage.report()


if __name__ == '__main__':
    main()
