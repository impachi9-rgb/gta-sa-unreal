"""Run the 1.0 US camera transition in Unicorn and write a fixture for
tests/camera_transition_comparison.cpp.

Original code that runs: CCamera::StartTransition (0x515200) with CCam::Init (0x50E490), the
transition part of CCamera::Process as an address range (0x52B8A8..0x52C5EA: the camera's turn
check, the end of the transition, the two-phase blend, CCamera::StoreValuesDuringInterPol,
CCam::KeepTrackOfTheSpeed, the line of sight clamp), the end of CCam::Process
(0x527D0D..0x527DB4: the true angles and KeepTrackOfTheSpeed) and CCam::Init on its own.
A whole CCamera::Process call is not isolated: CamControl, the fades, the shake, the camera
matrix and RenderWare around the range belong to other systems. Inside the range CCam::Process
is a Python stub that writes the case's camera view; CCullZones::CamStairsForPlayer,
CWorld::ProcessLineOfSight, RwCameraSetNearClipPlane, the entity reference calls,
FindPlayerVehicle and CIdleCam::Reset are stubs that return the case's inputs and record
their arguments. Only generated data is written; no executable bytes are stored.
Needs unicorn and capstone.

Usage: python tools/prepare_camera_transition_oracle.py <gta_sa.exe> <fixture.txt> [--seed N] [--coverage]
"""
import argparse
import math
from pathlib import Path
import random
import struct

from exe_disasm import Image
import prepare_follow_camera_oracle as follow
from prepare_follow_camera_oracle import CAM, CAMERA, EXE_HASH, RETURN, STACK, TIME_MS, bits, f32
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import (UC_X86_REG_EBP, UC_X86_REG_EBX, UC_X86_REG_ECX, UC_X86_REG_EDX, UC_X86_REG_EIP,
                               UC_X86_REG_ESI, UC_X86_REG_ESP, UC_X86_REG_FPCW, UC_X86_REG_FPTAG,
                               UC_X86_REG_MXCSR)

START_TRANSITION, CAM_INIT = 0x515200, 0x50E490
BLEND_START, BLEND_END = 0x52B8A8, 0x52C5EA
TRACK_START, TRACK_END = 0x527D0D, 0x527DB4
FRAME = STACK - 0x400            # ESP of CCamera::Process's body in the blend range
SENTINEL = 0x7FC00123            # a NaN nothing computes

# (name, kind, address): b byte, u uint32, f float, v vector, g the six guard bits.
STATE = [
    ('transitionState', 'b', CAMERA + 0x58), ('transitionJustStarted', 'b', CAMERA + 0x57),
    ('doingSpecialInterPolation', 'b', CAMERA + 0x4F), ('waitForInterpolToFinish', 'b', CAMERA + 0x3A),
    ('itsOkToLookJustAtThePlayer', 'b', CAMERA + 0x3B), ('useTransitionBeta', 'b', CAMERA + 0x37),
    ('timeTransitionStart', 'u', CAMERA + 0x78), ('transitionDuration', 'u', CAMERA + 0x7C),
    ('transitionDurationTargetCoors', 'u', CAMERA + 0x80),
    ('stopMoving', 'f', CAMERA + 0xC10), ('catchUp', 'f', CAMERA + 0xC14),
    ('stopMovingTarget', 'f', CAMERA + 0xC18), ('catchUpTarget', 'f', CAMERA + 0xC1C),
    ('startingSource', 'v', CAMERA + 0x890), ('startingTarget', 'v', CAMERA + 0x89C),
    ('startingUp', 'v', CAMERA + 0x8A8), ('startingAlpha', 'f', CAMERA + 0x11C),
    ('startingBeta', 'f', CAMERA + 0x118), ('startingFov', 'f', CAMERA + 0x170),
    ('sourceSpeedAtStart', 'v', CAMERA + 0x8B4), ('targetSpeedAtStart', 'v', CAMERA + 0x8C0),
    ('upSpeedAtStart', 'v', CAMERA + 0x8CC), ('alphaSpeedAtStart', 'f', CAMERA + 0xF8),
    ('betaSpeedAtStart', 'f', CAMERA + 0x108), ('fovSpeedAtStart', 'f', CAMERA + 0x114),
    ('sourceWhen', 'v', CAMERA + 0x8D8), ('targetWhen', 'v', CAMERA + 0x8E4), ('upWhen', 'v', CAMERA + 0x8F0),
    ('fovWhen', 'f', CAMERA + 0x110),
    ('sourceDuring', 'v', CAMERA + 0x914), ('targetDuring', 'v', CAMERA + 0x920), ('upDuring', 'v', CAMERA + 0x92C),
    ('alphaDuring', 'f', CAMERA + 0x100), ('betaDuring', 'f', CAMERA + 0x104), ('fovDuring', 'f', CAMERA + 0xEC),
    ('trueBeta', 'f', CAM + 0xA0), ('trueAlpha', 'f', CAM + 0xA4),
    ('sourceSpeedOverOneFrame', 'v', CAM + 0x124), ('targetSpeedOverOneFrame', 'v', CAM + 0x130),
    ('upOverOneFrame', 'v', CAM + 0x13C), ('alphaSpeedOverOneFrame', 'f', CAM + 0x40),
    ('betaSpeedOverOneFrame', 'f', CAM + 0x44), ('fovSpeedOverOneFrame', 'f', CAM + 0x74),
    ('speedGuard', 'g', 0xB6FF8C), ('previousSource', 'v', 0xB6FF80), ('previousTarget', 'v', 0xB6FF74),
    ('previousUp', 'v', 0xB6FF68), ('previousBeta', 'f', 0xB6FF64), ('previousAlpha', 'f', 0xB6FF60),
    ('previousFov', 'f', 0xB6FF5C),
]

# The CCam fields CCam::Init is compared on (FollowCameraState's), with one field it must keep.
INIT = [
    ('resetStatics', 'b', CAM + 0xA), ('rotating', 'b', CAM + 0xB), ('collisionChecksOn', 'b', CAM + 0x3),
    ('checkFrame', 'u', CAM + 0x14), ('checkEvery', 'u', CAM + 0x18), ('frameNumWereAt', 'u', CAM + 0x1C),
    ('directionWasLooking', 'u', CAM + 0x28), ('alpha', 'f', CAM + 0xAC), ('alphaSpeed', 'f', CAM + 0xB0),
    ('fov', 'f', CAM + 0xB4), ('beta', 'f', CAM + 0xBC), ('betaSpeed', 'f', CAM + 0xC0),
    ('distance', 'f', CAM + 0xC4), ('fudge', 'v', CAM + 0x148), ('front', 'v', CAM + 0x190),
    ('source', 'v', CAM + 0x19C), ('up', 'v', CAM + 0x1B4), ('history0', 'v', CAM + 0x1D8),
    ('history1', 'v', CAM + 0x1E4), ('history2', 'v', CAM + 0x1F0), ('historyTime0', 'u', CAM + 0x208),
    ('historyPoints', 'u', CAM + 0x218), ('cameraDirection', 'u', 0x8CC384),
]

COVERED = [(START_TRANSITION, 0x515B60), (BLEND_START, BLEND_END), (0x509DF0, 0x50A08E), (0x509BE0, 0x509C45),
           (0x50C290, 0x50C35B), (TRACK_START, TRACK_END)]

FIRST_PERSON = (7, 8, 34, 39, 40, 41, 42, 43, 45, 46, 51, 52)
PI32 = struct.unpack('<f', struct.pack('<I', 0x40490FDB))[0]


def fmt(kind, value):
    if kind == 'f':
        return f'{bits(value):08x}'
    if kind == 'v':
        return ' '.join(f'{bits(c):08x}' for c in value)
    return str(int(value))


class Oracle(follow.Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        handlers = {
            0x526FC0: self.cam_process, 0x72DD30: lambda uc: self.ret(uc, int(self.case['camStairs']), 0),
            0x56BA00: self.line_of_sight, 0x516560: lambda uc: self.fail('ProcessShake'),
            0x571A00: lambda uc: self.ret(uc, 0, 4), 0x571B70: lambda uc: self.ret(uc, 0, 4),
            0x56E0D0: lambda uc: self.ret(uc, self.vehicle, 0), 0x50A160: lambda uc: self.ret(uc, 0, 4),
        }
        for address, handler in handlers.items():
            if address not in self.stubs:
                self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=address, end=address)
            self.stubs[address] = handler
        self.vehicle = 0

    # --- state ----------------------------------------------------------------------------
    def put(self, spec, values):
        for name, kind, address in spec:
            value = values[name]
            if kind == 'b':
                self.write(address, '<B', int(value))
            elif kind == 'u':
                self.write(address, '<I', int(value))
            elif kind == 'g':
                old, = self.read(address, '<I')
                self.write(address, '<I', (old & ~0x3F) | int(value))
            elif kind == 'f':
                self.write(address, '<f', value)
            else:
                self.write(address, '<3f', *value)

    def get(self, spec):
        values = {}
        for name, kind, address in spec:
            if kind == 'b':
                values[name] = self.read(address, '<B')[0]
            elif kind == 'u':
                values[name] = self.read(address, '<I')[0]
            elif kind == 'g':
                values[name] = self.read(address, '<I')[0] & 0x3F
            elif kind == 'f':
                values[name] = self.read(address, '<f')[0]
            else:
                values[name] = self.read(address, '<3f')
        return values

    def put_cam(self, cam):
        self.write(CAM + 0x19C, '<3f', *cam['source'])
        self.write(CAM + 0x148, '<3f', *cam['fudge'])
        self.write(CAM + 0x1B4, '<3f', *cam['up'])
        self.write(CAM + 0x190, '<3f', *cam['front'])
        self.write(CAM + 0xB4, '<f', cam['fov'])

    def entity(self, kind, position):
        """A CEntity of a type (2 vehicle, 3 ped) with a matrix at the position."""
        entity = self.alloc(0x800)
        matrix = self.alloc(0x48)
        self.write(matrix + 0x30, '<3f', *position)
        self.write(entity + 0x4, '<3f', *position)
        self.write(entity + 0x14, '<I', matrix)
        self.write(entity + 0x36, '<B', kind)
        return entity, matrix

    def start_run(self, address, until, esp, **registers):
        self.uc.reg_write(UC_X86_REG_ESP, esp)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        self.uc.reg_write(UC_X86_REG_FPTAG, 0xFFFF)
        self.uc.reg_write(UC_X86_REG_MXCSR, 0x1F80)
        for register, value in registers.items():
            self.uc.reg_write({'ecx': UC_X86_REG_ECX, 'esi': UC_X86_REG_ESI, 'ebx': UC_X86_REG_EBX,
                               'ebp': UC_X86_REG_EBP, 'edx': UC_X86_REG_EDX}[register], value)
        self.uc.emu_start(address, until, count=2_000_000)
        if self.uc.reg_read(UC_X86_REG_EIP) != until:
            raise RuntimeError(f'{address:x} did not reach {until:x}')

    # --- stubs ----------------------------------------------------------------------------
    def cam_process(self, uc):
        self.put_cam(self.case['cam'])
        self.ret(uc, 0, 0)

    def line_of_sight(self, uc):
        origin = self.read(self.arg(uc, 0), '<3f')
        target = self.read(self.arg(uc, 1), '<3f')
        if tuple(self.arg(uc, i) for i in range(4, 12)) != (1, 0, 0, 1, 0, 1, 1, 0):
            raise RuntimeError('unexpected line of sight flags')
        self.los = (origin, target)
        if self.case['losHit']:
            self.write(self.arg(uc, 2), '<3f', *self.case['losPoint'])
        self.ret(uc, int(self.case['losHit']), 0)

    # --- runs -----------------------------------------------------------------------------
    def start(self, case, state):
        """CCamera::StartTransition(newMode) on a camera in oldMode."""
        self.case, self.top = case, follow.HEAP
        self.put(STATE, state)
        self.put_cam(case['cam'])
        self.write(CAMERA + 0x59, '<B', 0)
        self.write(CAM + 0xC, '<h', case['oldMode'])
        self.write(CAM + 0xA, '<B', 0)                       # m_bResetStatics: CCam::Init sets it
        self.write(CAM + 0xBC, '<f', case['horizontalAngle'])
        self.write(CAM + 0xAC, '<I', SENTINEL)               # m_fVerticalAngle
        self.write(CAM + 0xC0, '<I', SENTINEL)               # m_fBetaSpeed
        self.write(CAM + 0x9C, '<I', SENTINEL)               # m_fTransitionBeta
        self.write(CAM + 0x21C, '<I', 0)                     # m_pCamTargetEntity
        target, _ = self.entity(3 if case['targetIsPed'] else 2, (0.0, 0.0, 0.0))
        self.write(target + 0x558, '<II', SENTINEL, SENTINEL)
        self.write(CAMERA + 0x958, '<I', target)
        self.write(CAMERA + 0x2B, '<B', int(case['lookingAtPlayer']))
        self.write(CAMERA + 0x28, '<B', int(case['garage']))
        self.write(CAMERA + 0x35, '<B', int(case['offTrain']))
        self.write(CAMERA + 0x27, '<B', int(case['onBike']))
        self.write(CAMERA + 0x1B, '<B', 0)
        self.write(CAMERA + 0x2C, '<B', 0)
        self.write(CAMERA + 0x50, '<B', int(case['scriptSet']))
        self.write(CAMERA + 0xC24, '<ffI', case['scriptStop'], case['scriptCatch'], case['scriptTime'])
        # FindPlayerVehicle's matrix or the player ped's (CWorld::Players[PlayerInFocus].m_pPed).
        holder, matrix = self.entity(2 if case['inVehicle'] else 3, (0.0, 0.0, 0.0))
        self.write(matrix + 0x10, '<3f', *case['playerForward'])
        other, other_matrix = self.entity(3, (0.0, 0.0, 0.0))
        self.write(other_matrix + 0x10, '<3f', 0.25, -0.5, 0.125)
        self.vehicle = holder if case['inVehicle'] else 0
        self.write(0xB7CD74, '<B', 0)
        self.write(0xB7CD98, '<I', other if case['inVehicle'] else holder)
        self.write(TIME_MS, '<I', case['timeMs'])
        self.uc.mem_write(STACK, struct.pack('<Ii', RETURN, case['newMode']))
        self.start_run(START_TRANSITION, RETURN, STACK, ecx=CAMERA)
        if self.read(CAM + 0xC, '<h')[0] != case['newMode']:
            raise RuntimeError('the mode was not switched')
        rotation = self.read(target + 0x558, '<II')
        if rotation[0] != rotation[1]:
            raise RuntimeError('current and aiming rotation differ')
        vertical, beta_speed, transition_beta = (self.read(CAM + offset, '<I')[0] for offset in (0xAC, 0xC0, 0x9C))
        as_float = lambda value: struct.unpack('<f', struct.pack('<I', value))[0]
        result = {
            'camInit': self.read(CAM + 0xA, '<B')[0], 'horizontalAngle': self.read(CAM + 0xBC, '<f')[0],
            'verticalSet': vertical != SENTINEL, 'vertical': as_float(vertical) if vertical != SENTINEL else 0.0,
            'betaSpeedCleared': beta_speed == 0,
            'transitionBetaSet': transition_beta != SENTINEL,
            'transitionBeta': as_float(transition_beta) if transition_beta != SENTINEL else 0.0,
            'camDirectlyInFront': self.read(CAMERA + 0x1B, '<B')[0],
            'pedRotationSet': rotation[0] != SENTINEL,
            'pedRotation': as_float(rotation[0]) if rotation[0] != SENTINEL else 0.0,
        }
        if beta_speed not in (0, SENTINEL):
            raise RuntimeError('unexpected beta speed')
        return self.get(STATE), result

    def process(self, case, state):
        """CCamera::Process 0x52B8A8..0x52C5EA with CCam::Process writing the case's camera."""
        self.case, self.top, self.near, self.los = case, follow.HEAP, None, None
        self.put(STATE, state)
        self.write(CAMERA + 0x59, '<B', 0)
        self.write(CAM + 0xC, '<h', case['mode'])
        self.write(CAM + 0x28, '<i', case['direction'])
        self.write(CAM + 0x190, '<3f', *case['frontBefore'])
        target, _ = self.entity(2 if case['targetIsVehicle'] else 3, case['targetPosition'])
        if case['noMatrix']:
            self.write(target + 0x14, '<I', 0)
        self.write(CAMERA + 0x958, '<I', target)
        self.write(CAMERA + 0x2A, '<B', int(case['justSwitched']))
        self.write(CAMERA + 0x2B, '<B', int(case['lookingAtPlayer']))
        self.write(CAMERA + 0x2C, '<B', int(case['lookingAtVector']))
        self.write(CAMERA + 0x26, '<B', int(case['garage']))
        self.write(CAMERA + 0x2D, '<B', 0)                   # m_bMoveCamToAvoidGeom
        self.write(CAMERA + 0x31, '<B', 0)                   # m_bUseNearClipScript
        self.write(CAMERA + 0xC94, '<2f', -2.0, -1.0)        # the shake has ended
        self.write(0xC1703C, '<I', 0x7600)
        self.write(TIME_MS, '<I', case['timeMs'])
        self.uc.mem_write(FRAME - 0x100, struct.pack('<I', SENTINEL) * 0x80)
        self.start_run(BLEND_START, BLEND_END, FRAME - 8, esi=CAMERA, ebx=0, ebp=0, edx=0)
        if self.uc.reg_read(UC_X86_REG_ESP) != FRAME:
            raise RuntimeError('unbalanced stack in the blend range')
        out = {
            'source': self.read(FRAME + 0x30, '<3f'), 'up': self.read(FRAME + 0x24, '<3f'),
            'front': self.read(FRAME + 0x3C, '<3f'), 'fov': self.read(FRAME + 0x58, '<f')[0],
            'justSwitched': self.read(CAMERA + 0x2A, '<B')[0],
            'losCalled': self.los is not None,
            'losOrigin': self.los[0] if self.los else (0.0, 0.0, 0.0),
            'losTarget': self.los[1] if self.los else (0.0, 0.0, 0.0),
            'nearClipSet': self.near is not None, 'nearClip': self.near if self.near is not None else 0.0,
        }
        return self.get(STATE), out

    def track(self, cam, just_switched, state):
        """The end of CCam::Process: true angles and KeepTrackOfTheSpeed."""
        self.top = follow.HEAP
        self.put(STATE, state)
        self.put_cam(cam)
        self.write(CAMERA + 0x59, '<B', 0)
        self.write(CAM + 0xC, '<h', 4)
        self.write(CAMERA + 0x2A, '<B', int(just_switched))
        self.start_run(TRACK_START, TRACK_END, FRAME, esi=CAM)
        return self.get(STATE)

    def init(self, before):
        self.put(INIT, before)
        self.uc.mem_write(STACK, struct.pack('<I', RETURN))
        self.start_run(CAM_INIT, RETURN, STACK, ecx=CAM)
        return self.get(INIT)


# --- formatting -----------------------------------------------------------------------------
def format_values(spec, values):
    return ' '.join(fmt(kind, values[name]) for name, kind, *_ in spec)


CAM_SPEC = [('source', 'v'), ('fudge', 'v'), ('up', 'v'), ('front', 'v'), ('fov', 'f')]
START_SPEC = [('newMode', 'i'), ('oldMode', 'i'), ('timeMs', 'i'), ('horizontalAngle', 'f'), ('targetIsPed', 'b'),
              ('lookingAtPlayer', 'b'), ('garage', 'b'), ('offTrain', 'b'), ('onBike', 'b'), ('playerForward', 'v'),
              ('scriptSet', 'b'), ('scriptStop', 'f'), ('scriptCatch', 'f'), ('scriptTime', 'i')]
START_RESULT = [('camInit', 'b'), ('horizontalAngle', 'f'), ('verticalSet', 'b'), ('vertical', 'f'),
                ('betaSpeedCleared', 'b'), ('transitionBetaSet', 'b'), ('transitionBeta', 'f'),
                ('camDirectlyInFront', 'b'), ('pedRotationSet', 'b'), ('pedRotation', 'f')]
PROCESS_SPEC = [('timeMs', 'i'), ('mode', 'i'), ('frontBefore', 'v'), ('justSwitched', 'b'), ('direction', 'i'),
                ('targetIsVehicle', 'b'), ('targetPosition', 'v'), ('lookingAtPlayer', 'b'), ('lookingAtVector', 'b'),
                ('camStairs', 'b'), ('garage', 'b'), ('losHit', 'b'), ('losPoint', 'v')]
PROCESS_OUT = [('source', 'v'), ('front', 'v'), ('up', 'v'), ('fov', 'f'), ('justSwitched', 'b'), ('losCalled', 'b'),
               ('losOrigin', 'v'), ('losTarget', 'v'), ('nearClipSet', 'b'), ('nearClip', 'f')]


def start_line(case, before, after, result):
    return ' '.join(['start', format_values(START_SPEC, case), format_values(CAM_SPEC, case['cam']),
                     format_values(STATE, before), '=', format_values(STATE, after),
                     format_values(START_RESULT, result)]) + '\n'


def process_line(case, before, after, out):
    return ' '.join(['process', format_values(PROCESS_SPEC, case), format_values(CAM_SPEC, case['cam']),
                     format_values(STATE, before), '=', format_values(STATE, after),
                     format_values(PROCESS_OUT, out)]) + '\n'


def track_line(cam, just_switched, before, after):
    return ' '.join(['track', str(int(just_switched)), format_values(CAM_SPEC, cam), format_values(STATE, before),
                     '=', format_values(STATE, after)]) + '\n'


# --- case generation --------------------------------------------------------------------------
def unit(rng):
    while True:
        v = [rng.uniform(-1, 1) for _ in range(3)]
        n = math.sqrt(sum(c * c for c in v))
        if n > 0.1:
            return tuple(f32(c / n) for c in v)


def near(rng, centre, radius):
    return tuple(f32(centre[i] + rng.uniform(-radius, radius)) for i in range(3))


def small(rng, size):
    return tuple(f32(rng.choice([0.0, rng.uniform(-size, size)])) for _ in range(3))


def angle(rng):
    return f32(rng.uniform(-math.pi, 2 * math.pi))


SHAPES = [(0.25, 0.75), (0.1, 0.9), (0.0, 1.0), (0.05, 0.95), (0.02, 0.98), (0.2, 0.8)]
DURATIONS = [1350, 350, 400, 750, 800, 1000, 1800, 1, 600]


def random_cam(rng, centre):
    front = rng.choice([unit(rng), unit(rng), unit(rng), (0.0, 0.0, -1.0), (0.0, 0.0, 1.0),
                        (0.0, f32(rng.uniform(-1, 1)), 0.5), (f32(rng.uniform(-1, 1)), 0.0, 0.5)])
    return {'source': near(rng, centre, 6.0), 'fudge': near(rng, centre, 1.0), 'up': unit(rng), 'front': front,
            'fov': f32(rng.choice([70.0, 70.0, rng.uniform(30, 100)]))}


def random_state(rng, centre):
    stop, catch = rng.choice(SHAPES + [(rng.uniform(0, 0.6), rng.uniform(0, 1)), (0.3, 0.0)])
    stop_t, catch_t = rng.choice([(0.0, 1.0), (0.0, 1.0), (stop, catch), (rng.uniform(0, 0.6), rng.uniform(0, 1)),
                                  (0.4, 0.0)])
    # Times above 2^31 take the unsigned-to-float correction of 0x52BAA3.
    duration = rng.choice(DURATIONS + DURATIONS + [rng.randrange(1, 5000), rng.randrange(1, 5000),
                                                   rng.randrange(1 << 31, 1 << 32)])
    start = rng.choice([rng.randrange(0, 1 << 24), rng.randrange(0, 1 << 31), 0xFFFFFF00, 0x7FFFFF80])
    return {
        'transitionState': int(rng.random() < 0.85), 'transitionJustStarted': rng.randrange(2),
        'doingSpecialInterPolation': int(rng.random() < 0.3), 'waitForInterpolToFinish': int(rng.random() < 0.2),
        'itsOkToLookJustAtThePlayer': rng.randrange(2), 'useTransitionBeta': rng.randrange(2),
        'timeTransitionStart': start, 'transitionDuration': duration,
        'transitionDurationTargetCoors': rng.choice([350, 600, duration, rng.randrange(1, 5000),
                                                     rng.randrange(1 << 31, 1 << 32)]),
        'stopMoving': f32(stop), 'catchUp': f32(catch), 'stopMovingTarget': f32(stop_t), 'catchUpTarget': f32(catch_t),
        'startingSource': near(rng, centre, 6.0), 'startingTarget': near(rng, centre, 1.0),
        'startingUp': rng.choice([(0.0, 0.0, 1.0), unit(rng)]), 'startingAlpha': angle(rng),
        'startingBeta': angle(rng), 'startingFov': f32(rng.choice([70.0, rng.uniform(30, 100)])),
        'sourceSpeedAtStart': small(rng, 0.4), 'targetSpeedAtStart': small(rng, 0.3),
        'upSpeedAtStart': small(rng, 0.05), 'alphaSpeedAtStart': f32(rng.uniform(-0.1, 0.1)),
        'betaSpeedAtStart': f32(rng.uniform(-0.1, 0.1)), 'fovSpeedAtStart': f32(rng.choice([0.0, rng.uniform(-2, 2)])),
        'sourceWhen': near(rng, centre, 6.0), 'targetWhen': near(rng, centre, 1.0),
        'upWhen': rng.choice([(0.0, 0.0, 1.0), unit(rng)]), 'fovWhen': f32(rng.choice([70.0, rng.uniform(30, 100)])),
        'sourceDuring': near(rng, centre, 6.0), 'targetDuring': near(rng, centre, 1.0), 'upDuring': unit(rng),
        'alphaDuring': angle(rng), 'betaDuring': angle(rng), 'fovDuring': f32(rng.uniform(30, 100)),
        'trueBeta': angle(rng), 'trueAlpha': angle(rng),
        'sourceSpeedOverOneFrame': small(rng, 0.4), 'targetSpeedOverOneFrame': small(rng, 0.3),
        'upOverOneFrame': small(rng, 0.05), 'alphaSpeedOverOneFrame': f32(rng.uniform(-0.1, 0.1)),
        'betaSpeedOverOneFrame': f32(rng.uniform(-0.1, 0.1)), 'fovSpeedOverOneFrame': f32(rng.uniform(-2, 2)),
        'speedGuard': rng.choice([0x3F, 0x3F, 0x3F, 0, rng.randrange(0x40)]),
        'previousSource': near(rng, centre, 6.0), 'previousTarget': near(rng, centre, 1.0), 'previousUp': unit(rng),
        'previousBeta': f32(rng.uniform(-20, 20)), 'previousAlpha': f32(rng.uniform(-20, 20)),
        'previousFov': f32(rng.uniform(30, 100)),
    }


def random_start(rng, old, new, centre):
    return {
        'newMode': new, 'oldMode': old, 'timeMs': rng.randrange(0, 1 << 32), 'horizontalAngle': angle(rng),
        'targetIsPed': rng.random() < 0.7, 'lookingAtPlayer': rng.random() < 0.7, 'garage': rng.random() < 0.25,
        'offTrain': rng.random() < 0.25, 'onBike': rng.random() < 0.3, 'inVehicle': rng.random() < 0.5,
        'playerForward': unit(rng), 'scriptSet': rng.random() < 0.5, 'scriptStop': f32(rng.uniform(0, 0.5)),
        'scriptCatch': f32(rng.uniform(0.2, 1)), 'scriptTime': rng.randrange(0, 6000), 'cam': random_cam(rng, centre),
    }


def random_process(rng, state, centre):
    duration, start = state['transitionDuration'], state['timeTransitionStart']
    elapsed = rng.choice([0, 1, rng.randrange(0, duration + 1), rng.randrange(0, duration + 1), duration,
                          duration + 1, int(duration * state['stopMoving']), rng.randrange(0, 2 * duration + 2)])
    target_position = near(rng, centre, 1.0)
    return {
        'timeMs': (start + elapsed) & 0xFFFFFFFF, 'mode': rng.choice([4, 4, 53, 18, 18, 1, 37, 15]),
        'frontBefore': rng.choice([unit(rng), (0.0, 0.0, -1.0), (0.0, f32(rng.uniform(-1, 1)), 0.5)]), 'justSwitched': rng.random() < 0.15,
        'direction': rng.choice([3, 3, 3, 0, 1, 2]), 'targetIsVehicle': rng.random() < 0.3,
        'targetPosition': target_position, 'noMatrix': rng.random() < 0.1,
        'lookingAtPlayer': rng.random() < 0.75, 'lookingAtVector': rng.random() < 0.1,
        'camStairs': rng.random() < 0.1, 'garage': rng.random() < 0.1, 'losHit': rng.random() < 0.3,
        'losPoint': near(rng, centre, 3.0), 'cam': random_cam(rng, centre),
    }


def centre_of(rng):
    return (f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-50, 300)))


def sequence(oracle, rng, out, old, new, frames):
    """A camera that follows a walking player, switches mode and flies to the new view."""
    centre = list(centre_of(rng))
    heading = rng.uniform(-math.pi, math.pi)
    beta = rng.uniform(-math.pi, math.pi)
    time_ms = rng.randrange(1000, 1 << 22)
    state = {name: ((0.0, 0.0, 0.0) if kind == 'v' else 0) for name, kind, _ in STATE}
    lines = 0

    def view(mode):
        distance, height = {4: (3.5, 0.6), 53: (1.6, 0.5), 18: (7.0, 1.2)}.get(mode, (4.0, 0.8))
        fudge = (centre[0], centre[1], f32(centre[2] + height))
        if mode == 53:  # over the shoulder
            fudge = (f32(fudge[0] + 0.5 * math.cos(beta + 1.2)), f32(fudge[1] + 0.5 * math.sin(beta + 1.2)), fudge[2])
        source = (f32(fudge[0] + distance * math.cos(beta)), f32(fudge[1] + distance * math.sin(beta)),
                  f32(fudge[2] + 0.4))
        front = [fudge[i] - source[i] for i in range(3)]
        length = math.sqrt(sum(c * c for c in front))
        return {'source': source, 'fudge': fudge, 'up': (0.0, 0.0, 1.0),
                'front': tuple(f32(c / length) for c in front), 'fov': f32(70.0 if mode != 53 else 70.0 - rng.choice([0, 0, 5]))}

    def step():
        nonlocal heading, beta, time_ms
        speed = rng.choice([0.0, 0.05, 0.1, 0.15])
        heading += rng.uniform(-0.05, 0.05)
        centre[0] = f32(centre[0] - math.sin(heading) * speed)
        centre[1] = f32(centre[1] + math.cos(heading) * speed)
        beta += rng.choice([0.0, 0.0, rng.uniform(-0.08, 0.08)])
        time_ms += rng.choice([33, 33, 34, 16, 50])

    mode = old
    cam = view(mode)
    for _ in range(rng.randrange(2, 6)):
        step()
        previous_front, cam = cam['front'], view(mode)
        after = oracle.track(cam, False, state)
        out.write(track_line(cam, False, state, after))
        state = after
        case = {'timeMs': time_ms, 'mode': mode, 'frontBefore': previous_front, 'justSwitched': False,
                'direction': 3, 'targetIsVehicle': mode == 18, 'targetPosition': tuple(centre), 'noMatrix': False,
                'lookingAtPlayer': True, 'lookingAtVector': False, 'camStairs': False, 'garage': False,
                'losHit': False, 'losPoint': (0.0, 0.0, 0.0), 'cam': cam}
        after, result = oracle.process(case, state)
        out.write(process_line(case, state, after, result))
        state = after
        lines += 2
    switches = [new] + ([old] if rng.random() < 0.5 else [])
    for index, next_mode in enumerate(switches):
        step()
        if state['transitionState']:
            state = dict(state, doingSpecialInterPolation=1)  # CamControl 0x52B1C3
        case = {'newMode': next_mode, 'oldMode': mode, 'timeMs': time_ms, 'horizontalAngle': f32(beta),
                'targetIsPed': mode != 18, 'lookingAtPlayer': True, 'garage': False, 'offTrain': False, 'onBike': False,
                'inVehicle': next_mode == 18, 'playerForward': (f32(-math.sin(heading)), f32(math.cos(heading)), 0.0),
                'scriptSet': False, 'scriptStop': 0.0, 'scriptCatch': 0.0, 'scriptTime': 0, 'cam': cam}
        after, result = oracle.start(case, state)
        out.write(start_line(case, state, after, result))
        state = after
        lines += 1
        previous_front = (0.0, 0.0, -1.0) if result['camInit'] else cam['front']
        mode = next_mode
        count = frames if index == len(switches) - 1 else rng.randrange(2, 12)
        for frame in range(count):
            if frame:
                step()
            cam = view(mode)
            after = oracle.track(cam, False, state)
            out.write(track_line(cam, False, state, after))
            state = after
            hit = rng.random() < 0.05
            case = {'timeMs': time_ms, 'mode': mode, 'frontBefore': previous_front, 'justSwitched': False,
                    'direction': 3, 'targetIsVehicle': mode == 18, 'targetPosition': tuple(centre), 'noMatrix': False,
                    'lookingAtPlayer': True, 'lookingAtVector': False, 'camStairs': False, 'garage': False,
                    'losHit': hit, 'losPoint': near(rng, centre, 2.0), 'cam': cam}
            after, result = oracle.process(case, state)
            out.write(process_line(case, state, after, result))
            state = after
            previous_front = cam['front']
            lines += 2
    return lines


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--seed', type=int, default=20261115)
    parser.add_argument('--modes', type=int, default=66, help='mode pairs 0..N-1 squared for StartTransition')
    parser.add_argument('--random', type=int, default=6000, help='random blend frames')
    parser.add_argument('--sequences', type=int, default=60)
    parser.add_argument('--frames', type=int, default=60)
    parser.add_argument('--coverage', action='store_true', help='report conditional edges never taken')
    args = parser.parse_args()
    oracle = Oracle(args.exe)
    coverage = None
    if args.coverage:
        follow.COVERED[:] = COVERED
        coverage = follow.Coverage(Image(args.exe), oracle.uc)
    rng = random.Random(args.seed)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    counts = {'start': 0, 'process': 0, 'track': 0, 'init': 0, 'sequence': 0}
    with args.fixture.open('w', newline='\n') as out:
        out.write(f'# camera transition oracle: exe sha256 {EXE_HASH}, unicorn {UNICORN_VERSION}, seed {args.seed}\n')
        # StartTransition over every pair of modes, then more of the pairs with their own rows.
        pairs = [(old, new) for old in range(args.modes) for new in range(args.modes)]
        special = [4, 11, 15, 18, 22, 28, 29, 35, 53, 3] + list(FIRST_PERSON)
        pairs += [(rng.choice(special), rng.choice(special)) for _ in range(3000)]
        for old, new in pairs:
            centre = centre_of(rng)
            case, state = random_start(rng, old, new, centre), random_state(rng, centre)
            after, result = oracle.start(case, state)
            out.write(start_line(case, state, after, result))
            counts['start'] += 1
        for _ in range(args.random):
            centre = centre_of(rng)
            state = random_state(rng, centre)
            case = random_process(rng, state, centre)
            after, result = oracle.process(case, state)
            out.write(process_line(case, state, after, result))
            counts['process'] += 1
        for _ in range(2000):
            centre = centre_of(rng)
            state, cam, switched = random_state(rng, centre), random_cam(rng, centre), rng.random() < 0.2
            if rng.random() < 0.2:
                cam['source'] = (cam['fudge'][0], cam['fudge'][1], f32(cam['fudge'][2] + rng.choice([0.0, 1.0, -1.0])))
            after = oracle.track(cam, switched, state)
            if rng.random() < 0.2 and not state['transitionState']:
                # The angle steps of exactly pi and -pi, where CCam::WrapAngle's loops turn.
                state['speedGuard'] = 0x3F
                for key, true_key in (('previousBeta', 'trueBeta'), ('previousAlpha', 'trueAlpha')):
                    step = PI32 if rng.random() < 0.5 else -PI32
                    previous = f32(after[true_key] - step)
                    if f32(after[true_key] - previous) == step:
                        state[key] = previous
                after = oracle.track(cam, switched, state)
            out.write(track_line(cam, switched, state, after))
            counts['track'] += 1
        for _ in range(300):
            before = {}
            for name, kind, _ in INIT:
                before[name] = (unit(rng) if kind == 'v' else f32(rng.uniform(-50, 50)) if kind == 'f'
                                else rng.randrange(2) if kind == 'b' else rng.randrange(0, 12))
            after = oracle.init(before)
            out.write(f'init {format_values(INIT, before)} = {format_values(INIT, after)}\n')
            counts['init'] += 1
        ordered = [(4, 53), (53, 4), (4, 18), (18, 4), (53, 18), (18, 53)]
        for index in range(args.sequences):
            old, new = ordered[index % len(ordered)]
            counts['sequence'] += sequence(oracle, rng, out, old, new, args.frames)
    print(f"camera transition oracle: {counts['start']} starts, {counts['process']} blend frames, "
          f"{counts['track']} speed frames, {counts['init']} inits, {counts['sequence']} sequence lines "
          f'-> {args.fixture}')
    if coverage:
        coverage.report()


if __name__ == '__main__':
    main()
