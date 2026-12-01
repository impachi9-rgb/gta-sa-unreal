"""Run the 1.0 US walking-ped physics in Unicorn against the player's own collision files.

Each scene places a few collision models as buildings in the real CWorld sector lists,
then steps a ped frame by frame the way CWorld::Process does: CPed::ProcessControl
(0x5E8CD0), up to five CPhysical::ProcessCollision passes and a stuck pass, then two
ProcessShift passes. The fixture records the inputs and the whole physics state after
every frame for tests/ped_physics_behavior.cpp. Only generated oracle data is written.

Gameplay instructions run unmodified. Replaced services: audio, references, events,
anim blend queries, ped intelligence (no tasks), buoyancy, foot steps and the per-frame
rotation of the animation shift in CalculateNewVelocity (the shift arrives in world space
and the original tail of the function divides it by the time step).
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import struct

import collision_models_oracle
import prepare_collision_oracle
from prepare_collision_oracle import Oracle, RETURN, STACK, load_models
import surfaces_handling_oracle
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import (UC_X86_REG_EAX, UC_X86_REG_EBX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESI, UC_X86_REG_MXCSR,
                               UC_X86_REG_ESP, UC_X86_REG_FPCW)

EXE_HASH = '237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059'
PED_PROCESS_CONTROL = 0x5E8CD0
PROCESS_COLLISION = 0x54DFB0
PROCESS_SHIFT = 0x54DB10
CALCULATE_NEW_VELOCITY = 0x5E4C50
CALCULATE_NEW_VELOCITY_TAIL = 0x5E526E
INTELLIGENCE_PROCESS = 0x608260
WORLD_STUCK_DAMP = (0x568952, 0x568987)
CLEAR_SCAN_CODES = 0x563470
PED_VTABLE = 0x86C358
PED_COL_MODEL = 0x968DF0
MODEL_INFO_PTRS = 0xA9B0C8
SECTORS = 0xB7D0B8
SURFACE_INFOS = 0xB79538
TIME_STEP = 0xB7CB5C
TIME_MS = 0xB7CB84
SLOW_MOTION = 0xB7CB88
FRAME_COUNTER = 0xB7CB4C
SECOND_SHIFT = 0xB7CD6C
NO_MORE_TORQUE = 0xB7CD72
SSE2_AVAILABLE = 0xC9C400
COL_POINTS = 0xB73710
PED_MODEL = 7
BUILDING_MODEL_BASE = 1000

# Functions skipped (address: bytes popped by ret, value in EAX).
SKIPS = {
    0x542560: (0, 0),   # CPhysical::RemoveAndAdd (sector bookkeeping of the ped itself)
    0x571B70: (4, 0),   # CEntity::RegisterReference
    0x571A00: (4, 0),   # CEntity::CleanUpOldReference
    0x506EB0: (0x28, 0),  # CAudioEngine::ReportCollision
    0x4E2EE0: (0, 0),   # CAEPedAudioEntity::Service
    0x571A90: (0, 0),   # CEntity::PruneReferences
    0x732B20: (0, 255),  # CVisibilityPlugins::GetClumpAlpha
    0x732B00: (0, 0),   # CVisibilityPlugins::SetClumpAlpha
    0x5E1FA0: (0, 0),   # CPed::ProcessBuoyancy (no water)
    0x6073A0: (0, 0),   # CPedIntelligence::ProcessFirst
    0x5E8910: (0, 0),   # CPed::RequestDelayedWeapon
    0x5E57F0: (0, 0),   # CPed::PlayFootSteps
    0x5E4A00: (0, 0),   # CPed::SetMoveAnim
    0x611570: (0, 0),   # CPopulation::UpdatePedCount
    0x4E6AE0: (0, 0),   # CAEPedWeaponAudioEntity service
    0x4E69F0: (4, 0),
    0x56D230: (0, 0),   # CLocalisation::Blood
    0x601070: (0, 0),   # CPedIntelligence::GetTaskSwim
    0x601110: (0, 0),   # GetTaskJetPack
    0x601180: (0, 0),   # GetTaskClimb
    0x600F70: (0, 0),   # GetTaskUseGun
    0x4D68B0: (0, 0),   # RpAnimBlendClumpGetAssociation
    0x4AD830: (0x1C, 0),  # CEventDamage::CEventDamage
    0x4B35A0: (4, 0),   # CEventDamage::AffectsPed
    0x4AD960: (0, 0),   # CEventDamage::~CEventDamage
    0x4AD420: (0, 0),   # CPedDamageResponseCalculator::~
}

STATE_FIELDS = 'pos right forward up move turn fmove fturn elasticity eflags pflags pedflags shift ground ceiling ' \
               'surface contact ctime ncollided collided damage dentity piece impact posn moving'


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


def fadd(a, b):
    return f32(a + b)


def fmul(a, b):
    return f32(a * b)


def transform(m, v):
    """operator*(CMatrix, CVector) (0x59C890) with the port's operand order."""
    r, f, u, p = m
    x = fadd(fadd(fadd(fmul(u[0], v[2]), fmul(f[0], v[1])), fmul(r[0], v[0])), p[0])
    y = fadd(fadd(fadd(fmul(u[1], v[2]), fmul(r[1], v[0])), fmul(f[1], v[1])), p[1])
    z = fadd(fadd(fadd(fmul(u[2], v[2]), fmul(r[2], v[0])), fmul(f[2], v[1])), p[2])
    return x, y, z


def sector(value):
    return math.floor(fadd(fmul(value, f32(0.02)), 60.0))


def building_sectors(matrix, model):
    """CollisionWorld::AddBuilding: the bound rect of four box corners, clamped like CEntity::Add."""
    left, right, bottom, top = 1000000.0, -1000000.0, 1000000.0, -1000000.0
    lo, hi = list(model['boxMin']), list(model['boxMax'])
    for _ in range(2):
        for corner in (lo, hi):
            p = transform(matrix, corner)
            left, right = min(left, p[0]), max(right, p[0])
            bottom, top = min(bottom, p[1]), max(top, p[1])
        lo[0], hi[0] = hi[0], lo[0]
    left = max(left, -3000.0)
    right = right if right < 3000.0 else 2999.0
    bottom = max(bottom, -3000.0)
    top = 2999.0 if top > 3000.0 else top
    cells = []
    for y in range(sector(bottom), sector(top) + 1):
        for x in range(sector(left), sector(right) + 1):
            cells.append((min(max(x, 0), 119), min(max(y, 0), 119)))
    return cells


class PedOracle(Oracle):
    write = surfaces_handling_oracle.Oracle.write
    cstring = surfaces_handling_oracle.Oracle.cstring
    scan = surfaces_handling_oracle.Oracle.scan
    service = surfaces_handling_oracle.Oracle.service

    def __init__(self, executable):
        super().__init__(executable)
        self.next_token = 0
        self.lines = iter(())
        self.root_shift = (0.0, 0.0)
        self.calculate_velocity = True
        self.task_flags = (0, 0)
        self.buildings = []
        self.tracing = False
        # CRT atof result trampoline used by the surface loaders' service hook.
        self.uc.mem_write(RETURN + 0x100, b'\xdd\x05\x80\x00\x02\x03\xc3')
        for guard in (0xB73C90,):
            value, = self.read(guard, '<I')
            self.write(guard, '<I', value | 1)
        # __sse2_available, which the CRT start-up sets on every SSE2 processor: CRT pow
        # (0x822130) then takes its SSE2 path, as in the game, instead of the x87 one.
        self.write(SSE2_AVAILABLE, '<I', 1)

    def call(self, address, *args, ecx=None, count=50_000_000):
        # The Windows default MXCSR, which the SSE2 test in CRT pow requires.
        self.uc.reg_write(UC_X86_REG_MXCSR, 0x1F80)
        return super().call(address, *args, ecx=ecx, count=count)

    def load_surfaces(self, data):
        hooks = [self.uc.hook_add(UC_HOOK_CODE, self.service, begin=a, end=a)
                 for a in (0x536F80, 0x5387D0, 0x538900, 0x5389D0, 0x8220AD, 0x82244B, 0x82258E, 0x823CEE)]
        for address, name in ((0x55D0E0, 'surface.dat'), (0x55EB90, 'surfinfo.dat')):
            text = (data / name).read_text()
            chunks = []
            for line in text.splitlines(keepends=True):
                chunks.extend(line[i:i + 511] for i in range(0, len(line), 511))
            self.lines = iter(chunks)
            self.call(address, ecx=SURFACE_INFOS)
        for hook in hooks:
            self.uc.hook_del(hook)

    def install_physics_hooks(self):
        def skip(uc, address, size, _):
            pop, value = SKIPS[address]
            sp = uc.reg_read(UC_X86_REG_ESP)
            ret, = struct.unpack('<I', uc.mem_read(sp, 4))
            uc.reg_write(UC_X86_REG_EAX, value)
            uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
            uc.reg_write(UC_X86_REG_EIP, ret)
        for address in SKIPS:
            self.uc.hook_add(UC_HOOK_CODE, skip, begin=address, end=address)

        def velocity(uc, address, size, _):
            sp = uc.reg_read(UC_X86_REG_ESP)
            ped = uc.reg_read(UC_X86_REG_ECX)
            if not self.calculate_velocity:
                ret, = struct.unpack('<I', uc.mem_read(sp, 4))
                uc.reg_write(UC_X86_REG_ESP, sp + 4)
                uc.reg_write(UC_X86_REG_EIP, ret)
                return
            uc.mem_write(ped + 0x550, struct.pack('<2f', *self.root_shift))
            frame = sp - 0x20
            uc.mem_write(frame, struct.pack('<2I', uc.reg_read(UC_X86_REG_ESI), uc.reg_read(UC_X86_REG_EBX)))
            uc.reg_write(UC_X86_REG_ESP, frame)
            uc.reg_write(UC_X86_REG_ESI, ped)
            uc.reg_write(UC_X86_REG_EBX, 0)
            uc.reg_write(UC_X86_REG_EIP, CALCULATE_NEW_VELOCITY_TAIL)
        self.uc.hook_add(UC_HOOK_CODE, velocity, begin=CALCULATE_NEW_VELOCITY, end=CALCULATE_NEW_VELOCITY)

        def intelligence(uc, address, size, _):
            # Tasks would set these flags here, after CPed::ProcessControl cleared them.
            ped = uc.reg_read(UC_X86_REG_ECX) and self.ped
            above, fallen = self.task_flags
            if above:
                value, = self.read(ped + 0x478, '<I')
                self.write(ped + 0x478, '<I', value | 0x100)
            if fallen:
                value, = self.read(ped + 0x474, '<I')
                self.write(ped + 0x474, '<I', value | 0x100000)
            sp = uc.reg_read(UC_X86_REG_ESP)
            ret, = struct.unpack('<I', uc.mem_read(sp, 4))
            uc.reg_write(UC_X86_REG_ESP, sp + 4)
            uc.reg_write(UC_X86_REG_EIP, ret)
        self.uc.hook_add(UC_HOOK_CODE, intelligence, begin=INTELLIGENCE_PROCESS, end=INTELLIGENCE_PROCESS)

        def clear(uc, address, size, _):
            for entity in self.buildings:
                uc.mem_write(entity + 0x2C, b'\0\0')
            sp = uc.reg_read(UC_X86_REG_ESP)
            ret, = struct.unpack('<I', uc.mem_read(sp, 4))
            uc.reg_write(UC_X86_REG_ESP, sp + 4)
            uc.reg_write(UC_X86_REG_EIP, ret)
        self.uc.hook_add(UC_HOOK_CODE, clear, begin=CLEAR_SCAN_CODES, end=CLEAR_SCAN_CODES)

    def model_info(self, index, colmodel):
        info = self.alloc(bytes(0x14) + struct.pack('<I', colmodel) + bytes(0x28))
        self.write(MODEL_INFO_PTRS + 4 * index, '<I', info)

    def ped_col_model(self):
        spheres = b''.join(struct.pack('<4f4B', 0.0, 0.0, f32(z), f32(0.35), 62, piece, 0xFF, 0)
                           for piece, z in enumerate(struct.unpack('<3f', struct.pack('<3I', 0xBE4CCCCC, 0x3E4CCCD0,
                                                                                       0x3F19999A))))
        lines = struct.pack('<8f', 0, 0, 0, 0, 0, 0, -1, 0) + struct.pack('<8f', 0, 0, 0, 0, 0, 0, 1, 0)
        sp = self.alloc(spheres)
        lp = self.alloc(lines)
        data = struct.pack('<3hBB6I', 3, 0, 0, 0, 0, sp, 0, lp, 0, 0, 0) + bytes(16)
        cd = self.alloc(data)
        colmodel = struct.pack('<6f4f', -0.35, -0.35, -1.0, 0.35, 0.35, 0.95, 0.0, 0.0, 0.0, 1.0)
        self.uc.mem_write(PED_COL_MODEL, colmodel + bytes(4) + struct.pack('<I', cd) + bytes(16))
        self.model_info(PED_MODEL, PED_COL_MODEL)

    def clear_sectors(self):
        self.uc.mem_write(SECTORS, bytes(120 * 120 * 8))
        # Each scene starts like a fresh PedPhysicsWorld: the static CColPoint array is zero.
        self.uc.mem_write(COL_POINTS, bytes(32 * 0x2C))
        # and CWorld::bSecondShift is false, as before the first CWorld::Process.
        self.uc.mem_write(SECOND_SHIFT, b'\0')

    def add_building(self, model, matrix):
        index = len(self.buildings)
        colmodel = collision_models_oracle.build(self, model, [])
        self.model_info(BUILDING_MODEL_BASE + index, colmodel)
        mat = self.alloc(collision_models_oracle.matrix_bytes(matrix))
        entity = self.alloc(bytes(0x38))
        self.write(entity + 0x14, '<I', mat)
        self.write(entity + 0x1C, '<I', 1)
        self.write(entity + 0x22, '<h', BUILDING_MODEL_BASE + index)
        self.uc.mem_write(entity + 0x36, b'\x01')
        for x, y in building_sectors(matrix, model):
            head_address = SECTORS + (y * 120 + x) * 8
            head, = self.read(head_address, '<I')
            node = self.alloc(struct.pack('<2I', entity, head))
            self.write(head_address, '<I', node)
        self.buildings.append(entity)

    def create_ped(self, ped_type, position, heading):
        ped = self.alloc(bytes(0x7A0))
        mat = self.alloc(bytes(0x48))
        intelligence = self.alloc(bytes(0x400))
        self.ped = ped
        c, s = f32(math.cos(heading)), f32(math.sin(heading))
        self.uc.mem_write(mat, struct.pack('<16f', c, s, 0, 0, -s, c, 0, 0, 0, 0, 1, 0, *position, 0))
        self.write(ped, '<I', PED_VTABLE)
        self.write(ped + 0x14, '<I', mat)
        self.write(ped + 0x1C, '<I', 1)
        self.write(ped + 0x22, '<h', PED_MODEL)
        status = 0 if ped_type in (0, 1) else 4
        self.uc.mem_write(ped + 0x36, bytes([3 | (status << 3)]))
        self.write(ped + 0x40, '<I', 0x10000012)
        self.write(ped + 0x8C, '<4f', 70.0, 100.0, 1.0, struct.unpack('<f', struct.pack('<I', 0x3BBB3EE7))[0])
        self.write(ped + 0x9C, '<f', f32(0.05))
        self.write(ped + 0x12C, '<f', 1.0)
        self.write(ped + 0x47C, '<I', intelligence)
        if ped_type in (0, 1):
            self.write(ped + 0x480, '<I', self.alloc(bytes(0x200)))
        self.uc.mem_write(ped + 0x484, b'\x01')
        self.write(ped + 0x530, '<2i', 1, 1)
        self.write(ped + 0x558, '<f', f32(heading))
        self.write(ped + 0x588, '<I', 0x47C34FFF)
        self.write(ped + 0x598, '<i', ped_type)
        self.write(ped + 0x584, '<I', 0)
        return ped

    def entity_index(self, pointer):
        return self.buildings.index(pointer) if pointer in self.buildings else -1

    def state(self, ped):
        mat, = self.read(ped + 0x14, '<I')
        right = self.read(mat, '<3f')
        forward = self.read(mat + 0x10, '<3f')
        up = self.read(mat + 0x20, '<3f')
        pos = self.read(mat + 0x30, '<3f')
        floats = [*pos, *right, *forward, *up, *self.read(ped + 0x44, '<12f'), *self.read(ped + 0x9C, '<f')]
        eflags, = self.read(ped + 0x1C, '<I')
        pflags, = self.read(ped + 0x40, '<I')
        pedflags = self.read(ped + 0x46C, '<4I')
        shift = self.read(ped + 0x550, '<2f')
        ground = self.read(ped + 0x578, '<3f')
        ceiling, = self.read(ped + 0x588, '<f')
        surface, = self.read(ped + 0xBA, '<B')
        contact = self.entity_index(self.read(ped + 0x584, '<I')[0])
        ctime, = self.read(ped + 0x3C, '<I')
        ncollided, = self.read(ped + 0xB9, '<B')
        collided = [self.entity_index(p) for p in self.read(ped + 0xBC, '<6I')]
        damage, = self.read(ped + 0xD8, '<f')
        dentity = self.entity_index(self.read(ped + 0xDC, '<I')[0])
        piece, = self.read(ped + 0xF8, '<H')
        impact = self.read(ped + 0xE0, '<3f')
        posn = self.read(ped + 0xEC, '<3f')
        moving, = self.read(ped + 0xD4, '<f')
        hexes = lambda values: ' '.join(f'{bits(v):08x}' for v in values)
        return ' '.join([hexes(floats), f'{eflags:08x} {pflags:08x}', ' '.join(f'{v:08x}' for v in pedflags),
                         hexes(shift + ground + (ceiling,)), str(surface), str(contact), str(ctime), str(ncollided),
                         ' '.join(map(str, collided)), hexes((damage,)), str(dentity), str(piece),
                         hexes(impact + posn + (moving,))])

    def safe(self, ped):
        return self.read(ped + 0x1C, '<I')[0] & 0x20

    def set_stuck(self, ped):
        value, = self.read(ped + 0x1C, '<I')
        self.write(ped + 0x1C, '<I', value | 0x10)

    def trace(self, ped, label):
        if self.tracing:
            print(f'{label}: {self.state(ped)}')
            for i in range(6):
                v = self.read(0xB73710 + 0x2C * i, '<3f4x3f4x6B2xf')
                print('   cp', ' '.join(f'{bits(x):08x}' for x in v[:6] + (v[12],)), *v[6:12])

    def frame(self, ped, time_step, time_ms, root, rotation, task_flags, frame_number):
        self.write(TIME_STEP, '<f', time_step)
        self.write(TIME_MS, '<I', time_ms)
        self.write(FRAME_COUNTER, '<I', frame_number)
        self.uc.mem_write(SLOW_MOTION, b'\0')
        self.write(ped + 0x558, '<f', rotation)
        self.root_shift = root
        self.task_flags = task_flags
        def stage(address, label):
            self.call(address, ecx=ped)
            self.trace(ped, label)

        stage(PED_PROCESS_CONTROL, 'control')
        self.uc.mem_write(NO_MORE_TORQUE, b'\0')
        if not self.safe(ped):
            stage(PROCESS_COLLISION, 'collision')
        self.uc.mem_write(NO_MORE_TORQUE, b'\1')
        for _ in range(4):
            if not self.safe(ped):
                stage(PROCESS_COLLISION, 'collision')
        if not self.safe(ped):
            self.set_stuck(ped)
            stage(PROCESS_COLLISION, 'stuck collision')
            if not self.safe(ped):
                self.set_stuck(ped)
        self.uc.mem_write(SECOND_SHIFT, b'\0')
        if not self.safe(ped):
            stage(PROCESS_SHIFT, 'shift')
            if not self.safe(ped):
                self.set_stuck(ped)
        self.uc.mem_write(SECOND_SHIFT, b'\1')
        if not self.safe(ped):
            stage(PROCESS_SHIFT, 'second shift')
            if not self.safe(ped):
                self.set_stuck(ped)
                if (self.read(ped + 0x36, '<B')[0] & 0xF8) == 0:
                    # The stuck player damping inside CWorld::Process.
                    self.uc.mem_write(STACK, struct.pack('<I', RETURN))
                    self.uc.reg_write(UC_X86_REG_ESP, STACK + 4)
                    self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
                    self.uc.reg_write(UC_X86_REG_ESI, ped)
                    self.uc.emu_start(WORLD_STUCK_DAMP[0], WORLD_STUCK_DAMP[1], count=1_000_000)


def placement(rng, model, centre, heading, z, tilt=0.0):
    """A matrix (heading, optionally a small tilt about the right axis) that puts the
    model's box centre at (centre, z)."""
    c, s = f32(math.cos(heading)), f32(math.sin(heading))
    ct, st = math.cos(tilt), math.sin(tilt)
    rot = [(c, s, 0.0), (f32(-s * ct), f32(c * ct), f32(st)), (f32(s * st), f32(-c * st), f32(ct))]
    mid = [(model['boxMin'][i] + model['boxMax'][i]) / 2 for i in range(3)]
    offset = transform(rot + [(0.0, 0.0, 0.0)], mid)
    position = (f32(centre[0] - offset[0]), f32(centre[1] - offset[1]), f32(z - offset[2]))
    return rot + [position]


def prepare(args):
    oracle = PedOracle(args.exe)
    oracle.load_surfaces(args.content / 'data')
    oracle.install_physics_hooks()
    oracle.ped_col_model()
    models = [m for m in load_models(args.content / 'collision', None)
              if 40 <= len(m['model']['triangles']) <= 2500 and not m['model']['spheres']]
    models = [m for m in models
              if 6 <= max(m['model']['boxMax'][i] - m['model']['boxMin'][i] for i in range(2)) <= 80]
    # Terrain with STEEP_SLIDYGRASS / STEEP_CLIFF (surfaces 17 and 18) for the sliding branch.
    steep = [m for m in models if sum(1 for t in m['model']['triangles'] if t[3] in (17, 18)) > 10]
    rng = random.Random(0x50454450)
    mark = oracle.top
    frames = 0
    standing_frames = 0
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        for scene in range(args.scenes):
            oracle.top = mark
            oracle.buildings = []
            oracle.clear_sectors()
            # Near sector edges, so the ped's bound rect spans several sectors.
            centre = (f32(50 * rng.randrange(-50, 50) + rng.uniform(-3, 3)),
                      f32(50 * rng.randrange(-50, 50) + rng.uniform(-3, 3)))
            base_z = f32(rng.uniform(0, 60))
            chosen = rng.sample(models, args.buildings)
            if scene % 6 == 3 and steep:
                chosen[0] = rng.choice(steep)
            placements = []
            for index, entry in enumerate(chosen):
                m = entry['model']
                heading = rng.choice([0.0, math.pi / 2, math.pi, -math.pi / 2, rng.uniform(-math.pi, math.pi)])
                spread = 0 if index == 0 else rng.uniform(2, 12)
                angle = rng.uniform(-math.pi, math.pi)
                where = (centre[0] + spread * math.cos(angle), centre[1] + spread * math.sin(angle))
                z = base_z + (0 if index == 0 else rng.uniform(-3, 3))
                tilt = rng.uniform(-0.35, 0.35) if scene % 4 == 1 else 0.0
                matrix = placement(rng, m, where, heading, z, tilt)
                oracle.add_building(m, matrix)
                placements.append((entry, matrix))
            ped_type = rng.choice([0, 0, 7])
            first = chosen[0]['model']
            top = transform(placements[0][1], (0.0, 0.0, first['boxMax'][2]))[2]
            bottom = transform(placements[0][1], (0.0, 0.0, first['boxMin'][2]))[2]
            if scene % 3 == 2:
                # Inside the model's box: under roofs, in rooms, against walls from within.
                height = f32(rng.uniform(min(bottom, top) + 1.0, max(bottom + 1.0, top)))
            else:
                height = f32(max(top, base_z) + rng.uniform(1.2, 3.0))
            start = (f32(centre[0] + rng.uniform(-2, 2)), f32(centre[1] + rng.uniform(-2, 2)), height)
            heading = f32(rng.uniform(-math.pi, math.pi))
            ped = oracle.create_ped(ped_type, start, heading)
            if scene % 6 == 5:
                # Thrown upwards: the in-air limit on rising speed (0x5E91B4).
                oracle.write(ped + 0x4C, '<f', f32(rng.uniform(0.26, 0.5)))
            if ped_type not in (0, 1):
                # The task's move state decides whether a still ped skips physics.
                move_state = rng.choice([0, 1, 4])
                oracle.write(ped + 0x534, '<i', move_state)
            move_state, = oracle.read(ped + 0x534, '<i')
            out.write(f'scene {scene} {len(placements)} {ped_type} {move_state}\n')
            for entry, matrix in placements:
                out.write(f"building {entry['file']} {entry['name']} " +
                          ' '.join(f'{bits(v):08x}' for row in matrix for v in row) + '\n')
            out.write('ped ' + oracle.state(ped) + '\n')
            base_step = rng.choice([1.0, 1.0, 0.5, 1.6666666, 2.5, 0.3333333])
            if scene % 17 == 9:
                base_step = 0.008  # below 0.01: CalculateNewVelocity scales the shift by 0.01
            time_ms = rng.randrange(0, 1 << 30)
            speed = 0.0
            for frame in range(args.frames):
                if frame % 25 == 0:
                    speed = rng.choice([0.0, 0.035, 0.035, 0.09, 0.14, 0.25])
                    turn = rng.uniform(-0.06, 0.06)
                time_step = f32(base_step * (rng.uniform(0.8, 1.2) if frame % 7 == 3 else 1.0))
                heading = f32(heading + turn * time_step)
                if heading > math.pi:
                    heading = f32(heading - 2 * math.pi)
                elif heading < -math.pi:
                    heading = f32(heading + 2 * math.pi)
                distance = f32(speed * time_step)
                root = (f32(-math.sin(heading) * distance), f32(math.cos(heading) * distance))
                task_flags = (int(scene % 5 == 4 and frame % 3 != 0), int(scene % 11 == 7 and frame > 60))
                time_ms = (time_ms + int(time_step * 20)) & 0xFFFFFFFF
                oracle.tracing = args.trace == f'{scene}:{frame}'
                oracle.frame(ped, time_step, time_ms, root, heading, task_flags, frame)
                state = oracle.state(ped)
                frames += 1
                standing_frames += oracle.read(ped + 0x46C, '<I')[0] & 1
                out.write(f'step {bits(time_step):08x} {time_ms} {bits(root[0]):08x} {bits(root[1]):08x} '
                          f'{bits(heading):08x} {task_flags[0]} {task_flags[1]} = {state}\n')
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'scenes': args.scenes,
                'frames': frames, 'standing_frames': standing_frames,
                'surface_data_sha256': {n: hashlib.sha256((args.content / 'data' / n).read_bytes()).hexdigest()
                                        for n in ('surface.dat', 'surfinfo.dat')},
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'state_fields': STATE_FIELDS,
                'method': 'Unicorn x86, x87 PC=24; original CPed::ProcessControl, ProcessCollision, ProcessShift and '
                          'every routine they reach, with audio, references, events, anim queries, tasks, '
                          'buoyancy and foot steps skipped; triangle planes from CColTrianglePlane::Set'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{args.scenes} scenes, {frames} frames, {standing_frames} standing')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--scenes', type=int, default=120)
    parser.add_argument('--frames', type=int, default=150)
    parser.add_argument('--buildings', type=int, default=3)
    parser.add_argument('--trace', default='', help='scene:frame whose stages are printed')
    prepare(parser.parse_args())
