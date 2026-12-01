"""Run the 1.0 US gun task (CTaskSimpleUseGun) and CPedIK's gun pointing in Unicorn.

Usage: python tools/prepare_use_gun_oracle.py <gta_sa.exe> <fixture> [--scenes N] [--ik N]

Run unmodified: CTaskSimpleUseGun's constructor (0x61DE60) and destructor (0x61DF30), ProcessPed (0x62A380), StartAnim
(0x624F30), SetMoveAnim (0x61E3F0), RemoveStanceAnims (0x61E8E0), AimGun (0x61ED10), FireGun
(0x61EB10), SetPedPosition (0x624ED0), MakeAbortable (0x624E30), ControlGun (0x61E040),
ControlGunMove (0x61E0C0), PlayerPassiveControlGun (0x61E0A0), StartCountDown (0x61E160), ClearAnim
(0x61E190), AbortIK
(0x61DFA0) and FinishGunAnimCB (0x61F3A0); CAnimManager::CreateAnimAssocGroups, BlendAnimation,
AddAnimation, RpAnimBlendClumpGetAssociation and RpAnimBlendClumpUpdateAnimations with the
association's own functions; CWeaponInfo::GetWeaponInfo and the loop getters; CCamera::
Find3rdPersonCamTargetVector; CRT pow; in the "ik" cases, CPedIK::PointGunInDirection
(0x5FDC00) with MoveLimb (0x5FDA60, 0x5FDB60), CGeneral::LimitRadianAngle, RtQuatRotate (0x7EB7C0)
and RwV3dNormalize on the tables the RenderWare vector module builds.

The "arm" cases run CTaskSimpleIKPointArm (0x634150, UpdatePointArmInfo 0x634370, CreateIKChain
0x6342F0) with CTaskSimpleIKChain::ProcessPed (0x633C80) and BlendOut (0x633C40), IKChain_c::Init
(0x618370), SetupBones, Update (0x6184B0), MoveBonesToTarget (0x6178B0) and IsFacingTarget
(0x617E60), BoneNode_c (Init, InitLimits, QuatToEuler, EulerToQuat, Limit, CalcWldMat,
BlendKeyframe), RtQuatConvertFromMatrix, RtQuatTransformVectors, RtQuatSetupSlerpCache, the plain
RwMatrixMultiply (0x7F12F0, the only routine the exe installs), the vector module's transforms,
CRT acos and the bone node and chain managers' lists; the hierarchy's matrices, the target entity
and its bone are the case's. The "euler", "limit", "slerp" and "torsoarm" cases call BoneNode_c's
functions and CPedIK::RotateTorsoForArm (0x5FDF90) directly.

The animation blocks hold the stock definitions' clip names with made-up lengths and one root
sequence of two identity keys (the task reads times, blends and flags only), the weapon infos are made up per scene and
written into the table GetWeaponInfo reads, and the ped is a block of memory with the fields the
task reads. Substituted and recorded: the IK chain manager (IsLooking, IsArmPointing,
IsFacingTarget, LookAt, PointArm, AbortPointArm, AbortLookAt), CPedIK::RotateTorsoForArm,
PointGunAtPosition and (in the task scenes) PointGunInDirection, CPed::Say, the bone positions,
CWeapon::Fire, CPed::DoGunFlash, GetWeaponSkill, the duck task and its queries, the pad, the
entity reference bookkeeping and the pistol whip's hit test. The fixture is derived data and
stays in the build directory.
"""
import argparse
from pathlib import Path
import random
import struct

from anim_oracle import FAKE_CLUMP, PED_BONES, f32, fbits, hexf
from prepare_anim_manager_oracle import ANIMATIONS, BLOCKS, GROUPS, NUM_ANIMATIONS, NUM_BLOCKS, NUM_DEFINITIONS, ManagerOracle
from surfaces_handling_oracle import identity
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_FPCW, UC_X86_REG_MXCSR

BASE = 0x6000000
PED, MATRIX, PDATA, INTEL, TASK, TARGET, TMATRIX, PAD, DUCK, HIER, MATS, NODE1, NODE16, KEYFRAME, SCRATCH, VEC = (
    BASE, BASE + 0x1000, BASE + 0x1100, BASE + 0x1200, BASE + 0x1300, BASE + 0x2000, BASE + 0x2800, BASE + 0x2900,
    BASE + 0x2A00, BASE + 0x2B00, BASE + 0x3000, BASE + 0x4000, BASE + 0x4040, BASE + 0x4080, BASE + 0x4100,
    BASE + 0x4200)
MALLOC = BASE + 0x5000
WEAPON_INFO = 0xC8AAB8
TIME_STEP = 0xB7CB5C
CAMERA, ASPECT, MULT_Y, MULT_X = 0xB6F028, 0xC3EFA4, 0xB6EC10, 0xB6EC14
WHIP_GROUP, WHIP_TIME = 0xC17730, 0xC17738
VECTOR_OPEN = 0x7EDE90
CTOR, PROCESS, SET_POSITION, MAKE_ABORTABLE, CONTROL, CONTROL_MOVE, PASSIVE, CLEAR_ANIM, ABORT_IK = (
    0x61DE60, 0x62A380, 0x624ED0, 0x624E30, 0x61E040, 0x61E0C0, 0x61E0A0, 0x61E190, 0x61DFA0)
POINT_GUN = 0x5FDC00
DTOR = 0x61DF30
COUNT_DOWN = 0x61E160
CALLBACKS = {0: 'none', 0x4D1390: 'none', 0x61F3A0: 'gun'}
# Blocks the scenes use: the ped block and the weapon groups' (definitions 11..31).
WEAPON_GROUPS = [11, 13, 14, 15, 16, 18, 19, 21, 23, 25, 27, 29, 30, 31]
GROUP_SIZE = {}

# (bytes the callee pops, handler name)
STUBS = {
    0x6181A0: 4, 0x6182B0: 8, 0x618330: 8, 0x618970: 0x2C, 0x618B60: 0x24, 0x6182F0: 0xC, 0x618280: 8,
    0x5FDF90: 4, 0x5FDE20: 8, 0x5EFFE0: 0x18, 0x5E4280: 0xC, 0x5E01C0: 0xC, 0x742300: 0x18, 0x5DF340: 8,
    0x6010A0: 4, 0x61C3D0: 0, 0x61C420: 0, 0x6924B0: 0, 0x609560: 0, 0x53FD30: 0, 0x53FC90: 0, 0x5E6580: 0,
    0x571A00: 4, 0x571B70: 4, 0x59C890: 0, 0x61C470: 0xC, 0x6240B0: 8, 0x61C530: 0,
    0x734A40: 0, 0x7C51A0: 0, 0x7F2A50: 0, 0x7F2A20: 0, 0x7C5120: 0, MALLOC: 0, 0x821195: 0,
}
# The arm's IK chain (IKChain_c, BoneNode_c, CTaskSimpleIKChain / CTaskSimpleIKPointArm).
ARM_TASK, ARM_ENTITY, ARM_OBJECT, ARM_FRAME = BASE + 0x6000, BASE + 0x6100, BASE + 0x6800, BASE + 0x6900
BONE_NODE_MANAGER, IK_CHAIN_MANAGER = 0xC10820, 0xC15448
TIME_MS = 0xB7CB84
ARM_CTOR, ARM_PROCESS, ARM_UPDATE_INFO, ARM_BLEND_OUT, CHAIN_UPDATE, CHAIN_FACING = (
    0x634150, 0x633C80, 0x634370, 0x633C40, 0x6184B0, 0x617E60)
BONE_IDS = [bone for bone, _ in PED_BONES]


def signed(value, width):
    return value - (1 << width) if value >> (width - 1) else value


class GunOracle(ManagerOracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.uc.mem_map(BASE, 0x10000)
        self.uc.mem_write(MALLOC, b'\xc3')
        self.env = {}
        self.calls = []
        self.task_scene = True
        for address in STUBS:
            hook = self.uc.hook_add(UC_HOOK_CODE, self.stub, begin=address, end=address)
            if address == 0x5FDF90:
                self.torso_arm_hook = hook
        self.point_gun_hook = self.uc.hook_add(UC_HOOK_CODE, self.point_gun, begin=POINT_GUN, end=POINT_GUN)
        # The CRT start-up sets these on SSE2 machines (0x828A3B): pow takes its SSE2 path.
        self.write(0xC9C400, '<II', 1, 1)
        engine, = self.read(0xC97B24, '<I')
        self.write(engine + 0x134, '<I', MALLOC)
        # _rwMatrixOpen (0x7F1741): the matrix module's multiply is the plain routine (the only one the exe sets).
        self.write(engine + self.read(0xC979BC, '<I')[0] + 8, '<I', 0x7F12F0)
        self.write(0x20F0000, '<III', 0x3000000, engine, 0x200)
        self.uc.reg_write(UC_X86_REG_ESP, 0x20F0000)
        # The vector module's tables are built by its plugin constructor in RwEngineStart
        # (0x7F2E70), after the Direct3D device exists (created without FPU_PRESERVE): FPCW 0x7F.
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        self.uc.emu_start(VECTOR_OPEN, 0x3000000, count=2000000)

    def call(self, address, *args, this=0):
        self.uc.reg_write(UC_X86_REG_MXCSR, 0x1F80)
        return super().call(address, *args, this=this)

    def vec(self, address):
        return self.read(address, '<3f')

    def hexvec(self, address):
        return ','.join('%08x' % v for v in self.read(address, '<3I'))

    def who(self, address):
        return {0: 'none', PED: 'self', TARGET: 'target'}.get(address, 'other')

    def point_gun(self, uc, address, size, user):
        if not self.task_scene:
            return
        sp = uc.reg_read(UC_X86_REG_ESP)
        heading, pitch, flag, blend = self.read(sp + 4, '<4I')
        self.calls.append('pointdir:%08x:%08x:%d:%08x' % (heading, pitch, flag & 0xFF, blend))
        ret, = self.read(sp, '<I')
        uc.reg_write(UC_X86_REG_EAX, 1)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + 0x10)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def stub(self, uc, address, size, user):
        e = self.env
        sp = uc.reg_read(UC_X86_REG_ESP)
        this = uc.reg_read(UC_X86_REG_ECX)
        arg = lambda i: self.read(sp + 4 + 4 * i, '<I')[0]
        result = 0
        if address == 0x6181A0:
            result = e['looking']
        elif address == 0x6182B0:
            result = e['arm'][arg(0)]
        elif address == 0x618330:
            result = e['facing']
            self.calls.append('facing:%d' % arg(1))
        elif address == 0x618970:
            position = arg(5)
            self.calls.append('lookat:%s:%d:%s' % (self.who(arg(2)), signed(arg(4), 32),
                                                   self.hexvec(position) if position else '-'))
        elif address == 0x618B60:
            position = arg(5)
            self.calls.append('pointarm:%d:%s:%d:%s:%08x:%d' % (arg(1), self.who(arg(3)), signed(arg(4), 32),
                                                                self.hexvec(position) if position else '-', arg(6), arg(7)))
        elif address == 0x6182F0:
            self.calls.append('abortarm:%d:%d' % (arg(0), arg(2)))
        elif address == 0x618280:
            self.calls.append('abortlook:%d' % arg(1))
        elif address == 0x5FDF90:
            self.calls.append('torsoarm:%s' % self.hexvec(arg(0)))
        elif address == 0x5FDE20:
            self.calls.append('pointat:%s:%08x' % (self.hexvec(arg(0)), arg(1)))
        elif address == 0x5EFFE0:
            self.calls.append('say:%d' % arg(0))
        elif address == 0x5E4280:
            self.write(arg(0), '<3f', *(e['hand'] if this == PED else e['targetBone']))
            self.calls.append('bone:%s:%d' % (self.who(this), arg(1)))
        elif address == 0x5E01C0:
            base = e['hand'] if this == PED else e['targetBone']
            v = self.vec(arg(0))
            self.write(arg(0), '<3f', *[f32(a + b) for a, b in zip(v, base)])
            self.calls.append('tbone:%s:%d' % (self.who(this), arg(1)))
        elif address == 0x742300:
            position = arg(4)
            self.calls.append('fire:%s:%s:%s:%s' % (self.hexvec(arg(1)), self.hexvec(arg(2)), self.who(arg(3)),
                                                    self.hexvec(position) if position else '-'))
            active = self.read(PED + 0x718, '<b')[0]
            self.write(PED + 0x5A4 + 0x1C * active, '<I', e['fireState'])
            result = 1
        elif address == 0x5DF340:
            self.calls.append('flash:%d:%d' % (arg(0), arg(1) & 0xFF))
        elif address == 0x6010A0:
            result = DUCK if e['duckTask'] else 0
        elif address == 0x61C3D0:
            result = e['duckInUse']
        elif address == 0x61C420:
            result = e['duckStop']
        elif address == 0x6924B0:
            self.calls.append('duckstop')
        elif address == 0x609560:
            result = PAD if e['pad'] else 0
        elif address == 0x53FD30:
            result = e['walkUpDown'] & 0xFFFF
        elif address == 0x53FC90:
            result = e['walkLeftRight'] & 0xFFFF
        elif address == 0x5E6580:
            result = e['skill']
        elif address == 0x59C890:
            result = arg(0)
        elif address == 0x6240B0:
            self.calls.append('whip:%d' % ((self.read(PED + 0x46C, '<I')[0] >> 26) & 1))
        elif address == 0x7C51A0:
            bone = signed(arg(1), 32)
            result = BONE_IDS.index(bone) if bone in BONE_IDS else 0
        elif address == 0x821195:
            result = self.alloc(arg(0))
        elif address == 0x734A40:
            result = HIER
        elif address == 0x7F2A50:
            result = SCRATCH
        elif address == 0x7C5120:
            result = MATS
        elif address == MALLOC:
            result = self.alloc(arg(0))
            ret, = self.read(sp, '<I')
            uc.reg_write(UC_X86_REG_EAX, result)
            uc.reg_write(UC_X86_REG_ESP, sp + 4)
            uc.reg_write(UC_X86_REG_EIP, ret)
            return
        ret, = self.read(sp, '<I')
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + STUBS[address])
        uc.reg_write(UC_X86_REG_EIP, ret)

    # --- animation blocks without keys ------------------------------------------------------

    def setup_blocks(self, rng, emit):
        count, = self.read(NUM_DEFINITIONS, '<I')
        definitions = [self.definition(i) for i in range(count)]
        names = ['ped']
        for group in WEAPON_GROUPS:
            block = definitions[group][1]
            if block.lower() not in [n.lower() for n in names]:
                names.append(block)
        first = 0
        for index, name in enumerate(names):
            clips = []
            for _, block, _, anim_names, _ in definitions:
                if block.lower() != name.lower():
                    continue
                for clip in anim_names:
                    if clip and clip.upper() not in [c.upper() for c in clips]:
                        clips.append(clip)
            totals = [f32(getattr(self, 'clip_times', {}).get((name, clip), rng.uniform(0.4, 2.4))) for clip in clips]
            emit('block', index, name, len(clips), *['%s:%s' % (c, hexf(t)) for c, t in zip(clips, totals)])
            for k, (clip, total) in enumerate(zip(clips, totals)):
                slot = ANIMATIONS + 0x18 * (first + k)
                key = self.call(0x53CF30, self.string(clip))
                # One root sequence of two identity keys: the root frame's update needs a node.
                keys = [{'q': [0.0, 0.0, 0.0, 1.0], 'time': 0.0}, {'q': [0.0, 0.0, 0.0, 1.0], 'time': total}]
                hier = self.hierarchy([{'boneId': 0, 'name': 'Root', 'translation': False, 'keys': keys}], False)
                self.uc.mem_write(slot, bytes(self.uc.mem_read(hier, 0x18)))
                self.write(slot, '<I', key)
                self.write(slot + 0xA, '<BB', 0, 0)
                self.write(slot + 0xC, '<i', index)
                if self.read(slot + 0x10, '<f')[0] != total:
                    raise ValueError('total time differs')
            base = BLOCKS + 0x20 * index
            self.uc.mem_write(base, name.encode('ascii')[:15].ljust(16, b'\0'))
            self.write(base + 0x10, '<BxhiiI', 1, 0, first, len(clips), 0)
            first += len(clips)
        self.write(NUM_BLOCKS, '<I', len(names))
        self.write(NUM_ANIMATIONS, '<I', first)
        groups = self.alloc(0x14 * count)
        for i in range(count):
            self.write(groups + 0x14 * i, '<IIIIi', 0, 0, 0, 0, -1)
        self.write(GROUPS, '<I', groups)
        self.new_clump()  # the static associations bind to the model's clump
        self.call(0x4D3CC0)
        for group in WEAPON_GROUPS:
            GROUP_SIZE[group] = len(definitions[group][3])

    # --- the scene's ped, weapon infos and task ---------------------------------------------

    def new_clump(self):
        self.clump([(bone, (0.0, 0.0, 0.0)) for bone, _ in PED_BONES], 8, True)

    def write_info(self, type_, skill, info):
        index = type_ + {0: 0x19, 1: 0, 2: 0x24, 3: 0x2F}[skill]
        address = WEAPON_INFO + 0x70 * index
        self.uc.mem_write(address, bytes(0x70))
        self.write(address, '<I', info['fire'])
        self.write(address + 0x18, '<Ii', info['flags'], info['group'])
        self.write(address + 0x24, '<3f', *info['offset'])
        self.write(address + 0x3C, '<f', info['moveSpeed'])
        self.write(address + 0x40, '<7f', *info['loops'])
        return address

    def setup_ped(self, s):
        self.uc.mem_write(BASE, bytes(0x5000))
        w = self.write
        w(PED + 0x14, '<I', MATRIX)
        for i, row in enumerate(s['matrix']):
            w(MATRIX + 0x10 * i, '<3f', *row)
        w(PED + 0x18, '<I', FAKE_CLUMP)
        w(PED + 0x36, '<B', 3)
        w(PED + 0x47C, '<I', INTEL)
        w(PED + 0x480, '<I', PDATA if s['playerData'] else 0)
        w(PED + 0x4D4, '<i', s['animGroup'])
        w(PED + 0x50C, '<I', PED)
        w(PED + 0x534, '<II', 1, 1)
        w(PED + 0x598, '<I', s['pedType'])
        w(PED + 0x73C, '<f', s['lookDirection'])
        for slot, (type_, _) in enumerate(s['weapons']):
            w(PED + 0x5A0 + 0x1C * slot, '<I', type_)
        w(PDATA + 0x14, '<f', s['moveBlend'])
        w(PDATA + 0x2C, '<f', s['counter'])
        w(PDATA + 0x54, '<f', s['lookPitch'])
        w(PDATA + 0x70, '<i', s['targetBoneId'])
        w(PDATA + 0x74, '<3f', *s['targetBoneOffset'])
        w(TARGET + 0x36, '<B', 3 if s['targetKind'] == 1 else 4)
        w(TARGET + 0x14, '<I', TMATRIX if s['targetMatrix'] else 0)
        w(TMATRIX + 0x30, '<3f', *s['targetPosition'])
        w(TARGET + 4, '<3f', *s['targetPosition'])
        w(TARGET + 0x540, '<f', s['targetHealth'])
        # TheCamera: Cams[0] is the active camera.
        w(CAMERA + 0x59, '<B', 0)
        w(CAMERA + 0x174 + 0xB4, '<f', s['fov'])
        w(CAMERA + 0x174 + 0x190, '<3f', *s['front'])
        w(CAMERA + 0x174 + 0x19C, '<3f', *s['source'])
        w(CAMERA + 0x174 + 0x1B4, '<3f', *s['up'])
        w(ASPECT, '<f', s['aspect'])
        w(MULT_X, '<f', f32(0.53))
        w(MULT_Y, '<f', f32(0.4))
        w(WHIP_GROUP, '<i', 45)
        w(WHIP_TIME, '<2f', *s['whipTime'])

    def apply_env(self, e):
        w = self.write
        flags0, = self.read(PED + 0x46C, '<I')
        w(PED + 0x46C, '<I', (flags0 & ~0x4000000) | (0x4000000 if e['ducking'] else 0))
        flags2, = self.read(PED + 0x474, '<I')
        w(PED + 0x474, '<I', (flags2 & ~0x70400) | e['flags2'])
        w(PED + 0x718, '<b', e['slot'])
        w(PED + 0x5A4 + 0x1C * e['slot'], '<I', e['weaponState'])
        w(PED + 0x558, '<f', e['rotation'])
        w(PDATA + 0x20, '<b', e['chosen'])
        flags, = self.read(PDATA + 0x34, '<I')
        w(PDATA + 0x34, '<I', (flags & ~8) | (8 if e['freeAim'] else 0))
        w(CAMERA + 0x174 + 0xC, '<H', e['camMode'])
        w(TIME_STEP, '<f', e['timeStep'])

    def associations_out(self):
        listed = self.associations()
        lines = []
        for index, a in enumerate(listed):
            blend, delta, time, speed, step = self.read(a + 0x18, '<5I')
            anim_id, flags = self.read(a + 0x2C, '<hH')
            group, = self.read(a + 0xE, '<h')
            kind, function = self.read(a + 0x30, '<iI')
            lines.append('as %d %d %d %d %08x %08x %08x %08x %08x %d %s' % (
                index, anim_id, group, flags, blend, delta, time, speed, step, kind, CALLBACKS.get(function, 'other')))
        return listed, lines

    def state(self, infos, listed):
        t = TASK
        finished, control, move, fired, los, firing, skip, nxt, last = self.read(t + 8, '<7B2b')
        mx, my = self.read(t + 0x14, '<2I')
        target, = self.read(t + 0x1C, '<I')
        anim, info = self.read(t + 0x2C, '<2I')
        burst, shots, count, arm, look, immediate = self.read(t + 0x34, '<Hh4B')
        ref = listed.index(anim) if anim in listed else (-1 if anim == 0 else -2)
        st = 'st %d %d %d %d %d %d %d %d %d %08x %08x %s %s %d %d %d %d %d %d %d %d' % (
            finished, control, move, fired, los, firing, skip, nxt, last, mx, my, self.who(target),
            self.hexvec(t + 0x20), ref, infos.get(info, -2) if info else -1, burst, shots, count, arm, look, immediate)
        flags0, flags1, flags2 = self.read(PED + 0x46C, '<3I')
        ik, = self.read(PED + 0x528, '<I')
        move_state, swim = self.read(PED + 0x534, '<2I')
        rotation, aiming = self.read(PED + 0x558, '<2I')
        blend, = self.read(PDATA + 0x14, '<I')
        counter, = self.read(PDATA + 0x2C, '<I')
        active = self.read(PED + 0x718, '<b')[0]
        weapon_state, = self.read(PED + 0x5A4 + 0x1C * active, '<I')
        pd = 'pd %08x %08x %08x %d %d %08x %08x %08x %08x %d' % (
            flags0 & 0x4000000, flags2 & 0x78400, ik, move_state, swim, rotation, aiming, blend, counter, weapon_state)
        return st, pd


def unit(rng):
    v = [rng.uniform(-1, 1) for _ in range(3)]
    n = sum(x * x for x in v) ** 0.5 or 1
    return [f32(x / n) for x in v]


def make_info(rng, group):
    size = GROUP_SIZE[group]
    flags = 0
    for bit, chance in ((0x1, 0.8), (0x2, 0.45), (0x4, 0.05), (0x10, 0.4), (0x20, 0.4), (0x400, 0.3), (0x800, 0.25),
                        (0x1000, 0.6), (0x4000, 0.3), (0x40000, 0.2)):
        if rng.random() < chance:
            flags |= bit
    if size >= 2 and rng.random() < 0.6:
        flags |= 0x2000
    start = rng.uniform(0.05, 0.6)
    end = start + rng.uniform(0.1, 0.9)
    fire = rng.uniform(start, end)
    start2 = rng.uniform(0.05, 0.6)
    end2 = start2 + rng.uniform(0.1, 0.9)
    fire2 = rng.uniform(start2, end2)
    if rng.random() < 0.03:
        flags |= 0x100  # a thrown weapon: the task ends at once
    return {'fire': rng.choice([1, 1, 1, 3] if rng.random() < 0.97 else [0]), 'flags': flags, 'group': group,
            'offset': [f32(rng.uniform(-0.1, 0.6)), f32(rng.uniform(-0.1, 0.2)), f32(rng.uniform(-0.1, 0.3))],
            'moveSpeed': f32(rng.uniform(0.5, 1.5)),
            'loops': [f32(v) for v in (start, end, fire, start2, end2, fire2, rng.uniform(0.0, end + 0.2))]}


def make_scene(rng):
    weapons = []
    types = rng.sample([22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 37, 38, 41], 2)
    for type_ in types:
        weapons.append((type_, make_info(rng, rng.choice(WEAPON_GROUPS))))
    player = rng.random() < 0.8
    forward = unit(rng)
    kind = rng.choice([0, 0, 0, 1, 1, 2])
    position = [rng.uniform(-30, 30), rng.uniform(-30, 30), rng.uniform(0, 10)]
    return {
        'weapons': weapons, 'skill': rng.choice([1, 1, 0, 2]) if types[0] <= 32 and types[1] <= 32 else 1,
        'pedType': rng.choice([0, 0, 0, 1]) if player else rng.choice([4, 6, 7, 9, 15, 16, 20]),
        'playerData': player, 'animGroup': rng.choice([54, 54, 0, 0x39]),
        'lookDirection': f32(rng.uniform(-3.1, 3.1)), 'lookPitch': f32(rng.uniform(-0.8, 0.8)),
        'moveBlend': f32(rng.uniform(0, 2)), 'counter': f32(rng.choice([0.0, 0.0, rng.uniform(0, 20)])),
        'matrix': [unit(rng), forward, unit(rng), [f32(v) for v in position]],
        'targetKind': kind, 'targetMatrix': rng.random() < 0.5,
        'targetPosition': [f32(position[0] + rng.uniform(-8, 8)), f32(position[1] + rng.uniform(-8, 8)),
                           f32(position[2] + rng.uniform(-2, 2))],
        'targetHealth': f32(rng.choice([100.0, 100.0, 0.0, -5.0, 3.0])),
        'targetBoneId': rng.choice([3, 5, 2]), 'targetBoneOffset': [f32(rng.uniform(-0.2, 0.2)) for _ in range(3)],
        'targetBone': [f32(position[0] + rng.uniform(-8, 8)), f32(position[1] + rng.uniform(-8, 8)),
                       f32(position[2] + rng.uniform(-2, 2))],
        'taskPosition': [0.0, 0.0, 0.0] if rng.random() < 0.7 else
                        [f32(rng.choice([0.0, position[0] + rng.uniform(-8, 8)])),
                         f32(rng.choice([0.0, position[1] + rng.uniform(-8, 8)])), f32(position[2])],
        'hand': [f32(position[0] + rng.uniform(-1, 1)), f32(position[1] + rng.uniform(-1, 1)), f32(position[2] + 0.4)],
        'command': rng.choice([1, 1, 2, 2, 3, 4, 0, 5]), 'burst': rng.choice([1, 2, 3, 5]),
        'immediate': rng.random() < 0.3,
        'fov': f32(rng.choice([70.0, 50.0, rng.uniform(30, 80)])), 'front': unit(rng), 'up': unit(rng),
        'source': [f32(position[0] + rng.uniform(-4, 4)), f32(position[1] + rng.uniform(-4, 4)), f32(position[2] + 1)],
        'aspect': f32(rng.choice([4 / 3, 16 / 9])),
        'whipTime': [f32(rng.uniform(0.1, 0.6)), f32(rng.uniform(0.1, 0.6))],
    }


def can_reload(info, ducking):
    size = GROUP_SIZE[info['group']]
    return size >= (4 if ducking and info['flags'] & 0x2000 else 3)


def run_scene(o, rng, number, emit):
    s = make_scene(rng)
    o.new_clump()
    o.setup_ped(s)
    infos = {}
    for slot, (type_, info) in enumerate(s['weapons']):
        infos[o.write_info(type_, s['skill'], info)] = slot
        emit('winfo', slot, type_, s['skill'], info['fire'], info['flags'], info['group'],
             *[hexf(v) for v in info['offset']], hexf(info['moveSpeed']), *[hexf(v) for v in info['loops']])
    emit('scene', number, s['pedType'], int(s['playerData']), s['animGroup'], hexf(s['lookDirection']),
         hexf(s['lookPitch']), hexf(s['moveBlend']), hexf(s['counter']),
         *[hexf(v) for row in s['matrix'] for v in row])
    emit('target', s['targetKind'], hexf(s['targetHealth']), *[hexf(v) for v in s['targetPosition']],
         s['targetBoneId'], *[hexf(v) for v in s['targetBoneOffset']], *[hexf(v) for v in s['targetBone']],
         *[hexf(v) for v in s['hand']])
    emit('camera', hexf(s['fov']), hexf(s['aspect']), *[hexf(v) for v in s['front'] + s['up'] + s['source']],
         hexf(s['whipTime'][0]), hexf(s['whipTime'][1]))
    env = {'ducking': 0, 'flags2': 0x400, 'slot': 0, 'weaponState': 0, 'rotation': f32(rng.uniform(-3.1, 3.1)),
           'chosen': 0, 'freeAim': 1, 'camMode': 0x35, 'timeStep': f32(50 / 30), 'looking': 0, 'arm': [0, 0],
           'facing': 1, 'duckTask': 1, 'duckInUse': 0, 'duckStop': 0, 'pad': 1, 'walkUpDown': 0, 'walkLeftRight': 0,
           'skill': s['skill'], 'fireState': 1, 'hand': s['hand'], 'targetBone': s['targetBone']}
    o.env = env
    o.apply_env(env)
    target = TARGET if s['targetKind'] else 0

    def new_task(first):
        position = s['taskPosition'] if first or rng.random() < 0.7 else [0.0, 0.0, 0.0]
        command = s['command'] if first else rng.choice([1, 1, 1, 2, 2, 3, 4, 5])
        burst, immediate = rng.choice([1, 2, 3, 5]), int(rng.random() < 0.3)
        if not first:
            o.call(DTOR, this=TASK)
        emit('task', *[hexf(v) for v in position], command, burst, immediate)
        o.call(CTOR, target, *[fbits(v) for v in position], command, burst, immediate, this=TASK)

    new_task(True)

    def step(name, *args):
        o.apply_env(env)
        emit('env', env['ducking'], env['flags2'], env['slot'], env['weaponState'], hexf(env['rotation']),
             env['chosen'], env['freeAim'], env['camMode'], hexf(env['timeStep']), env['looking'], env['arm'][0],
             env['arm'][1], env['facing'], env['duckTask'], env['duckInUse'], env['duckStop'], env['pad'],
             env['walkUpDown'], env['walkLeftRight'], env['fireState'])
        o.calls = []
        result = 0
        if name == 'update':
            o.update(f32(env['timeStep'] * f32(0.02)), True)
        elif name == 'process':
            result = o.call(PROCESS, PED, this=TASK) & 0xFF
        elif name == 'setpos':
            o.call(SET_POSITION, PED, this=TASK)
        elif name == 'control':
            o.call(CONTROL, PED, TARGET if args[1] else 0, args[0], this=TASK)
        elif name == 'move':
            o.write(VEC, '<2f', *args)
            o.call(CONTROL_MOVE, VEC, this=TASK)
        elif name == 'passive':
            result = o.call(PASSIVE, this=TASK) & 0xFF
        elif name == 'abort':
            result = o.call(MAKE_ABORTABLE, PED, args[0], 0, this=TASK) & 0xFF
        elif name == 'clear':
            o.call(CLEAR_ANIM, PED, this=TASK)
        elif name == 'countdown':
            o.call(COUNT_DOWN, args[0], args[1], this=TASK)
        emit('op', name, *[hexf(a) if isinstance(a, float) else a for a in args])
        listed, lines = o.associations_out()
        st, pd = o.state(infos, listed)
        emit(st, result)
        emit(pd)
        for line in lines:
            emit(line)
        emit('calls', '|'.join(o.calls) or '-')
        emit('end')
        return result

    frames = rng.randrange(60, 200)
    mode, left = 'aim', 0
    strafe = [0, 0.0, 0.0]
    frame = 0
    while frame < frames:
        frame += 1
        info = s['weapons'][env['slot']][1]
        if left <= 0:
            mode = rng.choice(['aim', 'aim', 'aim', 'fire', 'fire', 'fire', 'fire', 'fire', 'burst', 'burst', 'reload',
                               'reload', 'idle', 'passive', 'end', 'leisure', 'whip', 'whip', 'none'])
            left = rng.randrange(2, 40)
        left -= 1
        # The frame's environment.
        if rng.random() < 0.04:
            env['ducking'] ^= 1
        if rng.random() < 0.08:
            env['flags2'] = 0x400 | rng.choice([0, 0, 0, 0x10000, 0x20000, 0x40000, 0x30000, 0x50000])
        if rng.random() < 0.02:
            env['flags2'] &= ~0x400
        if rng.random() < 0.1:
            env['weaponState'] = rng.choice([0, 0, 0, 1, 2, 2, 3])
        if rng.random() < 0.02:
            env['slot'] ^= 1
        if rng.random() < 0.02:
            env['chosen'] ^= 1
        elif rng.random() < 0.3:
            env['chosen'] = env['slot']
        if rng.random() < 0.3:
            env['rotation'] = f32(rng.uniform(-3.1, 3.1))
        if rng.random() < 0.05:
            env['freeAim'] ^= 1
        if rng.random() < 0.05:
            env['camMode'] = rng.choice([0x35, 0x35, 0x41, 4])
        env['timeStep'] = f32(rng.choice([50 / 30, 50 / 30, 50 / 60, rng.uniform(0.3, 3.0)]))
        env['looking'] = int(rng.random() < 0.8)
        env['arm'] = [int(rng.random() < 0.8), int(rng.random() < 0.6)]
        env['facing'] = int(rng.random() < 0.7)
        env['duckTask'] = int(rng.random() < 0.9)
        env['duckInUse'] = int(rng.random() < 0.1)
        env['duckStop'] = int(rng.random() < 0.1)
        env['pad'] = int(rng.random() < 0.9)
        if rng.random() < 0.2:
            env['walkUpDown'] = rng.choice([0, 0, 128, -128, 50, -50, 51, -51, 20])
            env['walkLeftRight'] = rng.choice([0, 0, 128, -128, 50, -50, 51, -51, 20])
        env['fireState'] = rng.choice([1, 1, 1, 0, 2])
        step('update')
        held, = o.read(TASK + 0x30, '<I')
        reload_ok = can_reload(s['weapons'][infos[held] if held else env['slot']][1], env['ducking'])
        retarget = int(s['targetKind'] != 0 and rng.random() < 0.9)
        if mode == 'aim':
            step('control', 1, retarget)
        elif mode == 'fire':
            step('control', 2, retarget)
        elif mode == 'burst':
            step('control', 3, retarget)
        elif mode == 'reload' and reload_ok:
            step('control', 4 if left % 5 == 0 else 1, retarget)
        elif mode == 'passive':
            step('passive')
        elif mode == 'end':
            step('control', 7, retarget)
        elif mode == 'leisure':
            step('control', 6, retarget)
        elif mode == 'whip' and left % 3 == 0:
            step('control', 5, retarget)
        if strafe[0] > 0:
            strafe[0] -= 1
            step('move', strafe[1], strafe[2])
        elif rng.random() < 0.3:
            step('move', f32(rng.choice([0.0, 1.0, -1.0, rng.uniform(-1, 1)])),
                 f32(rng.choice([0.0, 1.0, -1.0, rng.uniform(-1, 1)])))
        elif rng.random() < 0.05:
            strafe[:] = [rng.randrange(5, 25), f32(rng.choice([1.0, -1.0, 0.0, 0.8])), f32(rng.choice([1.0, -1.0, 0.0]))]
        if rng.random() < 0.02:
            step('countdown', rng.choice([0, 1, 2, 5, 200]), rng.choice([0, 1]))
        if rng.random() < 0.01:
            step('clear')
        if rng.random() < 0.01:
            step('abort', rng.choice([0, 1, 2]))
        # A reload the group cannot play would index past the group: the exe reads garbage.
        nxt, last = o.read(TASK + 0xF, '<2b')
        held, = o.read(TASK + 0x30, '<I')  # the task keeps the info it started with
        own = s['weapons'][infos[held] if held else env['slot']][1]
        if nxt == 4 and not can_reload(own, env['ducking']):
            o.write(TASK + 0xF, '<b', 1)
            emit('fixnext', 1)
        done = step('process')
        if done:
            new_task(False)  # the task manager deletes a finished task; the player starts another
            continue
        step('setpos')
    emit('endscene')


def ik_cases(o, rng, count, emit):
    o.task_scene = False
    for _ in range(count):
        o.uc.mem_write(BASE, bytes(0x5000))
        yaw, pitch = f32(rng.uniform(-1, 1)), f32(rng.uniform(-1.1, 1.1))
        flags = rng.choice([0, 1, 2, 3, 0x14, 0x1F])
        rotation = f32(rng.uniform(-3.2, 3.2))
        heading = f32(rng.choice([rotation, rotation + rng.uniform(-1.2, 1.2), rng.uniform(-7, 7)]))
        want = f32(rng.choice([0.0, rng.uniform(-1.2, 1.2), pitch]))
        blend = f32(rng.choice([-1.0, 1.0, 0.95, 0.9, rng.uniform(0, 1), rng.uniform(0, 1)]))
        flag = int(rng.random() < 0.2)
        at = unit(rng)
        q = unit(rng) + [0.0]
        w = rng.uniform(-1, 1)
        q = [f32(v * (1 - w * w) ** 0.5) for v in q[:3]] + [f32(w)]
        o.write(PED + 0x50C, '<I3f', PED, yaw, pitch, 0.0)
        o.write(PED + 0x528, '<I', flags)
        o.write(PED + 0x558, '<f', rotation)
        o.write(PED + 0x18, '<I', FAKE_CLUMP)
        o.write(PED + 0x48C, '<I', NODE1)
        o.write(PED + 0x4C8, '<I', NODE16)
        o.write(NODE1 + 0x10, '<I', KEYFRAME)
        o.write(KEYFRAME, '<4f', *q)
        o.write(MATS + 0x80 + 0x20, '<3f', *at)
        result = o.call(POINT_GUN, fbits(heading), fbits(want), flag, fbits(blend), this=PED + 0x50C) & 0xFF
        out_yaw, out_pitch = o.read(PED + 0x510, '<2I')
        out_flags, = o.read(PED + 0x528, '<I')
        flags1, = o.read(PED + 0x470, '<I')
        emit('ik', hexf(yaw), hexf(pitch), flags, hexf(rotation), hexf(heading), hexf(want), flag, hexf(blend),
             *[hexf(v) for v in at], *[hexf(v) for v in q], result, '%08x' % out_yaw, '%08x' % out_pitch, out_flags,
             flags1, *['%08x' % v for v in o.read(KEYFRAME, '<4I')])
    # CPedIK::RotateTorsoForArm (0x5FDF90) on the neck's and the upper torso's key frames.
    hook = o.uc.hook_del(o.torso_arm_hook)
    for _ in range(count):
        o.uc.mem_write(BASE, bytes(0x5000))
        rotation_z = f32(rng.uniform(-3.2, 3.2))
        position = [f32(rng.uniform(-30, 30)), f32(rng.uniform(-30, 30)), f32(rng.uniform(0, 10))]
        import math
        angle = rotation_z + rng.choice([rng.uniform(-math.pi, math.pi), rng.uniform(0.7, 1.7), rng.uniform(-1.5, -0.9), 0.0])
        distance = rng.uniform(0.5, 30)
        target = [f32(position[0] - math.sin(angle) * distance), f32(position[1] + math.cos(angle) * distance),
                  f32(position[2] + rng.uniform(-2, 2))]
        matrix = rng.random() < 0.8
        neck, torso = unit_quat(rng), unit_quat(rng)
        o.write(PED + 0x50C, '<I', PED)
        o.write(PED + 0x558, '<f', rotation_z)
        o.write(PED + 0x14, '<I', MATRIX if matrix else 0)
        o.write(MATRIX + 0x30, '<3f', *position)
        o.write(PED + 4, '<3f', *position)
        o.write(PED + 0x48C, '<I', NODE1)
        o.write(PED + 0x4CC, '<I', NODE16)
        o.write(NODE1 + 0x10, '<I', KEYFRAME)
        o.write(NODE16 + 0x10, '<I', KEYFRAME + 0x20)
        o.write(KEYFRAME, '<4f', *torso)
        o.write(KEYFRAME + 0x20, '<4f', *neck)
        o.write(VEC, '<3f', *target)
        o.call(0x5FDF90, VEC, this=PED + 0x50C)
        emit('torsoarm', hexf(rotation_z), *[hexf(v) for v in position + target + neck + torso],
             *['%08x' % v for v in o.read(KEYFRAME + 0x20, '<4I')], *['%08x' % v for v in o.read(KEYFRAME, '<4I')])
    o.torso_arm_hook = o.uc.hook_add(UC_HOOK_CODE, o.stub, begin=0x5FDF90, end=0x5FDF90)
    o.task_scene = True


def rotation(rng):
    """A random orthonormal matrix (rows right, up, at)."""
    import math
    a, b, c = (rng.uniform(-math.pi, math.pi) for _ in range(3))
    ca, sa, cb, sb, cc, sc = math.cos(a), math.sin(a), math.cos(b), math.sin(b), math.cos(c), math.sin(c)
    rows = [[cb * cc, cb * sc, -sb], [sa * sb * cc - ca * sc, sa * sb * sc + ca * cc, sa * cb],
            [ca * sb * cc + sa * sc, ca * sb * sc - sa * cc, ca * cb]]
    return [[f32(v) for v in row] for row in rows]


def unit_quat(rng):
    q = [rng.gauss(0, 1) for _ in range(4)]
    n = sum(v * v for v in q) ** 0.5
    return [f32(v / n) for v in q]


ARM_BONES = (21, 22, 23, 24, 31, 32, 33, 34)
NODE = BASE + 0x6A00


def node_cases(o, rng, count, emit):
    """BoneNode_c on its own: QuatToEuler (0x617080), EulerToQuat (0x6171F0), Limit (0x617650) and
    BlendKeyframe (0x616E30), with the quaternions the chains rarely meet."""
    half = f32(0.5 ** 0.5)
    special = [[0.0, half, 0.0, half], [0.0, -half, 0.0, half], [half, 0.0, half, 0.0], [0.0, 0.0, 0.0, 1.0],
               [1.0, 0.0, 0.0, 0.0], [0.0, 1.0, 0.0, 0.0], [0.5, 0.5, 0.5, 0.5], [0.5, -0.5, 0.5, 0.5]]
    for n in range(count):
        q = special[n] if n < len(special) else unit_quat(rng)
        o.write(VEC, '<4f', *q)
        o.call(0x617080, VEC, VEC + 0x20)
        angles = o.read(VEC + 0x20, '<3f')
        degrees = angles if n % 2 else [f32(rng.uniform(-200, 200)) for _ in range(3)]
        o.write(VEC + 0x40, '<3f', *degrees)
        o.call(0x6171F0, VEC + 0x40, VEC + 0x60)
        emit('euler', *[hexf(v) for v in q], *['%08x' % v for v in o.read(VEC + 0x20, '<3I')],
             *[hexf(v) for v in degrees], *['%08x' % v for v in o.read(VEC + 0x60, '<4I')])
    for n in range(count):
        tag = rng.choice([5, 5, 22, 23, 32, 3])
        q = special[n] if n < len(special) else unit_quat(rng)
        low = [f32(rng.uniform(-150, 20)) for _ in range(3)]
        high = [f32(low[k] + rng.uniform(0, 170)) for k in range(3)]
        o.uc.mem_write(NODE, bytes(0x98))
        o.write(NODE + 8, '<i', tag)
        o.write(NODE + 0x10, '<4f', *q)
        o.write(NODE + 0x7C, '<6f', *low, *high)
        o.call(0x617650, fbits(1.0), this=NODE)
        emit('limit', tag, *[hexf(v) for v in q + low + high], *['%08x' % v for v in o.read(NODE + 0x10, '<4I')])
    for n in range(count):
        a = special[n % len(special)] if n < 3 * len(special) else unit_quat(rng)
        b = special[(n // len(special)) % len(special)] if n < 3 * len(special) else unit_quat(rng)
        if n >= 3 * len(special) and rng.random() < 0.2:
            b = [f32(a[k] + rng.uniform(-1e-3, 1e-3)) for k in range(4)]
        if n >= 3 * len(special) and rng.random() < 0.1:
            b = [f32(-v) for v in b]
        blend = f32(rng.choice([0.5, 0.25, 1.0, 0.0, rng.uniform(0, 1), rng.uniform(0, 1)]))
        o.uc.mem_write(NODE, bytes(0x98))
        o.write(NODE + 0xC, '<I', VEC)
        o.write(VEC, '<4f', *a)
        o.write(NODE + 0x10, '<4f', *b)
        o.call(0x616E30, fbits(blend), this=NODE)
        emit('slerp', *[hexf(v) for v in a + b], hexf(blend), *['%08x' % v for v in o.read(VEC, '<4I')])


def arm_cases(o, rng, count, emit):
    """CTaskSimpleIKPointArm with its IKChain_c: frames of ProcessPed and IKChain_c::Update."""
    o.task_scene = False
    o.call(0x6173F0, this=BONE_NODE_MANAGER)
    o.call(0x6180A0, this=IK_CHAIN_MANAGER)
    node_cases(o, rng, 2000, emit)
    purpose = o.string('oracle')
    for case in range(count):
        o.uc.mem_write(BASE, bytes(0x7000))
        o.new_clump()
        arm = rng.choice([0, 0, 1])
        kind = rng.choice(['world', 'world', 'world', 'entity', 'bone', 'bonematrix'])
        position = [rng.uniform(-30, 30), rng.uniform(-30, 30), rng.uniform(0, 10)]
        # The clump's key frames: random rotations and bone offsets.
        frames = []
        for i in range(len(BONE_IDS)):
            q = unit_quat(rng)
            t = [f32(rng.uniform(-0.3, 0.3)) for _ in range(3)]
            frames.append((q, t))
            o.write(o.interp + 28 * i, '<7f', *q, *t)
        o.write(o.frames, '<B', 0x88)
        o.write(PED + 0x18, '<I', FAKE_CLUMP)
        o.write(PED + 0x474, '<I', 0x20000000)
        pivot = rotation(rng) + [[f32(v) for v in position]]
        neck = BONE_IDS.index(4)
        for k, row in enumerate(pivot):
            o.write(MATS + 0x40 * neck + 0x10 * k, '<3f', *row)
        entity_matrix = rotation(rng) + [[f32(position[k] + rng.uniform(-10, 10)) for k in range(3)]]
        if kind != 'world':
            o.write(ARM_ENTITY + 0x18, '<I', ARM_OBJECT if kind != 'bone' else 0)
            o.write(ARM_OBJECT + 4, '<I', ARM_FRAME)
            for k, row in enumerate(entity_matrix):
                o.write(ARM_FRAME + 0x10 + 0x10 * k, '<3f', *row)
        bone_position = [f32(position[k] + rng.uniform(-10, 10)) for k in range(3)]
        o.env = {'hand': bone_position, 'targetBone': bone_position}
        entity = ARM_ENTITY if kind != 'world' else 0
        bone = -1 if kind in ('world', 'entity') else rng.choice([3, 0x16, 5])

        def offset():
            if kind == 'world':
                return [f32(position[k] + rng.uniform(-12, 12)) for k in range(3)]
            return [f32(rng.uniform(-3, 3)) for _ in range(3)]

        target = offset()
        speed = f32(rng.choice([0.5, 1.0, rng.uniform(0.1, 1.0)]))
        blend_time = rng.choice([250, 0, 100, 1000])
        now = rng.randrange(1000, 100000)
        emit('arm', case, arm, kind, bone, *[hexf(v) for v in target], hexf(speed), blend_time,
             *[hexf(v) for row in pivot for v in row], *[hexf(v) for row in entity_matrix for v in row],
             *[hexf(v) for v in bone_position])
        emit('armframes', *[hexf(v) for q, t in frames for v in q + t])
        o.call(ARM_CTOR, purpose, arm, entity, bone & 0xFFFFFFFF, *[fbits(v) for v in target], fbits(speed), blend_time,
               this=ARM_TASK)
        for frame in range(rng.randrange(4, 40)):
            step = f32(rng.choice([50 / 30, 50 / 30, 50 / 60, rng.uniform(0.3, 3.0)]))
            now += int(step * 20)
            o.write(TIME_MS, '<I', now)
            o.write(TIME_STEP, '<f', step)
            action = rng.choice(['none'] * 12 + ['info', 'info', 'out'])
            line = ['armstep', now, hexf(step), action]
            if action == 'info':
                target = offset()
                speed = f32(rng.choice([0.5, 1.0, rng.uniform(0.1, 1.0)]))
                blend_time = rng.choice([250, 0, 100])
                o.call(ARM_UPDATE_INFO, purpose, entity, bone & 0xFFFFFFFF, *[fbits(v) for v in target], fbits(speed),
                       blend_time, this=ARM_TASK)
                line += [*[hexf(v) for v in target], hexf(speed), blend_time]
            elif action == 'out':
                blend_out = rng.choice([250, 0, 100])
                o.call(ARM_BLEND_OUT, blend_out, this=ARM_TASK)
                line.append(blend_out)
            # The animation update writes the arms' key frames again.
            moved = []
            for bone_id in ARM_BONES:
                i = BONE_IDS.index(bone_id)
                q, t = frames[i]
                if rng.random() < 0.15:
                    q = unit_quat(rng)
                    frames[i] = (q, t)
                o.write(o.interp + 28 * i, '<4f', *q)
                moved += [hexf(v) for v in q]
            emit(*line)
            emit('armkeys', *moved)
            done = o.call(ARM_PROCESS, PED, this=ARM_TASK) & 0xFF
            duration, blend_duration, chain = o.read(ARM_TASK + 8, '<iiI')
            blend, end, target_blend, target_time, out = o.read(ARM_TASK + 0x44, '<IiIii')
            result = ['armout', done, int(chain != 0), duration, blend_duration, '%08x' % blend, end, '%08x' % target_blend,
                      target_time, out]
            if chain and not done:
                try:
                    o.call(CHAIN_UPDATE, fbits(step), this=chain)
                except RuntimeError:
                    # CRT acos of a dot product just below -1 raises its domain error through the
                    # operating system: the case ends here and this frame is not compared.
                    emit('armdrop')
                    break
                facing = o.call(CHAIN_FACING, this=chain) & 0xFF
                nodes, array = o.read(chain + 0xC, '<iI')
                result += [facing, nodes, *['%08x' % v for v in o.read(chain + 0x48, '<3I')]]
                for k in range(nodes):
                    node, = o.read(array + 4 * k, '<I')
                    tag, = o.read(node + 8, '<i')
                    result += [tag, *['%08x' % v for v in o.read(node + 0x10, '<4I')],
                               *['%08x' % v for v in o.read(node + 0x3C + 0x30, '<3I')],
                               *['%08x' % v for v in o.read(o.interp + 28 * BONE_IDS.index(tag), '<4I')]]
                for bone_id in ARM_BONES:
                    i = BONE_IDS.index(bone_id)
                    frames[i] = (list(o.read(o.interp + 28 * i, '<4f')), frames[i][1])
            emit(*result)
            if done:
                break
        emit('armend')
        # The task's destructor returns the chain and its bone nodes.
        o.call(0x633A90, this=ARM_TASK)
    o.task_scene = True


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--scenes', type=int, default=400)
    parser.add_argument('--ik', type=int, default=3000)
    parser.add_argument('--arm', type=int, default=600)
    args = parser.parse_args()
    o = GunOracle(args.exe)
    rng = random.Random(0x62A380)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    with args.fixture.open('w', encoding='ascii', newline='\n') as output:
        emit = lambda *values: output.write(' '.join(map(str, values)) + '\n')
        o.setup_blocks(rng, emit)
        ik_cases(o, rng, args.ik, emit)
        arm_cases(o, rng, args.arm, emit)
        for number in range(args.scenes):
            run_scene(o, rng, number, emit)
    identity(args.exe, [], args.fixture, {}, None)
    print('use gun oracle: %d scenes, %d ik cases -> %s' % (args.scenes, args.ik, args.fixture))


if __name__ == '__main__':
    main()
