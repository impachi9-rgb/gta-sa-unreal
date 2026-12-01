"""Run the 1.0 US on-foot player control in Unicorn and write a fixture for
tests/player_control_behavior.cpp.

Executes PlayerControlZelda (0x6883D0, with SetRealMoveAnim, ControlButtonSprint,
HandleSprintEnergy and the CPad queries running as original code), the player heading turn
of CPed::CalculateNewVelocity (0x5E4C50 .. 0x5E4F3D) and the energy step of
CPlayerPed::ProcessControl (0x60F17C .. 0x60F1F5) on a synthetic player ped. The "goto" lines run
CTaskSimpleGoToPoint::ProcessPed (0x66D710, with CTaskSimpleGoTo::HasCircledTarget 0x667A10,
CPlayerPed::SetPlayerMoveBlendRatio 0x60C520 and SetRealMoveAnim as original code) in place of
PlayerControlZelda on a fake task object, the player walking to a car door; its IK calls
(SetUpIK 0x667AD0, QuitIK 0x667CA0) are stubs. Calls into other
systems (tasks, weapon info, world tests, stats, the animation manager) are replaced by
Python stubs that return the case's inputs; the animation stubs follow the same rules as
FakeAnims in the C++ test. Only generated data is written; no executable bytes are stored.
Needs unicorn and capstone.

Usage: python tools/prepare_player_control_oracle.py <gta_sa.exe> <fixture.txt> [--seed N]
"""
import argparse
import hashlib
import math
from pathlib import Path
import random
import struct

from exe_disasm import Image
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import (UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESI,
                               UC_X86_REG_ESP, UC_X86_REG_FPCW)

EXE_HASH = '237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059'
ZELDA = 0x6883D0
GO_TO_POINT = 0x66D710
CALCULATE_NEW_VELOCITY, HEADING_END = 0x5E4C50, 0x5E4F3D
ENERGY_START, ENERGY_END = 0x60F17C, 0x60F1F5
RESTORE_HEADING_RATE_CB = 0x5DFD70
RETURN = 0x3000000
DELETE_STUB = RETURN + 0x100
TASK_TYPE_STUB = RETURN + 0x200
STACK = 0x20F0000
HEAP = 0x5000000
HEAP_SIZE = 0x1000000

PADS = 0xB73458
CAMERA_ACTIVE, CAMERA_MODE, CAMERA_ORIENTATION = 0xB6F081, 0xB6F1A8, 0xB6F178
TIME_STEP, TIME_MS, TIME_SCALE = 0xB7CB5C, 0xB7CB84, 0xB7CB64
PLAYER_IN_FOCUS, DOES_NOT_GET_TIRED = 0xB7CD74, 0xB7CEE4
ADRENALINE_CHEAT = 0x969177
STAMINA = 0xB793D8
TIME_SCALE_SENTINEL = 0x7FC00123

WALK, RUN, SPRINT, IDLE, WALK_START, RUN_STOP, RUN_STOPR, IDLE_TIRED, TURN_L, TURN_R = 0, 1, 2, 3, 5, 6, 7, 10, 137, 138
MOVE_ANIMS = [WALK, RUN, SPRINT, IDLE, WALK_START, RUN_STOP, RUN_STOPR, IDLE_TIRED, TURN_L, TURN_R]
LOOPED = {WALK, RUN, SPRINT, IDLE, IDLE_TIRED, TURN_L, TURN_R}
FLAG_NAMES = ['attached', 'heavy', 'untouchedStatic', 'holdWithAnim', 'cantSprint', 'runIsSprint', 'inAir',
              'landing', 'canDuck', 'fighting', 'useGun', 'duck', 'throw', 'jetpack', 'building',
              'notTired', 'adrenalineCheat', 'avoid']


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


TOTAL_TIME = {WALK: f32(1.0667), RUN: f32(0.7333), SPRINT: f32(0.6), WALK_START: f32(0.3333),
              RUN_STOP: f32(0.8), RUN_STOPR: f32(0.8667)}


def total_time(anim):
    return TOTAL_TIME.get(anim, 2.0)


class Oracle:
    def __init__(self, executable):
        if hashlib.sha256(executable.read_bytes()).hexdigest() != EXE_HASH:
            raise ValueError('Executable bytes differ from the reviewed 1.0 US image')
        image = Image(executable)
        self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        self.uc.mem_map(0, 0x1000)  # fs:[0] SEH frames in PlayerControlZelda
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
        self.stubs = {}
        for address, handler in {
            0x743C60: self.weapon_info, 0x600FF0: self.task_hold, 0x55E870: self.cant_sprint,
            0x4CE090: self.group_animation, 0x4D68B0: self.get_association, 0x4D3AA0: self.add_animation,
            0x4D4610: self.blend_animation, 0x4CEA80: self.set_current_time, DELETE_STUB: self.delete,
            0x600F30: lambda uc: self.task(uc, 'fighting', 0), 0x600F70: lambda uc: self.task(uc, 'useGun', 0),
            0x6010A0: lambda uc: self.task(uc, 'duck', 4), 0x600FB0: lambda uc: self.task(uc, 'throw', 0),
            0x601110: lambda uc: self.task(uc, 'jetpack', 0), 0x569E20: self.sphere_test,
            0x5A81B0: lambda uc: self.ret(uc, self.case['motionGroup'], 0),
            0x55C660: lambda uc: self.record(uc, 'statsSprint', 0), 0x55C6F0: lambda uc: self.record(uc, 'statsRun', 0),
            0x692610: lambda uc: self.ret(uc, int(self.flags['canDuck']), 0),
            0x601230: lambda uc: self.record(uc, 'duck', 4), 0x609C80: lambda uc: self.record(uc, 'clear', 0),
            0x681720: self.active_task, TASK_TYPE_STUB: lambda uc: self.ret(uc, self.case['taskType'], 0),
            0x61A5A0: lambda uc: self.ret(uc, self.alloc(bytes(0x40)), 0),
            0x67A030: lambda uc: self.ret(uc, uc.reg_read(UC_X86_REG_ECX), 4),
            0x681AF0: lambda uc: self.record(uc, 'jump', 12), 0x6872C0: lambda uc: self.ret(uc, 0, 4),
            0x667AD0: lambda uc: self.ret(uc, 0, 4), 0x667CA0: lambda uc: self.ret(uc, 0, 4),
        }.items():
            self.stubs[address] = handler
            self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=address, end=address)

    # --- emulator helpers -------------------------------------------------------------
    def read(self, address, fmt):
        return struct.unpack(fmt, self.uc.mem_read(address, struct.calcsize(fmt)))

    def write(self, address, fmt, *values):
        self.uc.mem_write(address, struct.pack(fmt, *values))

    def alloc(self, data):
        address = self.top
        self.uc.mem_write(address, bytes(data))
        self.top += (len(data) + 15) & ~15
        if self.top >= HEAP + HEAP_SIZE:
            raise RuntimeError('Oracle heap exhausted')
        return address

    def dispatch(self, uc, address, size, _):
        self.stubs[address](uc)

    def ret(self, uc, value, pop):
        sp = uc.reg_read(UC_X86_REG_ESP)
        uc.reg_write(UC_X86_REG_EAX, value & 0xFFFFFFFF)
        uc.reg_write(UC_X86_REG_EIP, struct.unpack('<I', uc.mem_read(sp, 4))[0])
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)

    def arg(self, uc, index, fmt='<I'):
        sp = uc.reg_read(UC_X86_REG_ESP)
        return struct.unpack(fmt, uc.mem_read(sp + 4 + 4 * index, 4))[0]

    def record(self, uc, name, pop):
        self.events.add(name)
        self.ret(uc, 0, pop)

    # --- stubs --------------------------------------------------------------------------
    def weapon_info(self, uc):
        self.ret(uc, self.weapon, 0)

    def task_hold(self, uc):
        self.ret(uc, self.hold, 4)

    def cant_sprint(self, uc):
        self.ret(uc, int(self.flags['cantSprint']), 4)

    def group_animation(self, uc):
        anim = self.arg(uc, 0)
        self.ret(uc, self.run_anim if anim == RUN else self.sprint_anim, 4)

    def task(self, uc, name, pop):
        self.ret(uc, 0x7000 if self.flags[name] else 0, pop)

    def sphere_test(self, uc):
        self.ret(uc, 0x7100 if self.flags['building'] else 0, 0)

    def active_task(self, uc):
        self.ret(uc, self.active if self.case['taskType'] != -1 else 0, 0)

    def find(self, anim):
        for address in self.live:
            if self.read(address + 0x2C, '<h')[0] == anim:
                return address
        return 0

    def create(self, group, anim, amount, flags):
        hierarchy = self.alloc(struct.pack('<4If', 0, 0, 0, 0, total_time(anim)))
        address = self.alloc(bytes(0x40))
        self.write(address, '<I', self.vtable)
        self.write(address + 0xE, '<h', group)
        self.write(address + 0x14, '<I', hierarchy)
        self.write(address + 0x18, '<5f', amount, 0.0, 0.0, 1.0, 0.0)
        self.write(address + 0x2C, '<hH', anim, flags)
        self.live.append(address)
        return address

    def get_association(self, uc):
        self.ret(uc, self.find(self.arg(uc, 1)), 0)

    def add_animation(self, uc):
        group, anim = self.arg(uc, 1), self.arg(uc, 2)
        self.ret(uc, self.create(group, anim, 1.0, 1 | (2 if anim in LOOPED else 0)), 0)

    def blend_animation(self, uc):
        group, anim, delta = self.arg(uc, 1), self.arg(uc, 2), self.arg(uc, 3, '<f')
        address = self.find(anim) or self.create(group, anim, 0.0, 2 if anim in LOOPED else 0)
        self.write(address + 0x1C, '<f', delta)
        flags, = self.read(address + 0x2E, '<H')
        self.write(address + 0x2E, '<H', flags | 1)
        self.ret(uc, address, 0)

    def set_current_time(self, uc):
        self.write(uc.reg_read(UC_X86_REG_ECX) + 0x20, '<f', self.arg(uc, 0, '<f'))
        self.ret(uc, 0, 4)

    def delete(self, uc):
        address = uc.reg_read(UC_X86_REG_ECX)
        kind, function = self.read(address + 0x30, '<II')
        if kind == 2 and function == RESTORE_HEADING_RATE_CB:
            # RestoreHeadingRateCB: ped->m_fHeadingChangeRate = ped->m_pStats->m_fHeadingChangeRate.
            self.write(self.ped + 0x560, '<f', self.read(self.stats + 0x20, '<f')[0])
        self.live.remove(address)
        self.ret(uc, address, 4)

    # --- one frame ----------------------------------------------------------------------
    def run(self, address, until, ecx=None, esi=None, args=()):
        self.uc.mem_write(STACK, struct.pack('<' + 'I' * (len(args) + 1), RETURN, *args))
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        if ecx is not None:
            self.uc.reg_write(UC_X86_REG_ECX, ecx)
        if esi is not None:
            self.uc.reg_write(UC_X86_REG_ESI, esi)
        self.uc.emu_start(address, until, count=5_000_000)
        if self.uc.reg_read(UC_X86_REG_EIP) != until:
            raise RuntimeError(f'{address:x} did not reach {until:x}')

    def frame(self, case, pad, state, associations, goto=None):
        self.case, self.flags = case, case['flags']
        self.top, self.live, self.events = HEAP, [], set()
        self.vtable = self.alloc(struct.pack('<I', DELETE_STUB))
        self.weapon = self.alloc(struct.pack('<7I', 0, 0, 0, 0, 0, 0, 0x200 if self.flags['heavy'] else 0))
        self.hold = 0
        if case['hold'] == 1:
            self.hold = self.alloc(bytes(0x40))
        elif case['hold'] == 2:
            self.hold = self.alloc(bytes(0x38) + struct.pack('<I', 0x7200))
        hier_run, hier_sprint = self.alloc(bytes(0x20)), self.alloc(bytes(0x20))
        self.run_anim = self.alloc(bytes(0x10) + struct.pack('<I', hier_run))
        self.sprint_anim = self.alloc(bytes(0x10) + struct.pack('<I', hier_run if self.flags['runIsSprint'] else hier_sprint))
        task_vtable = self.alloc(struct.pack('<5I', 0, 0, 0, 0, TASK_TYPE_STUB))
        self.active = self.alloc(struct.pack('<I', task_vtable))
        self.stats = self.alloc(bytes(0x20) + struct.pack('<f', case['statsRate']))
        pd = self.alloc(bytes(0x100))
        self.write(pd + 0x14, '<3f', state['mbr'], state['timeCanRun'], state['moveSpeed'])
        self.write(pd + 0x34, '<I', 2 if state['adrenaline'] else 0)
        self.write(pd + 0x3C, '<I', state['adrenalineEnd'])
        self.write(pd + 0x84, '<B', int(state['sprintDisabled']))
        entity = 0
        if case['contact'] is not None:
            entity = self.alloc(bytes(0x40) + struct.pack('<I', case['contact']))
        self.ped = ped = self.alloc(bytes(0x800))
        self.write(ped + 0x18, '<I', 0x7300)  # clump: only passed to stubs
        self.write(ped + 0xBA, '<B', 9)
        self.write(ped + 0xFC, '<I', 0x7400 if self.flags['attached'] else 0)
        self.write(ped + 0x46C, '<II', (0x200 if self.flags['inAir'] else 0) | (0x400 if self.flags['landing'] else 0),
                   int(state['reset']))
        self.write(ped + 0x47C, '<II', self.alloc(bytes(0x200)), pd)
        self.write(ped + 0x4D4, '<i', case['animGroup'])
        # CTaskSimplePlayerOnFoot::ProcessPed sets PEDMOVE_STILL first; the go-to task keeps the state.
        self.write(ped + 0x530, '<ii', case['pedState'], state['moveState'] if goto else 1)
        self.write(ped + 0x558, '<4f', state['cur'], state['aim'], state['rate'], 1.0)
        self.write(ped + 0x568, '<I', entity)
        self.write(ped + 0x598, '<II', 0, self.stats)
        for item in associations:
            address = self.create(item['group'], item['id'], item['amount'], item['flags'])
            self.write(address + 0x1C, '<4f', item['delta'], item['time'], item['speed'], item['step'])
            self.write(self.read(address + 0x14, '<I')[0] + 0x10, '<f', item['total'])
            if item['restore']:
                self.write(address + 0x30, '<III', 2, RESTORE_HEADING_RATE_CB, ped)
        # Globals.
        self.write(PADS, '<24h', *pad['new'])
        self.write(PADS + 0x30, '<24h', *pad['old'])
        self.write(PADS + 0x10A, '<hhh', pad['mode'], 0, pad['disable'])
        self.write(PADS + 0x11A, '<B', int(pad['noDuck']))
        self.write(PADS + 0x11E, '<B', int(pad['noJump']))
        self.write(CAMERA_ACTIVE, '<B', 0)
        self.write(CAMERA_MODE, '<h', case['cameraMode'])
        self.write(CAMERA_ORIENTATION, '<f', case['orientation'])
        self.write(TIME_STEP, '<f', case['timeStep'])
        self.write(TIME_MS, '<I', case['timeMs'])
        self.write(TIME_SCALE, '<I', TIME_SCALE_SENTINEL)
        self.write(PLAYER_IN_FOCUS, '<B', 0)
        self.write(DOES_NOT_GET_TIRED, '<B', int(self.flags['notTired']))
        self.write(ADRENALINE_CHEAT, '<B', int(self.flags['adrenalineCheat']))
        self.write(STAMINA, '<f', case['stamina'])

        task = 0
        if goto:
            self.write(ped + 0x4, '<3f', *goto['position'])
            self.write(ped + 0x44, '<2f', *goto['moveSpeed'])
            self.write(ped + 0x478, '<B', 0x40 if goto['ignore'] else 0)
            task = self.alloc(bytes(0x40))
            self.write(task + 0x8, '<i3ff', goto['moveState'], *goto['target'], goto['radius'])
            self.write(task + 0x1C, '<B', goto['ik'])
            self.write(task + 0x20, '<B', goto['flags'])
            self.write(task + 0x24, '<3f', *goto['last'])
            self.run(GO_TO_POINT, RETURN, ecx=task, args=(ped,))
            goto_done = self.uc.reg_read(UC_X86_REG_EAX) & 0xFF
        else:
            self.run(ZELDA, RETURN, ecx=self.alloc(bytes(0x40)), args=(ped, int(self.flags['avoid'])))
        if case['pedState'] != 0x37:
            self.run(CALCULATE_NEW_VELOCITY, HEADING_END, ecx=ped)
        self.run(ENERGY_START, ENERGY_END, esi=ped)

        after = {
            'moveState': self.read(ped + 0x534, '<i')[0],
            'cur': self.read(ped + 0x558, '<f')[0], 'aim': self.read(ped + 0x55C, '<f')[0],
            'rate': self.read(ped + 0x560, '<f')[0], 'reset': self.read(ped + 0x470, '<I')[0] & 1,
            'mbr': self.read(pd + 0x14, '<f')[0], 'timeCanRun': self.read(pd + 0x18, '<f')[0],
            'moveSpeed': self.read(pd + 0x1C, '<f')[0], 'adrenaline': (self.read(pd + 0x34, '<I')[0] >> 1) & 1,
            'adrenalineEnd': self.read(pd + 0x3C, '<I')[0], 'sprintDisabled': self.read(pd + 0x84, '<B')[0],
        }
        live = []
        for address in self.live:
            group, = self.read(address + 0xE, '<h')
            amount, delta, time, speed, step = self.read(address + 0x18, '<5f')
            anim, flags = self.read(address + 0x2C, '<hH')
            kind, function = self.read(address + 0x30, '<II')
            total, = self.read(self.read(address + 0x14, '<I')[0] + 0x10, '<f')
            live.append({'id': anim, 'group': group, 'amount': amount, 'delta': delta, 'time': time,
                         'speed': speed, 'step': step, 'flags': flags, 'total': total,
                         'restore': int(kind == 2 and function == RESTORE_HEADING_RATE_CB)})
        scale, = self.read(TIME_SCALE, '<I')
        outputs = [int('duck' in self.events), int('clear' in self.events), int('jump' in self.events),
                   int('statsSprint' in self.events), int('statsRun' in self.events),
                   int(scale != TIME_SCALE_SENTINEL),
                   struct.unpack('<f', struct.pack('<I', scale))[0] if scale != TIME_SCALE_SENTINEL else 1.0]
        if goto:
            outputs.append({'done': int(goto_done != 0), 'ik': self.read(task + 0x1C, '<B')[0],
                            'flags': self.read(task + 0x20, '<B')[0], 'last': self.read(task + 0x24, '<3f')})
        return after, live, outputs


def hex3(values):
    return ' '.join(f'{bits(v):08x}' for v in values)


def format_goto_in(g):
    return (f"{g['moveState']} {hex3(g['target'])} {bits(g['radius']):08x} {g['ik']} {g['flags']} {hex3(g['last'])} "
            f"{hex3(g['position'])} {hex3(g['moveSpeed'])} {int(g['ignore'])}")


def format_goto(goto, case, pad, state, associations, after, live, outputs):
    result = outputs[7]
    tail = f"{result['done']} {result['ik']} {result['flags']} {hex3(result['last'])}"
    body = format_case(case, pad, state, associations, after, live, outputs[:7])
    return f"goto {format_goto_in(goto)} {body[5:-1]} {tail}\n"


def random_goto(rng):
    target = [f32(rng.uniform(-20.0, 20.0)), f32(rng.uniform(-20.0, 20.0)), f32(rng.uniform(10.0, 14.0))]
    reach = rng.choice([0.0, 0.2, 0.45, 0.5, 0.55, 1.0, 3.0, rng.uniform(0.0, 12.0)])
    angle = rng.uniform(-math.pi, math.pi)
    position = [f32(target[0] + math.sin(angle) * reach), f32(target[1] + math.cos(angle) * reach),
                f32(target[2] + rng.choice([0.0, 0.0, 1.0, -1.9, 2.0, 2.5, rng.uniform(-4.0, 4.0)]))]
    if rng.random() < 0.05:
        position[0] = target[0]
    if rng.random() < 0.05:
        position[1] = target[1]
    speed = rng.choice([0.0, 0.05, 0.1, 0.15])
    heading = rng.uniform(-math.pi, math.pi)
    last = [f32(position[0] + rng.uniform(-0.3, 0.3)), f32(position[1] + rng.uniform(-0.3, 0.3)), position[2]]
    if rng.random() < 0.2:
        last = [f32(2 * target[0] - position[0]), f32(2 * target[1] - position[1]), position[2]]
    return {'moveState': rng.choice([4, 6, 6, 6, 7]), 'target': target,
            'radius': f32(rng.choice([0.5, 0.5, 0.5, 1.0, rng.uniform(0.1, 3.0)])),
            'ik': rng.choice([0, 0, 0x20]) | rng.randrange(0, 16),
            'flags': rng.choice([1, 1, 1, 0, 9, 8, 2, 0x10, 0x11, 3]),
            'last': last, 'position': position,
            'moveSpeed': [f32(-math.sin(heading) * speed), f32(math.cos(heading) * speed)],
            'ignore': rng.random() < 0.15}


# --- case generation and fixture text ---------------------------------------------------
def format_state(s):
    return (f"{s['moveState']} {bits(s['cur']):08x} {bits(s['aim']):08x} {bits(s['rate']):08x} {int(s['reset'])} "
            f"{bits(s['mbr']):08x} {bits(s['timeCanRun']):08x} {bits(s['moveSpeed']):08x} {int(s['adrenaline'])} "
            f"{s['adrenalineEnd']} {int(s['sprintDisabled'])}")


def format_associations(items):
    text = [str(len(items))]
    for a in items:
        text.append(f"{a['id']} {a['group']} {bits(a['amount']):08x} {bits(a['delta']):08x} {bits(a['time']):08x} "
                    f"{bits(a['speed']):08x} {bits(a['step']):08x} {a['flags']} {bits(a['total']):08x} {a['restore']}")
    return ' '.join(text)


def format_case(case, pad, state, associations, after, live, outputs):
    mask = sum(1 << i for i, name in enumerate(FLAG_NAMES) if case['flags'][name])
    head = (f"case {bits(case['timeStep']):08x} {case['timeMs']} {bits(case['orientation']):08x} {case['cameraMode']} "
            f"{bits(case['statsRate']):08x} {bits(case['stamina']):08x} {case['animGroup']} {case['motionGroup']} "
            f"{case['pedState']} {case['taskType']} {mask:x}")
    pad_text = (f"{pad['mode']} {pad['disable']} {int(pad['noDuck'])} {int(pad['noJump'])} "
                + ' '.join(map(str, pad['new'])) + ' ' + ' '.join(map(str, pad['old'])))
    out_text = ' '.join(map(str, outputs[:6])) + f" {bits(outputs[6]):08x}"
    return (f"{head} {pad_text} {format_state(state)} {format_associations(associations)} = "
            f"{format_state(after)} {format_associations(live)} {out_text}\n")


def controller(rng, stick=None, previous=None):
    values = [0] * 24
    if stick is not None:
        values[0], values[1] = stick
    else:
        values[0] = rng.choice([0, 0, -128, 128, rng.randint(-128, 128)])
        values[1] = rng.choice([0, 0, -128, 128, rng.randint(-128, 128)])
    values[2] = rng.choice([0, 0, 0, rng.randint(-128, 128)])  # right stick X
    for index in (4, 6, 14, 15, 16, 17, 18, 21):  # LS1, RS1, square, triangle, cross, circle, shockL, walk
        values[index] = rng.choice([0, 0, 0, 255])
    return values


def random_case(rng):
    flags = {name: rng.random() < 0.12 for name in FLAG_NAMES}
    flags['canDuck'] = rng.random() < 0.8
    flags['avoid'] = rng.random() < 0.05
    hold, contact = rng.choice([0, 0, 0, 1, 2]), rng.choice([None, None, 0, 4, 12])
    flags['holdWithAnim'] = hold == 2  # TaskHold with an association at +0x38
    flags['untouchedStatic'] = contact == 4  # static (4) and not yet touched (no 8)
    return {
        'flags': flags, 'hold': hold, 'contact': contact,
        'timeStep': f32(rng.choice([1.0, 0.8, 1.6, rng.uniform(0.01, 3.0)])),
        'timeMs': rng.randrange(0, 1 << 20), 'orientation': f32(rng.uniform(-4.0, 4.0)),
        'cameraMode': rng.choice([4, 4, 4, 4, 7, 15, 0x22, 0x2E, 53]),
        'statsRate': f32(rng.choice([15.0, 7.5, 10.0, rng.uniform(1.0, 20.0)])),
        'stamina': f32(rng.choice([0.0, 250.0, 1000.0, rng.uniform(0.0, 1000.0)])),
        'animGroup': rng.choice([0, 54, 55, 118]), 'motionGroup': rng.choice([0x36, 0x37, 0x36, 0x38]),
        'pedState': rng.choice([1, 1, 1, 1, 0x36, 0x37, 0x3F]),
        'taskType': rng.choice([-1, 0x3E8, 0xD3, 0x10F]),
    }


def random_float(rng, choices):
    return f32(rng.choice(choices + [rng.uniform(choices[0] - 1, choices[-1] + 1)]))


def random_state(rng):
    return {
        'moveState': 1, 'cur': f32(rng.uniform(-7.0, 7.0)), 'aim': f32(rng.uniform(-7.0, 7.0)),
        'rate': f32(rng.choice([15.0, 0.0, 7.5])), 'reset': rng.random() < 0.1,
        'mbr': random_float(rng, [0.0, 0.4, 1.0, 2.0, 2.13333344]),
        'timeCanRun': random_float(rng, [-150.0, -1.0, 0.0, 150.0, 3150.0]),
        'moveSpeed': random_float(rng, [0.0, 1.0, 5.0, 10.0]),
        'adrenaline': rng.random() < 0.1, 'adrenalineEnd': rng.randrange(0, 1 << 20),
        'sprintDisabled': rng.random() < 0.1,
    } | heading_edge(rng)


def heading_edge(rng):
    """Sometimes puts the desired heading exactly half a turn from the current one."""
    if rng.random() >= 0.08:
        return {}
    pi = f32(math.pi)
    if rng.random() < 0.5:
        cur = f32(rng.uniform(-3.0, 0.0))
        return {'cur': cur, 'aim': f32(cur + pi)}
    cur = f32(rng.uniform(0.0, 3.0))
    return {'cur': cur, 'aim': f32(cur - pi)}


def random_associations(rng):
    chosen = [anim for anim in MOVE_ANIMS if rng.random() < 0.3]
    items = []
    for anim in chosen:
        total = total_time(anim)
        items.append({'id': anim, 'group': rng.choice([0, 54]),
                      'amount': random_float(rng, [0.0, 0.005, 0.5, 0.8, 1.0]),
                      'delta': random_float(rng, [-8.0, -1.0, 0.0, 1.0, 8.0]),
                      'time': f32(rng.uniform(0.0, total * 1.2)), 'speed': f32(rng.choice([1.0, 0.7, 1.3])),
                      'step': f32(rng.uniform(0.0, 0.05)), 'flags': rng.randrange(0, 8), 'total': total,
                      'restore': int(anim in (RUN_STOP, RUN_STOPR) and rng.random() < 0.5)})
    return items


def advance(items, time_step, state, case):
    """Simple stand-in for the animation update between sequence frames (Python only)."""
    step = f32(time_step * f32(0.02))
    kept = []
    for a in items:
        a = dict(a)
        a['amount'] = f32(min(1.0, max(0.0, f32(a['amount'] + f32(a['delta'] * step)))))
        if a['amount'] <= 0.0 and a['delta'] < 0.0 and a['flags'] & 4:
            if a['restore']:
                state['rate'] = case['statsRate']
            continue
        if a['flags'] & 1:
            a['step'] = f32(a['speed'] * step)
            a['time'] = f32(a['time'] + a['step'])
            if a['time'] >= a['total']:
                if a['flags'] & 2:
                    a['time'] = f32(a['time'] - a['total'])
                else:
                    a['time'] = a['total']
                    a['flags'] &= ~1
        kept.append(a)
    return kept


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--seed', type=int, default=20261109)
    parser.add_argument('--random', type=int, default=4000)
    parser.add_argument('--sequences', type=int, default=40)
    parser.add_argument('--frames', type=int, default=120)
    args = parser.parse_args()
    oracle = Oracle(args.exe)
    rng = random.Random(args.seed)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    lines = 0
    with args.fixture.open('w', newline='\n') as out:
        out.write(f'# player control oracle: exe sha256 {EXE_HASH}, unicorn {UNICORN_VERSION}, seed {args.seed}\n')
        for _ in range(args.random):
            case = random_case(rng)
            pad = {'mode': rng.choice([0, 0, 0, 1, 2, 3, 4]), 'disable': int(rng.random() < 0.05),
                   'noDuck': rng.random() < 0.05, 'noJump': rng.random() < 0.05,
                   'new': controller(rng), 'old': controller(rng)}
            state, associations = random_state(rng), random_associations(rng)
            after, live, outputs = oracle.frame(case, pad, state, associations)
            out.write(format_case(case, pad, state, associations, after, live, outputs))
            lines += 1
        for _ in range(args.sequences):
            case = random_case(rng)
            case['flags'] = {name: False for name in FLAG_NAMES}
            case['flags']['canDuck'] = True
            case.update(pedState=1, cameraMode=4, taskType=0x3E8, hold=0, contact=None)
            stamina = case['stamina']
            state = {'moveState': 1, 'cur': 0.0, 'aim': 0.0, 'rate': case['statsRate'], 'reset': False, 'mbr': 0.0,
                     'timeCanRun': f32(f32(f32(stamina * f32(0.001)) * 3000.0) + 150.0), 'moveSpeed': 0.0,
                     'adrenaline': rng.random() < 0.15, 'adrenalineEnd': 2000, 'sprintDisabled': False}
            associations = [{'id': IDLE, 'group': 0, 'amount': 1.0, 'delta': 0.0, 'time': 0.0, 'speed': 1.0,
                             'step': 0.0, 'flags': 3, 'total': 2.0, 'restore': 0}]
            previous = [0] * 24
            intent = None
            for frame in range(args.frames):
                if frame % 15 == 0:
                    angle = rng.uniform(-math.pi, math.pi)
                    magnitude = rng.choice([0, 0, 64, 128, 128])
                    intent = {'stick': (round(math.sin(angle) * magnitude), round(-math.cos(angle) * magnitude)),
                              'sprint': rng.choice(['none', 'hold', 'tap', 'tap']), 'walk': rng.random() < 0.15,
                              'jump': rng.random() < 0.2}
                    case['orientation'] = f32(rng.uniform(-math.pi, math.pi))
                case['timeStep'] = f32(rng.choice([1.0, 0.8, rng.uniform(0.5, 1.6)]))
                case['timeMs'] += int(case['timeStep'] * 20)
                current = [0] * 24
                current[0], current[1] = intent['stick']
                current[21] = 255 if intent['walk'] else 0
                if intent['sprint'] == 'hold' or (intent['sprint'] == 'tap' and frame % 4 == 0):
                    current[16] = 255
                if intent['jump'] and frame % 15 == 5:
                    current[14] = 255
                pad = {'mode': 0, 'disable': 0, 'noDuck': False, 'noJump': False, 'new': current, 'old': previous}
                after, live, outputs = oracle.frame(case, pad, state, associations)
                out.write(format_case(case, pad, state, associations, after, live, outputs))
                lines += 1
                previous = current
                state = dict(after)
                associations = advance(live, case['timeStep'], state, case)
        # The player sent to a point (CTaskSimpleGoToPoint): single frames, then walks to a door.
        for _ in range(args.random // 2):
            case = random_case(rng)
            case['flags']['duck'] = False  # CTaskSimpleDuck::ControlDuckMove is not ported
            pad = {'mode': rng.choice([0, 0, 0, 1, 2, 3, 4]), 'disable': int(rng.random() < 0.08),
                   'noDuck': rng.random() < 0.05, 'noJump': rng.random() < 0.05,
                   'new': controller(rng), 'old': controller(rng)}
            state, associations = random_state(rng), random_associations(rng)
            state['moveState'] = rng.choice([1, 4, 6, 7])
            goto = random_goto(rng)
            after, live, outputs = oracle.frame(case, pad, state, associations, goto)
            out.write(format_goto(goto, case, pad, state, associations, after, live, outputs))
            lines += 1
        for _ in range(args.sequences):
            case = random_case(rng)
            case['flags'] = {name: False for name in FLAG_NAMES}
            case['flags']['canDuck'] = True
            case.update(pedState=1, cameraMode=4, taskType=0x3E8, hold=0, contact=None)
            state = {'moveState': 1, 'cur': f32(rng.uniform(-math.pi, math.pi)), 'aim': 0.0, 'rate': case['statsRate'],
                     'reset': False, 'mbr': 0.0, 'timeCanRun': 150.0, 'moveSpeed': 0.0, 'adrenaline': False,
                     'adrenalineEnd': 0, 'sprintDisabled': False}
            associations = [{'id': IDLE, 'group': 0, 'amount': 1.0, 'delta': 0.0, 'time': 0.0, 'speed': 1.0,
                             'step': 0.0, 'flags': 3, 'total': 2.0, 'restore': 0}]
            goto = random_goto(rng)
            goto.update(flags=1, ik=0, radius=0.5, moveState=6, ignore=False)
            goto['position'] = [f32(goto['target'][0] + rng.uniform(-8, 8)), f32(goto['target'][1] + rng.uniform(-8, 8)),
                                goto['target'][2]]
            goto['moveSpeed'] = [0.0, 0.0]
            sprint = rng.random() < 0.3
            previous = [0] * 24
            for frame in range(args.frames):
                case['timeStep'] = f32(rng.choice([1.0, 1.6666666, rng.uniform(0.5, 1.7)]))
                case['timeMs'] += int(case['timeStep'] * 20)
                current = [0] * 24
                if sprint and frame % 3 == 0:
                    current[16] = 255
                pad = {'mode': 0, 'disable': 0, 'noDuck': False, 'noJump': False, 'new': current, 'old': previous}
                after, live, outputs = oracle.frame(case, pad, state, associations, goto)
                out.write(format_goto(goto, case, pad, state, associations, after, live, outputs))
                lines += 1
                result = outputs[7]
                previous = current
                state = dict(after)
                associations = advance(live, case['timeStep'], state, case)
                if result['done']:
                    break
                # Python stand-in for the ped's movement: along its heading at the move blend ratio.
                speed = f32(0.06 * min(after['mbr'], 2.0))
                heading = after['cur']
                goto['moveSpeed'] = [f32(-math.sin(heading) * speed), f32(math.cos(heading) * speed)]
                goto['last'] = list(result['last'])
                goto['position'] = [f32(goto['position'][0] + goto['moveSpeed'][0] * case['timeStep']),
                                    f32(goto['position'][1] + goto['moveSpeed'][1] * case['timeStep']),
                                    goto['position'][2]]
                goto['ik'], goto['flags'] = result['ik'], result['flags']
    print(f'player control oracle: {lines} cases -> {args.fixture}')


if __name__ == '__main__':
    main()
