"""Run the 1.0 US on-foot follow camera in Unicorn and write a fixture for
tests/follow_camera_behavior.cpp.

Executes CCam::Process (0x526FC0) for TheCamera.Cams[0] in MODE_FOLLOWPED with a synthetic
player ped as target: the player part of CCam::Process, CCam::Process_FollowPed_SA (0x522D40),
CCamera::CameraColDetAndReact (0x520190), ConeCastCollisionResolve, ResetDuckingSystem,
HandleCameraMotionForDucking, SetColVarsPed, the CPad queries and the CRT pow/asin run as
original code. Calls into other systems (tasks, the IK chain manager, the world cone cast,
ImproveNearClip, LookBehind, the idle camera, RenderWare near clip) are replaced by Python
stubs that return the case's inputs and record their arguments. The camera state is taken
when the mode returns (0x527CF3), before the script overrides of CCam::Process. The
orientation is CCamera::CalculateDerivedValues 0x51517A..0x51518E run on the front.
Only generated data is written; no executable bytes are stored. Needs unicorn and capstone.

Usage: python tools/prepare_follow_camera_oracle.py <gta_sa.exe> <fixture.txt> [--seed N]
"""
import argparse
import hashlib
import math
from pathlib import Path
import random
import struct

from exe_disasm import Image
import capstone
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_BLOCK, UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import (UC_X86_REG_EAX, UC_X86_REG_EBX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESI,
                               UC_X86_REG_ESP, UC_X86_REG_FPCW, UC_X86_REG_MXCSR)

EXE_HASH = '237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059'
CAM_PROCESS, MODE_DONE = 0x526FC0, 0x527CF3
ORIENTATION_START, ORIENTATION_END = 0x51517A, 0x51518E
ZOOM_CYCLE_START, ZOOM_CYCLE_END = 0x528D89, 0x528DBD
ZOOM_SMOOTH_START, ZOOM_SMOOTH_END = 0x528F8B, 0x529136
RETURN = 0x3000000
TASK_TYPE_STUB = RETURN + 0x200
STACK = 0x20F0000
HEAP = 0x5000000
HEAP_SIZE = 0x1000000

CAMERA = 0xB6F028
CAM = 0xB6F19C          # TheCamera.Cams[0]
PADS = 0xB73458
MOUSE_X, MOUSE_Y = 0xB73424, 0xB73428
TIME_STEP, TIME_MS = 0xB7CB5C, 0xB7CB84
NAN_SENTINEL = 0x7FC00123
IDLE_TIMER = 0xB6FE34
ENTER_CAR_AS_DRIVER = 701


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


# (name, kind, address): b byte bool, i int32, u8 byte, f float, v vector, h int16 bool-ish
STATE = [
    ('resetStatics', 'b', CAM + 0xA), ('rotating', 'b', CAM + 0xB), ('collisionChecksOn', 'b', CAM + 0x3),
    ('checkFrame', 'i', CAM + 0x14), ('checkEvery', 'i', CAM + 0x18), ('frameNumWereAt', 'i', CAM + 0x1C),
    ('directionWasLooking', 'i', CAM + 0x28), ('alpha', 'f', CAM + 0xAC), ('alphaSpeed', 'f', CAM + 0xB0),
    ('fov', 'f', CAM + 0xB4), ('beta', 'f', CAM + 0xBC), ('betaSpeed', 'f', CAM + 0xC0),
    ('distance', 'f', CAM + 0xC4), ('fudge', 'v', CAM + 0x148), ('front', 'v', CAM + 0x190),
    ('source', 'v', CAM + 0x19C), ('up', 'v', CAM + 0x1B4), ('history0', 'v', CAM + 0x1D8),
    ('history1', 'v', CAM + 0x1E4), ('historyTime0', 'i', CAM + 0x208), ('historyPoints', 'i', CAM + 0x218),
    ('pedZoom', 'i', 0xB6F0F0), ('pedZoomBase', 'f', 0xB6F0F4), ('pedZoomTotal', 'f', 0xB6F0F8),
    ('pedZoomSmoothed', 'f', 0xB6F0FC), ('camDirectlyBehind', 'b', 0xB6F042), ('camDirectlyInFront', 'b', 0xB6F043),
    ('duckFactor', 'f', 0xB6FC7C), ('duckAimFactor', 'f', 0xB6FC80), ('lastDistance', 'f', 0xB6EC50),
    ('forceBehind', 'b', 0xB6EC54), ('lastAlpha', 'f', 0x8CCE74), ('lastBeta', 'f', 0x8CCE6C),
    ('previousTarget', 'v', 0x8CCC3C), ('previousTargetSpeed', 'v', 0xB6EC7C), ('cameraDirection', 'i', 0x8CC384),
    ('colVarsIndex', 'b', 0x8CCB80), ('curDistForCam', 'f', 0x8CCB84), ('colLastSourceSet', 'g', 0xB700E8),
    ('colLastSource', 'v', 0xB700DC), ('lastCollisionRadius', 'f', 0xB6EC6C),
]

INITIAL_STATE = {
    'resetStatics': 1, 'rotating': 0, 'collisionChecksOn': 1, 'checkFrame': 1, 'checkEvery': 9, 'frameNumWereAt': 0,
    'directionWasLooking': 3, 'alpha': 0.0,
    'alphaSpeed': 0.0, 'fov': 70.0, 'beta': 0.0, 'betaSpeed': 0.0, 'distance': 30.0, 'fudge': (0.0, 0.0, 0.0),
    'front': (0.0, 0.0, -1.0), 'source': (0.0, 0.0, 0.0), 'up': (0.0, 0.0, 1.0), 'history0': (0.0, 0.0, 0.0),
    'history1': (0.0, 0.0, 0.0), 'historyTime0': 0, 'historyPoints': 0, 'pedZoom': 2, 'pedZoomBase': 0.0,
    'pedZoomTotal': 0.0, 'pedZoomSmoothed': 0.0, 'camDirectlyBehind': 0, 'camDirectlyInFront': 0,
    'duckFactor': 0.0, 'duckAimFactor': 0.0, 'lastDistance': 0.0, 'forceBehind': 0, 'lastAlpha': -9999.0,
    'lastBeta': -9999.0, 'previousTarget': (0.0, 0.0, 10000.0), 'previousTargetSpeed': (0.0, 0.0, 0.0),
    'cameraDirection': 3, 'colVarsIndex': 5, 'curDistForCam': 1.0, 'colLastSourceSet': 0,
    'colLastSource': (0.0, 0.0, 0.0), 'lastCollisionRadius': 0.0,
}

INPUTS = [('timeStep', 'f'), ('timeMs', 'i'), ('useMouse', 'b'), ('mouseX', 'f'), ('mouseY', 'f'), ('accel', 'f'),
          ('interior', 'b'), ('garage', 'b'), ('transition', 'b'), ('justSwitched', 'b'), ('fading', 'b'),
          ('fadeOut', 'b'), ('fadeValue', 'i'), ('cameraForward', 'v'), ('scriptControls', 'b'), ('coop', 'b'),
          ('scriptOverride', 'b')]
PED = [('position', 'v'), ('forward', 'v'), ('moveSpeed', 'v'), ('groundNormal', 'v'), ('currentRotation', 'f'),
       ('isStanding', 'b'), ('duckLowers', 'b'), ('swimming', 'b'), ('swimState', 'i'), ('jetPack', 'b'),
       ('parachute', 'b'), ('useGunWalk', 'b'), ('climbing', 'b'), ('enterCar', 'b'), ('hasStandingOn', 'b'),
       ('standingOnSpeed', 'v'), ('standingOnTrain', 'b'), ('aimEither', 'b')]


# Code whose conditional branches the coverage report follows: (start, end).
COVERED = [(0x522D40, 0x5245A6), (0x520190, 0x52068C), (0x52731E, 0x52769D), (0x527793, 0x52792F),
           (0x50CFA0, 0x50D083), (0x50CEF0, 0x50CF98), (0x50CC50, 0x50CC95), (0x509C50, 0x509C95),
           (0x541040, 0x54113A), (0x51A5D0, 0x51A6E0), (0x528D89, 0x528DBD), (0x528F8B, 0x529136)]


class Coverage:
    """Which edges of the conditional jumps in COVERED were taken."""
    def __init__(self, image, uc):
        disassembler = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
        self.branches, self.ends = {}, {}
        for start, end in COVERED:
            for insn in disassembler.disasm(image.read(start, end - start), start):
                self.ends[insn.address + insn.size] = insn.address
                if insn.mnemonic.startswith('j') and insn.mnemonic != 'jmp' and insn.op_str.startswith('0x'):
                    self.branches[insn.address] = (int(insn.op_str, 16), insn.address + insn.size)
        self.taken = set()
        self.previous = None
        uc.hook_add(UC_HOOK_BLOCK, self.block)

    def block(self, uc, address, size, _):
        if self.previous is not None:
            jump = self.ends.get(self.previous)
            if jump in self.branches:
                target, fall = self.branches[jump]
                if address == target:
                    self.taken.add((jump, True))
                if address == fall:
                    self.taken.add((jump, False))
        self.previous = address + size

    def report(self):
        missing = [(jump, edge) for jump in sorted(self.branches) for edge in (True, False)
                   if (jump, edge) not in self.taken]
        total = 2 * len(self.branches)
        print(f'coverage: {total - len(missing)} of {total} conditional edges taken')
        for jump, edge in missing:
            print(f'  {jump:08x} {"taken" if edge else "not taken"} never seen')


def rng_flag(address):
    """A deterministic non-vehicle attachment for some non-train cases."""
    return (address >> 4) % 2 == 0


def fmt(kind, value):
    if kind == 'f':
        return f'{bits(value):08x}'
    if kind == 'v':
        return ' '.join(f'{bits(c):08x}' for c in value)
    return str(int(value))


class Oracle:
    def __init__(self, executable):
        if hashlib.sha256(executable.read_bytes()).hexdigest() != EXE_HASH:
            raise ValueError('Executable bytes differ from the reviewed 1.0 US image')
        image = Image(executable)
        self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        self.uc.mem_map(0, 0x1000)  # fs:[0]
        self.uc.mem_map(0x400000, 0x1200000)
        self.uc.mem_map(0x2000000, 0x100000)
        self.uc.mem_map(RETURN, 0x100000)
        self.uc.mem_map(HEAP, HEAP_SIZE)
        for va, size, raw in image.sections:
            self.uc.mem_write(va, image.data[raw:raw + size])
        self.uc.mem_write(RETURN, b'\xC3' * 0x400)
        for guard, mask in ((0x9659F8, 1), (0x965A28, 1), (0x9689D0, 0x1F)):
            value, = self.read(guard, '<I')
            self.uc.mem_write(guard, struct.pack('<I', value | mask))
        # The CRT start-up sets these on SSE2 machines (0x828A3B): pow takes its SSE2 path.
        self.write(0xC9C400, '<II', 1, 1)
        # CCamera::Init (0x5BC520) values of Cams[0] the follow camera reads.
        self.write(CAM + 0xDC, '<3f', f32(-0.55), 1.5, f32(3.6))
        self.write(CAM + 0xE8, '<4f', f32(0.06), f32(-0.1), 0.0, f32(-0.07))
        self.stubs = {}
        handlers = {
            0x56E210: self.find_player_ped, 0x601180: lambda uc: self.ret(uc, self.climb, 0),
            0x67A390: self.climb_target, 0x67A5D0: lambda uc: self.stick_hook(uc, False),
            0x63A380: lambda uc: self.stick_hook(uc, True), 0x681720: lambda uc: self.ret(uc, self.active, 0),
            TASK_TYPE_STUB: lambda uc: self.ret(uc, self.task_type, 0),
            0x601070: lambda uc: self.ret(uc, self.swim, 0), 0x601110: lambda uc: self.ret(uc, self.jetpack, 0),
            0x6011B0: lambda uc: self.ret(uc, int(self.ped_in['parachute']), 0),
            0x600F70: lambda uc: self.ret(uc, self.use_gun, 0), 0x6010A0: lambda uc: self.ret(uc, self.duck, 4),
            0x600F30: lambda uc: self.ret(uc, 0, 0), 0x600FF0: lambda uc: self.ret(uc, 0, 4),
            0x41B000: self.cone_cast, 0x7EE1D0: self.near_clip, 0x516B20: lambda uc: self.record(uc, 'improve', 0x10),
            0x520690: lambda uc: self.record(uc, 'lookBehind', 0), 0x520E40: lambda uc: self.record(uc, 'lookRight', 4),
            0x522C80: lambda uc: self.record(uc, 'idle', 0), 0x618970: self.look_at,
            0x441390: lambda uc: self.ret(uc, int(self.inputs['coop']), 0),
            0x571B70: lambda uc: self.fail('RegisterReference'), 0x742CA0: lambda uc: self.fail('0x742CA0'),
            MODE_DONE: self.snapshot,
        }
        for address, handler in handlers.items():
            self.stubs[address] = handler
            self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=address, end=address)

    mode = 4
    state_spec = STATE

    def prepare(self, ped):
        """Subclasses add their objects and globals here, after the common frame set-up."""

    # --- emulator helpers -------------------------------------------------------------
    def read(self, address, fmt_):
        return struct.unpack(fmt_, self.uc.mem_read(address, struct.calcsize(fmt_)))

    def write(self, address, fmt_, *values):
        self.uc.mem_write(address, struct.pack(fmt_, *values))

    def alloc(self, size):
        address = self.top
        self.uc.mem_write(address, bytes(size))
        self.top += (size + 15) & ~15
        if self.top >= HEAP + HEAP_SIZE:
            raise RuntimeError('Oracle heap exhausted')
        return address

    def dispatch(self, uc, address, size, _):
        self.stubs[address](uc)

    def fail(self, what):
        raise RuntimeError(f'unexpected call {what}')

    def ret(self, uc, value, pop):
        sp = uc.reg_read(UC_X86_REG_ESP)
        uc.reg_write(UC_X86_REG_EAX, value & 0xFFFFFFFF)
        uc.reg_write(UC_X86_REG_EIP, struct.unpack('<I', uc.mem_read(sp, 4))[0])
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)

    def arg(self, uc, index, fmt_='<I'):
        sp = uc.reg_read(UC_X86_REG_ESP)
        return struct.unpack(fmt_, uc.mem_read(sp + 4 + 4 * index, 4))[0]

    def record(self, uc, name, pop):
        self.events[name] = self.events.get(name, 0) + 1
        self.ret(uc, 0, pop)

    # --- stubs --------------------------------------------------------------------------
    def find_player_ped(self, uc):
        self.ret(uc, 0 if self.arg(uc, 0) == 1 else self.ped, 0)

    def climb_target(self, uc):
        out = self.arg(uc, 1)
        p, o = self.ped_in['position'], self.hooks['climbOffset']
        self.write(out, '<3f', f32(p[0] + o[0]), f32(p[1] + o[1]), f32(p[2] + o[2]))
        self.ret(uc, 0, 8)

    def stick_hook(self, uc, enter_car):
        first = 1 if not enter_car else 2
        distance = self.arg(uc, 1, '<f') if enter_car else 0.0
        alpha_p, beta_p, ud_p, lr_p = (self.arg(uc, first + i) for i in range(4))
        self.hook_record = (self.read(alpha_p, '<f')[0], self.read(beta_p, '<f')[0], distance)
        ud, = self.read(ud_p, '<f')
        lr, = self.read(lr_p, '<f')
        self.write(ud_p, '<f', f32(ud + self.hooks['addUd']))
        self.write(lr_p, '<f', f32(lr + self.hooks['addLr']))
        self.ret(uc, 0, 0x18 if enter_car else 0x14)

    def cone_cast(self, uc):
        a, b, dist_p = self.arg(uc, 0), self.arg(uc, 1), self.arg(uc, 2)
        minimum = self.arg(uc, 3, '<f')
        ca = self.read(a, '<4f')
        cb = self.read(b, '<4f')
        self.cone = (ca[:3], cb[:3], ca[3], minimum)
        if self.read(a + 0x10, '<3B') != (0, 0, 0xFF) or self.read(b + 0x10, '<3B') != (0, 0, 0xFF) or ca[3] != cb[3]:
            raise RuntimeError('unexpected cone cast spheres')
        if self.world['hit']:
            self.write(dist_p, '<f', self.world['distance'])
        self.ret(uc, int(self.world['hit']), 0)

    def near_clip(self, uc):
        self.near = self.arg(uc, 1, '<f')
        self.ret(uc, self.arg(uc, 0), 0)

    def look_at(self, uc):
        # LookAt(name, ped, target entity, time, bone, position, torso, speed, blend, priority, flag).
        expected = (self.ped, 0, 1500, 0xFFFFFFFF)
        if tuple(self.arg(uc, i) for i in range(1, 5)) != expected or self.arg(uc, 7, '<f') != 0.25 \
                or tuple(self.arg(uc, i) for i in (6, 8, 9, 10)) != (0, 500, 3, 0):
            raise RuntimeError('unexpected LookAt arguments')
        self.look = self.read(self.arg(uc, 5), '<3f')
        self.ret(uc, 0, 0x2C)

    def snapshot(self, uc):
        self.after = self.read_state()

    # --- state ----------------------------------------------------------------------------
    def write_state(self, s):
        for name, kind, address in self.state_spec:
            value = s[name]
            if kind == 'b':
                self.write(address, '<B', int(value))
            elif kind == 'g':
                old, = self.read(address, '<I')
                self.write(address, '<I', (old & ~1) | int(value))
            elif kind == 'i':
                self.write(address, '<i', int(value))
            elif kind == 'f':
                self.write(address, '<f', value)
            else:
                self.write(address, '<3f', *value)
        self.write(0xB6FE88, '<I', 0x8CC8E0 + 24 * int(s['colVarsIndex']))

    def read_state(self):
        s = {}
        for name, kind, address in self.state_spec:
            if kind == 'b':
                s[name] = self.read(address, '<B')[0]
            elif kind == 'g':
                s[name] = self.read(address, '<I')[0] & 1
            elif kind == 'i':
                s[name] = self.read(address, '<i')[0]
            elif kind == 'f':
                s[name] = self.read(address, '<f')[0]
            else:
                s[name] = self.read(address, '<3f')
        return s

    # --- runs -----------------------------------------------------------------------------
    def run(self, address, until, ecx=None, esi=None, ebx=None, eax=None):
        self.uc.mem_write(STACK, struct.pack('<I', RETURN))
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        self.uc.reg_write(UC_X86_REG_MXCSR, 0x1F80)
        for reg, value in ((UC_X86_REG_ECX, ecx), (UC_X86_REG_ESI, esi), (UC_X86_REG_EBX, ebx), (UC_X86_REG_EAX, eax)):
            if value is not None:
                self.uc.reg_write(reg, value)
        self.uc.emu_start(address, until, count=5_000_000)
        if self.uc.reg_read(UC_X86_REG_EIP) != until:
            raise RuntimeError(f'{address:x} did not reach {until:x}')

    def zoom(self, cycle, time_step, s):
        """CCamera::CamControl: the zoom cycle (0x528D89) and the ped zoom smoothing (0x528F8B)."""
        self.write_state(s)
        self.write(0xB6F060, '<B', 0)   # m_bUseScriptZoomValuePed
        self.write(0xB6F07C, '<B', 0)
        self.write(TIME_STEP, '<f', time_step)
        if cycle:
            self.run(ZOOM_CYCLE_START, ZOOM_CYCLE_END, esi=CAMERA, eax=int(cycle < 0))
        self.run(ZOOM_SMOOTH_START, ZOOM_SMOOTH_END, esi=CAMERA, ebx=2)
        return self.read_state()

    def frame(self, inputs, ped_in, pad, world, hooks, state):
        self.inputs, self.ped_in, self.world, self.hooks = inputs, ped_in, world, hooks
        self.top, self.events = HEAP, {}
        self.cone, self.near, self.look, self.hook_record, self.after = None, None, None, None, None
        uc = self

        # The ped and its tasks.
        ped = self.ped = self.alloc(0x800)
        matrix = self.alloc(0x48)
        fx, fy, fz = ped_in['forward']
        uc.write(matrix, '<3f', fy, -fx, 0.0)
        uc.write(matrix + 0x10, '<3f', fx, fy, fz)
        uc.write(matrix + 0x20, '<3f', 0.0, 0.0, 1.0)
        uc.write(matrix + 0x30, '<3f', *ped_in['position'])
        uc.write(ped + 0x4, '<3f', *ped_in['position'])
        uc.write(ped + 0x14, '<I', matrix)
        uc.write(ped + 0x36, '<B', 3)
        uc.write(ped + 0x44, '<3f', *ped_in['moveSpeed'])
        flags = int(ped_in['isStanding']) | (ped_in['inVehicleBit'] << 8) | (ped_in['duckBit'] << 26)
        uc.write(ped + 0x46C, '<I', flags)
        intelligence = self.alloc(0x300)
        uc.write(ped + 0x47C, '<I', intelligence)
        uc.write(ped + 0x558, '<fI', ped_in['currentRotation'], NAN_SENTINEL)
        uc.write(ped + 0x578, '<3f', *ped_in['groundNormal'])
        uc.write(ped + 0x598, '<I', 0)
        uc.write(ped + 0xFC, '<I', 0x7400 if ped_in['attachedBit'] else 0)
        vehicle = 0
        if ped_in['vehicleKind']:
            vehicle = self.alloc(0x600)
            uc.write(vehicle + 0x460, '<I', ped if ped_in['vehicleKind'] == 1 else 0x7500)
        uc.write(ped + 0x58C, '<I', vehicle)
        standing = 0
        if ped_in['hasStandingOn']:
            standing = self.alloc(0x600)
            uc.write(standing + 0x36, '<B', ped_in['standingType'])
            uc.write(standing + 0x594, '<I', ped_in['standingSubtype'])
            uc.write(standing + 0x44, '<3f', *ped_in['standingOnSpeed'])
            if ped_in['standingAttachedTrain'] is not None:
                attached = self.alloc(0x600)
                uc.write(attached + 0x36, '<B', 2 if ped_in['standingAttachedTrain'] or rng_flag(attached) else 4)
                uc.write(attached + 0x594, '<I', 6 if ped_in['standingAttachedTrain'] else 0)
                uc.write(standing + 0xFC, '<I', attached)
        uc.write(ped + 0x568, '<I', standing)
        self.climb = self.alloc(0x40) if ped_in['climbing'] else 0
        task_vtable = self.alloc(0x20)
        uc.write(task_vtable + 0x10, '<I', TASK_TYPE_STUB)
        self.active = self.alloc(0x40)
        uc.write(self.active, '<I', task_vtable)
        self.task_type = ENTER_CAR_AS_DRIVER if ped_in['enterCar'] else ped_in['otherTaskType']
        self.swim = 0
        if ped_in['swimming']:
            self.swim = self.alloc(0x40)
            uc.write(self.swim + 0xA, '<h', ped_in['swimState'])
        self.jetpack = self.alloc(0x40) if ped_in['jetPack'] else 0
        self.use_gun = 0
        if ped_in['gunKind']:
            self.use_gun = self.alloc(0x40)
            uc.write(self.use_gun + 0x10, '<B', ped_in['gunState'])
            if ped_in['gunKind'] > 1:
                info = self.alloc(0x40)
                uc.write(info + 0x18, '<I', 2 if ped_in['gunKind'] == 3 else 0)
                uc.write(self.use_gun + 0x30, '<I', info)
        self.duck = 0
        if ped_in['duckTask']:
            self.duck = self.alloc(0x40)
            uc.write(self.duck + 0x19, '<B', ped_in['duckTaskByte'])

        # Camera, pad, timer and settings.
        self.write_state(state)
        uc.write(0xB6F081, '<B', 0)                       # active camera
        uc.write(CAM + 0xC, '<h', self.mode)              # MODE_FOLLOWPED unless a subclass aims
        uc.write(CAM + 0x2, '<B', 0)                      # m_bCamLookingAtVector
        uc.write(CAM + 0x21C, '<I', ped)
        uc.write(0xC8A860, '<B', 0)
        camera_matrix = self.alloc(0x48)
        uc.write(camera_matrix + 0x10, '<3f', *inputs['cameraForward'])
        uc.write(CAMERA + 0x14, '<I', camera_matrix)
        uc.write(0xB6EC2E, '<B', int(inputs['useMouse']))
        uc.write(0xB6EC1C, '<f', inputs['accel'])
        uc.write(MOUSE_X, '<2f', inputs['mouseX'], inputs['mouseY'])
        uc.write(0xB72914, '<i', inputs['area'])
        uc.write(0xB6F050, '<B', int(inputs['garage']))
        uc.write(0xB6F080, '<B', int(inputs['transition']))
        uc.write(0xB6F052, '<B', int(inputs['justSwitched']))
        uc.write(0xB6F079, '<B', int(inputs['fading']))
        uc.write(CAMERA + 0xC30, '<H', int(inputs['fadeOut']))
        uc.write(0xC3EFAB, '<B', inputs['fadeValue'])
        uc.write(0xB6F0D8, '<I', 1 if inputs['scriptControls'] else 0)
        uc.write(0xB6FCDD, '<B', int(inputs['scriptOverride'] and inputs['overrideKind'] == 0))
        uc.write(0xB6FD14, '<B', int(inputs['scriptOverride'] and inputs['overrideKind'] == 1))
        uc.write(0xB6FCB4, '<B', int(inputs['scriptOverride'] and inputs['overrideKind'] == 2))
        uc.write(IDLE_TIMER, '<I', 12345)
        uc.write(0xC1703C, '<I', 0x7600)                  # Scene.m_pRwCamera
        uc.write(TIME_STEP, '<f', inputs['timeStep'])
        uc.write(TIME_MS, '<I', inputs['timeMs'])
        uc.write(PADS, '<24h', *pad['new'])
        uc.write(PADS + 0x10A, '<hhh', pad['mode'], 0, pad['disable'])

        self.prepare(ped)
        self.run(CAM_PROCESS, RETURN, ecx=CAM)
        if self.after is None:
            raise RuntimeError('mode did not return through 0x527CF3')
        after = dict(self.after)
        after['directionWasLooking'], = self.read(CAM + 0x28, '<i')
        idle = self.events.get('idle', 0) > 0
        timer, = self.read(IDLE_TIMER, '<I')
        if idle == (timer == 0):
            raise RuntimeError('idle camera call and timer reset disagree')
        aim_bits, = self.read(ped + 0x55C, '<I')
        # CCamera::CalculateDerivedValues: m_fOrientation = atan2(forward.x, forward.y).
        derived = self.alloc(0x1000)
        uc.write(derived + 0x984, '<2f', after['front'][0], after['front'][1])
        self.run(ORIENTATION_START, ORIENTATION_END, esi=derived)
        orientation, = self.read(derived + 0x150, '<f')
        outputs = {
            'nearClipSet': self.near is not None, 'nearClip': self.near if self.near is not None else 0.0,
            'improve': 'improve' in self.events, 'aimSet': aim_bits != NAN_SENTINEL,
            'aim': struct.unpack('<f', struct.pack('<I', aim_bits))[0] if aim_bits != NAN_SENTINEL else 0.0,
            'lookAt': self.look is not None, 'lookAtPoint': self.look or (0.0, 0.0, 0.0),
            'lookBehind': 'lookBehind' in self.events, 'idle': idle,
            'justSwitched': self.read(0xB6F052, '<B')[0], 'orientation': orientation,
            'cone': self.cone is not None,
            'coneLookAt': self.cone[0] if self.cone else (0.0, 0.0, 0.0),
            'coneCamera': self.cone[1] if self.cone else (0.0, 0.0, 0.0),
            'coneRadius': self.cone[2] if self.cone else 0.0, 'coneMin': self.cone[3] if self.cone else 0.0,
            'hook': self.hook_record is not None,
            'hookAlpha': self.hook_record[0] if self.hook_record else 0.0,
            'hookBeta': self.hook_record[1] if self.hook_record else 0.0,
            'hookDistance': self.hook_record[2] if self.hook_record else 0.0,
        }
        if 'improve' in self.events and self.cone is None:
            # Source and target coincide: ConeCastCollisionResolve returns before writing the
            # distance and CameraColDetAndReact reads its uninitialised stack slot.
            return None
        if 'lookRight' in self.events:
            raise RuntimeError('LookRight is not expected on foot')
        return after, outputs


OUTPUTS = [('nearClipSet', 'b'), ('nearClip', 'f'), ('improve', 'b'), ('aimSet', 'b'), ('aim', 'f'), ('lookAt', 'b'),
           ('lookAtPoint', 'v'), ('lookBehind', 'b'), ('idle', 'b'), ('justSwitched', 'b'), ('orientation', 'f'),
           ('cone', 'b'), ('coneLookAt', 'v'), ('coneCamera', 'v'), ('coneRadius', 'f'), ('coneMin', 'f'),
           ('hook', 'b'), ('hookAlpha', 'f'), ('hookBeta', 'f'), ('hookDistance', 'f')]


def format_state(s):
    return ' '.join(fmt('i' if kind in ('b', 'g') else kind, s[name]) for name, kind, _ in STATE)


def format_frame(inputs, ped_in, pad, world, hooks, before, after, outputs):
    text = ['frame']
    text += [fmt(kind, inputs[name]) for name, kind in INPUTS]
    text += [fmt(kind, ped_in[name]) for name, kind in PED]
    text += [str(pad['mode']), str(pad['disable'])] + [str(v) for v in pad['new']]
    text += [str(int(world['hit'])), fmt('f', world['distance'])]
    text += [fmt('v', hooks['climbOffset']), fmt('f', hooks['addLr']), fmt('f', hooks['addUd'])]
    text += [format_state(before), '=', format_state(after)]
    text += [fmt(kind, outputs[name]) for name, kind in OUTPUTS]
    return ' '.join(text) + '\n'


# --- case generation ----------------------------------------------------------------------
def unit(rng):
    while True:
        v = [rng.uniform(-1, 1) for _ in range(3)]
        n = math.sqrt(sum(c * c for c in v))
        if n > 0.1:
            return tuple(f32(c / n) for c in v)


def flat_forward(heading):
    return (f32(-math.sin(heading)), f32(math.cos(heading)), 0.0)


def random_inputs(rng):
    area = rng.choice([0, 0, 0, 0, 1, 3])
    return {
        'timeStep': f32(rng.choice([1.0, 1.0, 0.8, 1.6, 0.1, rng.uniform(0.05, 3.0)])),
        'timeMs': rng.randrange(0, 1 << 30), 'useMouse': rng.random() < 0.7,
        'mouseX': f32(rng.choice([0.0, 0.0, rng.uniform(-40, 40), rng.uniform(-3, 3)])),
        'mouseY': f32(rng.choice([0.0, 0.0, rng.uniform(-40, 40), rng.uniform(-3, 3)])),
        'accel': f32(rng.choice([0.0025, 0.0025, 0.005, rng.uniform(0.0005, 0.005)])),
        'area': area, 'interior': area != 0, 'garage': rng.random() < 0.05, 'transition': rng.random() < 0.05,
        'justSwitched': rng.random() < 0.05, 'fading': rng.random() < 0.1, 'fadeOut': rng.random() < 0.5,
        'fadeValue': rng.choice([0, 0, 0, 30, 46, 120, 201, 255]), 'cameraForward': unit(rng),
        'scriptControls': rng.random() < 0.05, 'coop': rng.random() < 0.05, 'scriptOverride': rng.random() < 0.05,
        'overrideKind': rng.randrange(3),
    }


def random_ped(rng):
    heading = rng.uniform(-math.pi, math.pi)
    speed = rng.choice([0.0, 0.0, 0.05, 0.1, rng.uniform(0, 0.3), rng.uniform(5, 20)])
    move_heading = heading + rng.choice([0.0, 0.0, math.pi, rng.uniform(-math.pi, math.pi)])
    ped = {
        'position': (f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-50, 300))),
        'forward': flat_forward(heading) if rng.random() < 0.9 else unit(rng),
        'moveSpeed': (f32(-math.sin(move_heading) * speed), f32(math.cos(move_heading) * speed),
                      f32(rng.choice([0.0, 0.0, rng.uniform(-0.2, 0.2)]))),
        'groundNormal': (0.0, 0.0, 1.0) if rng.random() < 0.6 else tuple(f32(c * rng.choice([1.0, 1.0, 1.5]))
                                                                          for c in unit(rng)),
        'currentRotation': f32(rng.uniform(-4, 4)), 'isStanding': rng.random() < 0.85,
        'swimming': rng.random() < 0.08, 'swimState': rng.choice([0, 1, 4]), 'jetPack': rng.random() < 0.06,
        'parachute': rng.random() < 0.06, 'climbing': rng.random() < 0.05, 'enterCar': rng.random() < 0.05,
        'otherTaskType': rng.choice([0x3E8, 0xD3, 0x10F]),
        'gunKind': rng.choice([0, 0, 0, 1, 2, 3]), 'gunState': rng.choice([0, 1, 2, 3]),
        'duckTask': rng.random() < 0.15, 'duckBit': int(rng.random() < 0.5), 'duckTaskByte': int(rng.random() < 0.2),
        'hasStandingOn': rng.random() < 0.2, 'standingType': rng.choice([1, 2, 2, 4]),
        'standingSubtype': rng.choice([0, 6, 6, 3]), 'standingAttachedTrain': rng.choice([None, None, True, False]),
        'standingOnSpeed': tuple(f32(rng.uniform(-0.5, 0.5)) for _ in range(3)),
        'attachedBit': int(rng.random() < 0.05), 'inVehicleBit': int(rng.random() < 0.05),
        'vehicleKind': rng.choice([0, 0, 1, 2]),
    }
    derive_ped(ped)
    return ped


def derive_ped(ped):
    """The FollowCameraPed booleans that the synthetic objects encode."""
    ped['duckLowers'] = int(ped['duckTask'] and ped['duckBit'] and not ped['duckTaskByte'])
    ped['useGunWalk'] = int(ped['gunKind'] == 2 and ped['gunState'] in (2, 3))
    train = ped['standingType'] == 2 and ped['standingSubtype'] == 6
    attached_train = ped['standingAttachedTrain'] is True
    ped['standingOnTrain'] = int(ped['hasStandingOn'] and (train or attached_train))
    if not ped['hasStandingOn']:
        ped['standingOnSpeed'] = (0.0, 0.0, 0.0)
    ped['aimEither'] = int(ped['attachedBit'] or (ped['inVehicleBit'] and ped['vehicleKind'] == 2))


def random_pad(rng):
    values = [0] * 24
    for index in (0, 1, 2, 3):
        values[index] = rng.choice([0, 0, 0, -128, 128, rng.randint(-128, 128)])
    for index in (4, 15, 17, 19, 21):  # LS1 (force behind), triangle, circle, shockR (look behind), walk
        values[index] = rng.choice([0, 0, 0, 0, 255])
    return {'mode': rng.choice([0, 0, 0, 0, 1, 2, 3, 4]), 'disable': int(rng.random() < 0.05), 'new': values}


def random_state(rng):
    s = dict(INITIAL_STATE)
    s.update({
        'resetStatics': int(rng.random() < 0.15), 'rotating': int(rng.random() < 0.1),
        'collisionChecksOn': int(rng.random() < 0.9), 'checkFrame': rng.choice([1, 1, 3]),
        'checkEvery': rng.choice([9, 9, 4]), 'frameNumWereAt': rng.randrange(0, 11), 'directionWasLooking': rng.choice([3, 3, 3, 0]),
        'alpha': f32(rng.uniform(-1.5, 0.8)), 'alphaSpeed': f32(rng.choice([0.0, rng.uniform(-0.1, 0.1), rng.uniform(-1, 1)])),
        'fov': f32(rng.choice([70.0, 70.0, rng.uniform(40, 100)])), 'beta': f32(rng.uniform(-math.pi, math.pi)),
        'betaSpeed': f32(rng.choice([0.0, rng.uniform(-0.1, 0.1)])), 'distance': f32(rng.choice([1000.0, 30.0])),
        'pedZoom': rng.choice([1, 2, 2, 3]), 'pedZoomBase': f32(rng.choice([0.0, 1.5, -0.55, 3.6])),
        'pedZoomTotal': f32(rng.choice([0.0, 0.0, 1.0])),
        'pedZoomSmoothed': f32(rng.choice([0.0, 1.5, -0.55, 3.6, rng.uniform(-0.6, 3.6)])),
        'camDirectlyBehind': int(rng.random() < 0.05), 'camDirectlyInFront': int(rng.random() < 0.05),
        'duckFactor': f32(rng.choice([0.0, -0.2, rng.uniform(-0.7, 0.0)])), 'duckAimFactor': f32(rng.choice([0.0, -0.35])),
        'lastDistance': f32(rng.choice([0.0, 2.0, 3.5, rng.uniform(0, 6)])), 'forceBehind': int(rng.random() < 0.15),
        'cameraDirection': rng.choice([3, 3, 3, 0]), 'colVarsIndex': rng.choice([4, 5, 5, 6, 7, 8, 9]),
        'curDistForCam': f32(rng.choice([1.0, 1.0, rng.uniform(0.1, 1.0)])), 'colLastSourceSet': int(rng.random() < 0.8),
        'lastCollisionRadius': f32(rng.uniform(0.6, 1.2)),
    })
    return s


def with_target_state(rng, s, ped_in):
    """Places the history, source and previous target around the ped (as earlier frames would)."""
    p = ped_in['position']
    def around(radius):
        return tuple(f32(p[i] + rng.uniform(-radius, radius)) for i in range(3))
    s['history0'], s['history1'] = around(5.0), around(5.0)
    s['source'], s['fudge'] = around(5.0), around(1.0)
    s['colLastSource'] = around(1.0) if rng.random() < 0.7 else s['source']
    s['previousTarget'] = around(3.5) if rng.random() < 0.8 else around(50.0)
    s['previousTargetSpeed'] = (f32(rng.uniform(-0.2, 0.2)), f32(rng.uniform(-0.2, 0.2)), 0.0)
    s['front'], s['up'] = unit(rng), unit(rng)
    s['lastAlpha'] = f32(rng.choice([-9999.0, s['alpha'], f32(s['alpha'] + 0.00005)]))
    s['lastBeta'] = f32(rng.choice([-9999.0, s['beta'], f32(s['beta'] - 0.00005)]))
    if rng.random() < 0.05:
        s['pedZoomBase'] = f32(s['pedZoomSmoothed'] + 2.0)  # 0x523212: the distance equals the base
    return s


def random_world(rng):
    return {'hit': rng.random() < 0.3, 'distance': f32(rng.choice([0.2, 0.5, 0.9, rng.uniform(0.05, 1.0)]))}


def random_hooks(rng):
    return {'climbOffset': tuple(f32(rng.uniform(-0.5, 0.5)) for _ in range(3)),
            'addLr': f32(rng.choice([0.0, rng.uniform(-0.05, 0.05)])),
            'addUd': f32(rng.choice([0.0, rng.uniform(-0.05, 0.05)]))}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--seed', type=int, default=20261109)
    parser.add_argument('--random', type=int, default=4000)
    parser.add_argument('--sequences', type=int, default=40)
    parser.add_argument('--frames', type=int, default=150)
    parser.add_argument('--coverage', action='store_true', help='report conditional edges never taken')
    args = parser.parse_args()
    oracle = Oracle(args.exe)
    coverage = Coverage(Image(args.exe), oracle.uc) if args.coverage else None
    rng = random.Random(args.seed)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    lines = skipped = 0
    with args.fixture.open('w', newline='\n') as out:
        out.write(f'# follow camera oracle: exe sha256 {EXE_HASH}, unicorn {UNICORN_VERSION}, seed {args.seed}\n')
        for _ in range(args.random):
            inputs, ped_in, pad = random_inputs(rng), random_ped(rng), random_pad(rng)
            world, hooks = random_world(rng), random_hooks(rng)
            before = with_target_state(rng, random_state(rng), ped_in)
            result = oracle.frame(inputs, ped_in, pad, world, hooks, before)
            if result is None:
                skipped += 1
                continue
            after, outputs = result
            out.write(format_frame(inputs, ped_in, pad, world, hooks, before, after, outputs))
            lines += 1
        for _ in range(args.sequences):
            # A player walking about while the mouse (or pad) moves the camera.
            state = dict(INITIAL_STATE)
            heading = rng.uniform(-math.pi, math.pi)
            position = [f32(rng.uniform(-2000, 2000)), f32(rng.uniform(-2000, 2000)), f32(rng.uniform(0, 100))]
            use_mouse = rng.random() < 0.75
            interior = rng.random() < 0.2
            time_ms = rng.randrange(0, 1 << 20)
            camera_forward = (0.0, 1.0, 0.0)
            intent = None
            for frame in range(args.frames):
                if frame % 20 == 0:
                    intent = {'speed': rng.choice([0.0, 0.0, 0.06, 0.1, 0.15]), 'turn': rng.uniform(-0.08, 0.08),
                              'mouseX': rng.choice([0.0, rng.uniform(-15, 15)]),
                              'mouseY': rng.choice([0.0, 0.0, rng.uniform(-8, 8)]),
                              'stick': rng.choice([0, 0, 0, 128, -128]), 'behind': rng.random() < 0.1,
                              'lookBack': rng.random() < 0.08, 'zoom': rng.choice([0, 0, 0, 0, 1, -1]),
                              'hit': rng.random() < 0.25, 'hitDistance': rng.uniform(0.2, 0.95)}
                time_step = f32(rng.choice([1.0, 1.0, 0.8, rng.uniform(0.5, 1.7)]))
                time_ms += int(time_step * 20)
                heading += intent['turn'] * time_step
                speed = intent['speed']
                move = (f32(-math.sin(heading) * speed), f32(math.cos(heading) * speed), 0.0)
                position = [f32(position[0] + move[0] * time_step), f32(position[1] + move[1] * time_step), position[2]]
                cycle = intent['zoom'] if frame % 20 == 3 else 0
                zoomed = oracle.zoom(cycle, time_step, state)
                out.write(f"zoom {cycle} {fmt('f', time_step)} {state['pedZoom']} {fmt('f', state['pedZoomSmoothed'])} = "
                          f"{zoomed['pedZoom']} {fmt('f', zoomed['pedZoomBase'])} {fmt('f', zoomed['pedZoomSmoothed'])}\n")
                state = zoomed
                inputs = {'timeStep': time_step, 'timeMs': time_ms, 'useMouse': use_mouse,
                          'mouseX': f32(intent['mouseX'] * rng.uniform(0.5, 1.5)),
                          'mouseY': f32(intent['mouseY'] * rng.uniform(0.5, 1.5)), 'accel': f32(0.0025),
                          'area': 1 if interior else 0, 'interior': interior, 'garage': False, 'transition': False,
                          'justSwitched': False, 'fading': False, 'fadeOut': False, 'fadeValue': 0,
                          'cameraForward': camera_forward, 'scriptControls': False, 'coop': False,
                          'scriptOverride': False, 'overrideKind': 0}
                ped_in = {'position': tuple(position), 'forward': flat_forward(heading), 'moveSpeed': move,
                          'groundNormal': (0.0, 0.0, 1.0), 'currentRotation': f32(heading), 'isStanding': True,
                          'swimming': False, 'swimState': 0, 'jetPack': False, 'parachute': False, 'climbing': False,
                          'enterCar': False, 'otherTaskType': 0x3E8, 'gunKind': 0, 'gunState': 0, 'duckTask': False,
                          'duckBit': 0, 'duckTaskByte': 0, 'hasStandingOn': False, 'standingType': 1,
                          'standingSubtype': 0, 'standingAttachedTrain': None, 'standingOnSpeed': (0.0, 0.0, 0.0),
                          'attachedBit': 0, 'inVehicleBit': 0, 'vehicleKind': 0}
                derive_ped(ped_in)
                values = [0] * 24
                values[2] = intent['stick'] if not use_mouse else 0
                values[4] = 255 if intent['behind'] else 0
                values[19] = 255 if intent['lookBack'] and frame % 20 < 6 else 0
                pad = {'mode': 0, 'disable': 0, 'new': values}
                world = {'hit': intent['hit'], 'distance': f32(intent['hitDistance'])}
                hooks = {'climbOffset': (0.0, 0.0, 0.0), 'addLr': 0.0, 'addUd': 0.0}
                after, outputs = oracle.frame(inputs, ped_in, pad, world, hooks, state)  # never degenerate
                out.write(format_frame(inputs, ped_in, pad, world, hooks, state, after, outputs))
                lines += 1
                state = after
                camera_forward = after['front']
    print(f'follow camera oracle: {lines} frames -> {args.fixture} '
          f'({skipped} skipped: source equals target, undefined in the original)')
    if coverage:
        coverage.report()


if __name__ == '__main__':
    main()
