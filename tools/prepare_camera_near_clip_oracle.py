"""Run the 1.0 US camera near clip and vehicle collision helpers in Unicorn and write a fixture
for tests/camera_near_clip_comparison.cpp.

Five functions run as original code, each on its own generated cases:
- CCamera::ImproveNearClip (0x516B20) with a vehicle (+0x594 subtype), a ped (standing with
  twelve hit spheres, swimming, on a parachute or a jet pack) or neither. CalculateGroundHeight
  (0x514B80) runs too, from a cache that holds the case's ground (no line is cast). Stubs:
  RwCameraSetNearClipPlane (0x7EE1D0, records the plane), the ped's task getters, the water
  level, AnimatePedColModelSkinnedWorld (the spheres are already in world space) and the packed
  CCollision::CheckPeds (0x4154A0).
- CCamera::CameraColDetAndReact (0x520190) with CWorld::pIgnoreEntity a vehicle of a random
  type and subtype, its matrix, model box and spheres, and gCurCamColVars 0..19. The cone cast
  (0x41B000) is a stub that returns the case's hit and distance and records its arguments;
  ConeCastCollisionResolve runs as original. CEntity::GetColModel (0x535300) returns the
  model's box.
- CCamera::CameraVehicleModeSpecialCases (0x50CDE0): the CCollision flags by speed and the
  towed vehicle in TheCamera.m_pExtraEntity.
- CCam::LookBehind (0x520690) and CCam::LookRight (0x520E40) of Cams[0] in MODE_CAM_ON_A_STRING
  (18) and a train's MODE_BEHINDCAR (3), with a vehicle as CamTargetEntity (bug 12). They run
  CameraVehicleModeSpecialCases and CameraColDetAndReact as original code with the cone cast
  stub above; ImproveNearClip (0x516B20) is a stub that records the call.
Only generated data is written; no executable bytes are stored. Needs unicorn.

Usage: python tools/prepare_camera_near_clip_oracle.py <gta_sa.exe> <fixture.txt> [--seed N]
"""
import argparse
import hashlib
import math
from pathlib import Path
import random
import struct

from exe_disasm import Image
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_FPCW

EXE_HASH = '237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059'
IMPROVE_NEAR_CLIP, COL_DET_AND_REACT, VEHICLE_SPECIAL_CASES = 0x516B20, 0x520190, 0x50CDE0
LOOK_BEHIND, LOOK_RIGHT = 0x520690, 0x520E40
CAR_LOOK_AT = 0xB6F018   # the target Process_FollowCar_SA last used (LookBehind's look-at)
RETURN = 0x3000000
STACK = 0x20F0000
HEAP = 0x5000000
HEAP_SIZE = 0x400000

CAMERA = 0xB6F028
CAM = 0xB6F19C          # TheCamera.Cams[0]
RW_CAMERA_PTR = 0xC1703C
MODEL_INFO = 0xA9B0C8
CUR_DIST, COL_VARS, COL_VARS_ROW = 0x8CCB84, 0x8CCB80, 0xB6FE88
LAST_RADIUS, PED_ZOOM, TIME_STEP = 0xB6EC6C, 0xB6F0F0, 0xB7CB5C
IGNORE_ENTITY = 0xB7CD68
FLAGS = 0x8A5B14        # vehicles, objects, buildings, peds; 0x8A5B18 the relative speed


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def fmt(value):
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
        self.uc.mem_map(RETURN, 0x1000)
        self.uc.mem_map(HEAP, HEAP_SIZE)
        for va, size, raw in image.sections:
            self.uc.mem_write(va, image.data[raw:raw + size])
        self.uc.mem_write(RETURN, b'\xC3' * 0x10)
        self.write(0xC9C400, '<II', 1, 1)  # the CRT's SSE2 flags (0x828A3B)
        self.rw_camera = HEAP
        self.write(RW_CAMERA_PTR, '<I', self.rw_camera)
        self.top = HEAP + 0x1000
        handlers = {
            0x7EE1D0: self.near_clip, 0x4154A0: lambda uc: self.ret(uc, 0, 0),
            0x6011B0: lambda uc: self.ret(uc, int(self.ped_in.get('parachute', 0)), 0),
            0x601070: lambda uc: self.ret(uc, self.swim_task, 0),
            0x601110: lambda uc: self.ret(uc, int(self.ped_in.get('jetpack', 0)), 0),
            0x6EB690: self.water_level, 0x4C7170: lambda uc: self.ret(uc, 0, 4),
            0x535300: self.col_model, 0x41B000: self.cone_cast, 0x5674E0: lambda uc: self.fail('vertical line'),
            0x54F560: lambda uc: self.fail('AllocateMatrix'), 0x516B20: self.improve_stub,
        }
        self.stub_improve = False
        self.handlers = handlers
        for address in handlers:
            self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=address, end=address)

    # --- helpers ---------------------------------------------------------------------------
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
        self.handlers[address](uc)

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

    def call(self, address, args, ecx=CAMERA):
        self.uc.mem_write(STACK, struct.pack('<I', RETURN) + b''.join(struct.pack('<I', a) for a in args))
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        self.uc.reg_write(UC_X86_REG_ECX, ecx)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)  # PC=24, as the game runs
        self.uc.emu_start(address, RETURN, count=2_000_000)
        if self.uc.reg_read(UC_X86_REG_EIP) != RETURN:
            raise RuntimeError(f'{address:x} did not return')

    # --- stubs ------------------------------------------------------------------------------
    def improve_stub(self, uc):
        # ImproveNearClip runs as original code in its own cases and is recorded in the looks.
        if not self.stub_improve:
            return
        self.improved.append(tuple(self.read(self.arg(uc, 3), '<3f')))
        self.ret(uc, 0, 0x10)

    def near_clip(self, uc):
        plane = self.arg(uc, 1, '<f')
        self.write(self.rw_camera + 0x80, '<f', plane)
        self.planes.append(plane)
        self.ret(uc, self.arg(uc, 0), 0)

    def water_level(self, uc):
        level_p = self.arg(uc, 3)
        water = self.ped_in.get('water')
        if water is not None:
            self.write(level_p, '<f', water)
        self.ret(uc, int(water is not None), 0)

    def col_model(self, uc):
        entity = uc.reg_read(UC_X86_REG_ECX)
        model, = self.read(entity + 0x22, '<h')
        info, = self.read(MODEL_INFO + 4 * model, '<I')
        self.ret(uc, self.read(info + 0x14, '<I')[0], 0)

    def cone_cast(self, uc):
        a, b, dist_p = self.arg(uc, 0), self.arg(uc, 1), self.arg(uc, 2)
        self.cone = (self.read(a + 0xC, '<f')[0], self.arg(uc, 3, '<f'))
        if self.world['hit']:
            self.write(dist_p, '<f', self.world['distance'])
        self.ret(uc, int(self.world['hit']), 0)

    # --- objects ------------------------------------------------------------------------------
    def model(self, model_id, box_min, box_max, spheres, hit=False):
        """A CModelInfo whose col model (+0x14, or the hit model +0x34 for a ped) has this box
        and these spheres (centre, radius, piece)."""
        data = self.alloc(0x30)
        sphere_block = self.alloc(0x14 * max(1, len(spheres)))
        for i, (centre, radius, piece) in enumerate(spheres):
            self.write(sphere_block + 0x14 * i, '<4f4B', *centre, radius, 0, piece, 0, 0)
        self.write(data, '<h', len(spheres))
        self.write(data + 8, '<I', sphere_block)
        col = self.alloc(0x30)
        self.write(col, '<6f', *box_min, *box_max)
        self.write(col + 0x2C, '<I', data)
        info = self.alloc(0x40)
        self.write(info + (0x34 if hit else 0x14), '<I', col)
        self.write(MODEL_INFO + 4 * model_id, '<I', info)

    def reset(self):
        self.top = HEAP + 0x1000
        self.planes = []
        self.cone = None
        self.swim_task = 0
        self.ped_in = {}
        self.improved = []
        self.stub_improve = False

    # --- cases ---------------------------------------------------------------------------------
    def improve(self, case):
        self.reset()
        c = case
        self.write(self.rw_camera + 0x80, '<f', c['near'])
        self.write(CAMERA + 0x59, '<B', 0)
        self.write(CAM + 0x190, '<3f', *c['front'])
        self.write(CAM + 0x19C, '<3f', *c['source'])
        self.write(CAM + 0xB4, '<f', c['fov'])
        self.write(CUR_DIST, '<f', c['curDist'])
        self.write(LAST_RADIUS, '<f', c['radius'])
        self.write(PED_ZOOM, '<I', c['pedZoom'])
        # CalculateGroundHeight's cache holds the case's ground at TheCamera's position.
        self.write(CAMERA + 0x14, '<I', 0)
        self.write(CAMERA + 4, '<3f', 1.0, 2.0, 3.0)
        self.write(0xB70040, '<I', self.read(0xB70040, '<I')[0] | 1)
        self.write(0xB70034, '<3f', 1.0, 2.0, 3.0)
        self.write(0xB70028, '<f', c['ground'])
        source = self.alloc(16)
        target = self.alloc(16)
        self.write(source, '<3f', *c['source'])
        self.write(target, '<3f', *c['target'])
        vehicle = ped = 0
        if c['kind'] == 'vehicle':
            vehicle = self.alloc(0x600)
            self.write(vehicle + 0x594, '<i', c['subType'])
        elif c['kind'] == 'ped':
            self.ped_in = c['ped']
            ped = self.alloc(0x7A0)
            p = c['ped']
            self.write(ped + 0x46C, '<I', int(p['standing']))
            self.write(ped + 0x47C, '<I', self.alloc(0x10))
            self.write(ped + 0x22, '<h', 7)
            if p.get('swim'):
                self.swim_task = self.alloc(0x20)
                self.write(self.swim_task + 0xA, '<h', p['swimState'])
            if p['standing']:
                self.model(7, (0, 0, 0), (0, 0, 0), p['spheres'], hit=True)
        self.call(IMPROVE_NEAR_CLIP, [vehicle, ped, source, target])
        return self.planes, self.read(self.rw_camera + 0x80, '<f')[0]

    def col_det(self, case):
        self.reset()
        c = case
        self.world = c['world']
        index = c['colVars']
        self.write(COL_VARS, '<B', index)
        self.write(COL_VARS_ROW, '<I', 0x8CC8E0 + 24 * index)
        self.write(CUR_DIST, '<f', c['curDist'])
        self.write(TIME_STEP, '<f', c['timeStep'])
        guard, = self.read(0xB700E8, '<I')
        self.write(0xB700E8, '<I', (guard & ~1) | int(c['lastSourceSet']))
        self.write(0xB700DC, '<3f', *c['lastSource'])
        self.write(0xB700F0, '<i', c['cacheModel'])
        self.write(0xB700EC, '<f', c['cacheLowest'])
        self.write(self.rw_camera + 0x80, '<f', 0.3)
        v = c['vehicle']
        entity = 0
        if v is not None:
            entity = self.alloc(0x600)
            self.write(entity + 0x36, '<B', 2)
            self.write(entity + 0x22, '<h', v['model'])
            self.write(entity + 0x590, '<i', v['type'])
            self.write(entity + 0x594, '<i', v['subType'])
            matrix = self.alloc(0x48)
            m = v['matrix']
            self.write(matrix, '<3f', *m[0])
            self.write(matrix + 0x10, '<3f', *m[1])
            self.write(matrix + 0x20, '<3f', *m[2])
            self.write(matrix + 0x30, '<3f', *m[3])
            self.write(entity + 0x14, '<I', matrix)
            self.model(v['model'], v['boxMin'], v['boxMax'], v['spheres'])
        self.write(IGNORE_ENTITY, '<I', entity)
        source = self.alloc(16)
        target = self.alloc(16)
        self.write(source, '<3f', *c['source'])
        self.write(target, '<3f', *c['target'])
        self.call(COL_DET_AND_REACT, [source, target])
        return {
            'source': self.read(source, '<3f'), 'curDist': self.read(CUR_DIST, '<f')[0],
            'planes': list(self.planes), 'radius': self.read(LAST_RADIUS, '<f')[0],
            'cone': self.cone, 'cacheModel': self.read(0xB700F0, '<i')[0], 'cacheLowest': self.read(0xB700EC, '<f')[0],
            'lastSource': self.read(0xB700DC, '<3f'),
        }

    def look(self, case):
        self.reset()
        self.stub_improve = True
        c = case
        self.world = c['world']
        index = c['colVars']
        self.write(COL_VARS, '<B', index)
        self.write(COL_VARS_ROW, '<I', 0x8CC8E0 + 24 * index)
        self.write(CUR_DIST, '<f', c['curDist'])
        self.write(TIME_STEP, '<f', c['timeStep'])
        guard, = self.read(0xB700E8, '<I')
        self.write(0xB700E8, '<I', (guard & ~1) | int(c['lastSourceSet']))
        self.write(0xB700DC, '<3f', *c['lastSource'])
        self.write(0xB700F0, '<i', c['cacheModel'])
        self.write(0xB700EC, '<f', c['cacheLowest'])
        self.write(self.rw_camera + 0x80, '<f', 0.3)
        self.write(CAMERA + 0xC48, '<I', c['extraCount'])
        self.write(IGNORE_ENTITY, '<I', 0)
        v = c['vehicle']
        entity = self.alloc(0x600)
        self.write(entity + 0x36, '<B', 2)
        self.write(entity + 0x22, '<h', v['model'])
        self.write(entity + 0x44, '<3f', *v['moveSpeed'])
        self.write(entity + 0x590, '<i', v['type'])
        self.write(entity + 0x594, '<i', v['subType'])
        matrix = self.alloc(0x48)
        m = v['matrix']
        self.write(matrix, '<3f', *m[0])
        self.write(matrix + 0x10, '<3f', *m[1])
        self.write(matrix + 0x20, '<3f', *m[2])
        self.write(matrix + 0x30, '<3f', *m[3])
        self.write(entity + 0x14, '<I', matrix)
        self.model(v['model'], v['boxMin'], v['boxMax'], v['spheres'])
        self.write(CAM + 0x7, '<3B', 0, 0, 0)
        self.write(CAM + 0xC, '<h', c['mode'])
        self.write(CAM + 0x21C, '<I', entity)
        self.write(CAM + 0xD0, '<f', c['caMaxDistance'])
        self.write(CAM + 0x148, '<3f', *c['fudge'])
        self.write(CAM + 0x190, '<3f', *c['front'])
        self.write(CAM + 0x19C, '<3f', *c['source'])
        self.write(CAM + 0x1B4, '<3f', *c['up'])
        self.write(CAR_LOOK_AT, '<3f', *c['lookAt'])
        if c['look'] == 'behind':
            self.call(LOOK_BEHIND, [], ecx=CAM)
        else:
            self.call(LOOK_RIGHT, [int(c['look'] == 'right')], ecx=CAM)
        return {
            'source': self.read(CAM + 0x19C, '<3f'), 'front': self.read(CAM + 0x190, '<3f'),
            'up': self.read(CAM + 0x1B4, '<3f'), 'flags': self.read(CAM + 0x7, '<3B'),
            'curDist': self.read(CUR_DIST, '<f')[0], 'planes': list(self.planes), 'cone': self.cone,
            'improved': len(self.improved), 'extraCount': self.read(CAMERA + 0xC48, '<I')[0],
        }

    def special(self, case):
        self.reset()
        vehicle = self.alloc(0x600)
        self.write(vehicle + 0x44, '<3f', *case['moveSpeed'])
        towed = self.alloc(0x600) if case['towed'] else 0
        self.write(vehicle + 0x4C8, '<I', towed)
        self.write(CAMERA + 0xC48, '<I', case['extraCount'])
        self.write(FLAGS, '<4Bf', *case['flags'], case['relSpeed'])
        self.call(VEHICLE_SPECIAL_CASES, [vehicle])
        flags = self.read(FLAGS, '<4Bf')
        count, = self.read(CAMERA + 0xC48, '<I')
        last, = self.read(CAMERA + 0xC4C + 4 * (count - 1), '<I') if count else (0,)
        return flags, count, int(towed != 0 and last == towed)


def unit(rng):
    while True:
        v = [rng.uniform(-1, 1) for _ in range(3)]
        n = math.sqrt(sum(x * x for x in v))
        if 0.1 < n <= 1:
            return [f32(x / n) for x in v]


def vec(rng, scale):
    return [f32(rng.uniform(-scale, scale)) for _ in range(3)]


def pick(rng, choices):
    return choices[rng.randrange(len(choices))]


def improve_case(rng):
    source = vec(rng, 3000)
    distance = pick(rng, [rng.uniform(0, 30), rng.uniform(9.5, 10.5), 10.0, 0.0])
    target = [f32(s + d * distance) for s, d in zip(source, unit(rng))]
    case = {
        'near': f32(pick(rng, [0.3, 0.05, rng.uniform(0, 2)])),
        'source': source, 'target': target, 'front': unit(rng),
        'fov': f32(pick(rng, [70.0, rng.uniform(20, 110)])),
        'curDist': f32(pick(rng, [1.0, 0.3, rng.uniform(0, 1.2)])),
        'radius': f32(pick(rng, [0.65, rng.uniform(0, 3)])),
        'pedZoom': rng.randint(0, 3),
        'ground': f32(source[2] - pick(rng, [10.0, rng.uniform(-20, 40)])),
    }
    kind = pick(rng, ['vehicle', 'vehicle', 'ped', 'ped', 'ped', 'none'])
    case['kind'] = kind
    if kind == 'vehicle':
        case['subType'] = pick(rng, [0, 3, 3, 4, 4, 5, 6, 9, 10, rng.randint(0, 11)])
    elif kind == 'ped':
        standing = rng.random() < 0.5
        ped = {'standing': standing}
        if standing:
            # Spheres around a point in front of the camera; a head (piece 9) or two.
            base = [f32(s + f * rng.uniform(-0.5, 4)) for s, f in zip(source, case['front'])]
            ped['spheres'] = [([f32(b + rng.uniform(-0.8, 0.8)) for b in base], f32(rng.uniform(0.05, 0.4)),
                               9 if rng.random() < 0.2 else rng.randint(0, 8)) for _ in range(12)]
        else:
            mode = pick(rng, ['swim', 'parachute', 'jetpack', 'none'])
            ped['swim'] = mode == 'swim'
            ped['swimState'] = pick(rng, [4, rng.randint(0, 6)])
            ped['parachute'] = mode == 'parachute' or rng.random() < 0.1
            ped['jetpack'] = mode == 'jetpack'
            if rng.random() < 0.7:
                ped['water'] = f32(source[2] + pick(rng, [0.0, rng.uniform(-0.4, 0.4), 0.3]))
        case['ped'] = ped
    return case


def col_det_case(rng):
    target = vec(rng, 3000)
    distance = pick(rng, [rng.uniform(2, 30), rng.uniform(0, 2), 0.0])
    source = [f32(t + d * distance) for t, d in zip(target, unit(rng))]
    vehicle = None
    if rng.random() < 0.9:
        forward = unit(rng)
        up = unit(rng)
        right = unit(rng)
        position = [f32(t + rng.uniform(-3, 3)) for t in target]
        box_min = [f32(-rng.uniform(0.2, 12)) for _ in range(3)]
        box_max = [f32(rng.uniform(0.2, 12)) for _ in range(3)]
        spheres = [(vec(rng, 3), f32(rng.uniform(0.1, 2)), 0) for _ in range(rng.randint(0, 6))]
        vehicle = {
            'model': pick(rng, [400, 401, 537, 538, 590]),
            'type': pick(rng, [0, 0, 5, 6, 9, rng.randint(0, 11)]),
            'subType': pick(rng, [0, 0, 1, 3, 4, 5, 6, 9, 10, rng.randint(0, 11)]),
            'matrix': [right, forward, up, position], 'boxMin': box_min, 'boxMax': box_max, 'spheres': spheres,
        }
    return {
        'colVars': pick(rng, [9, 10, 11, 12, rng.randint(0, 19)]),
        'curDist': f32(pick(rng, [1.0, rng.uniform(0, 1.1)])),
        'timeStep': f32(pick(rng, [1.0, rng.uniform(0.2, 3)])),
        'lastSourceSet': rng.random() < 0.8,
        'lastSource': pick(rng, [source, [f32(s + rng.uniform(-0.02, 0.02)) for s in source], vec(rng, 3000)]),
        'cacheModel': pick(rng, [-1, 400, 537]), 'cacheLowest': f32(pick(rng, [100.0, rng.uniform(-2, 0)])),
        'source': source, 'target': target, 'vehicle': vehicle,
        'world': {'hit': rng.random() < 0.6, 'distance': f32(rng.uniform(0, 1))},
    }


def look_case(rng):
    """A car or a train with the camera behind it, looking behind or to a side."""
    train = rng.random() < 0.6
    heading = rng.uniform(-math.pi, math.pi)
    tilt = pick(rng, [0.0, 0.0, rng.uniform(-0.2, 0.2)])
    forward = [f32(-math.sin(heading) * math.cos(tilt)), f32(math.cos(heading) * math.cos(tilt)), f32(math.sin(tilt))]
    up = [f32(math.sin(heading) * math.sin(tilt)), f32(-math.cos(heading) * math.sin(tilt)), f32(math.cos(tilt))]
    right = [f32(forward[1] * up[2] - forward[2] * up[1]), f32(forward[2] * up[0] - forward[0] * up[2]),
             f32(forward[0] * up[1] - forward[1] * up[0])]
    position = vec(rng, 3000)
    if train:
        box_min = [f32(-1.4), f32(-rng.uniform(8, 10)), f32(-1.2)]
        box_max = [f32(1.4), f32(rng.uniform(8, 10)), f32(rng.uniform(2, 3))]
    else:
        box_min = [f32(-rng.uniform(0.8, 1.3)), f32(-rng.uniform(2, 3)), f32(-rng.uniform(0.4, 1))]
        box_max = [f32(rng.uniform(0.8, 1.3)), f32(rng.uniform(2, 3)), f32(rng.uniform(0.5, 1.5))]
    spheres = [(vec(rng, 2), f32(rng.uniform(0.3, 1.5)), 0) for _ in range(rng.randint(1, 5))]
    speed = pick(rng, [0.0, 0.1, 0.25, rng.uniform(0, 1)])
    vehicle = {
        'model': 538 if train else pick(rng, [400, 401]), 'type': 6 if train else 0, 'subType': 6 if train else 0,
        'matrix': [right, forward, up, position], 'boxMin': box_min, 'boxMax': box_max, 'spheres': spheres,
        'moveSpeed': [f32(forward[k] * speed) for k in range(3)],
    }
    look_at = [f32(p + rng.uniform(-0.5, 0.5)) for p in position]
    behind = [f32(p - f * rng.uniform(5, 25) + (2 if k == 2 else 0)) for k, (p, f) in enumerate(zip(position, forward))]
    mode = pick(rng, [3, 3, 18]) if train else pick(rng, [18, 18, 3])
    return {
        'mode': mode, 'look': pick(rng, ['behind', 'left', 'right']),
        'colVars': pick(rng, [9, 10, 11, 12, 13, 14]), 'curDist': f32(pick(rng, [1.0, rng.uniform(0.05, 1)])),
        'timeStep': f32(pick(rng, [1.0, rng.uniform(0.2, 3)])), 'lastSourceSet': rng.random() < 0.8,
        'lastSource': pick(rng, [behind, vec(rng, 3000)]), 'cacheModel': pick(rng, [-1, vehicle['model']]),
        'cacheLowest': f32(pick(rng, [100.0, rng.uniform(-2, 0)])), 'extraCount': rng.randint(0, 2),
        'caMaxDistance': f32(rng.uniform(4, 30)), 'fudge': [f32(p + rng.uniform(-1, 3)) for p in position],
        'front': unit(rng), 'up': unit(rng), 'source': behind, 'lookAt': look_at, 'vehicle': vehicle,
        'world': {'hit': rng.random() < 0.6, 'distance': f32(pick(rng, [rng.uniform(0, 1), 0.1, 0.05]))},
    }


def special_case(rng):
    scale = pick(rng, [0.1, 0.2, 0.25, 1.0])
    speed = [f32(x * scale) for x in unit(rng)]
    if rng.random() < 0.1:
        speed = [0.2, 0.0, 0.0]
    return {'moveSpeed': speed, 'towed': rng.random() < 0.3, 'extraCount': rng.randint(0, 2),
            'flags': [rng.randint(0, 1) for _ in range(4)], 'relSpeed': f32(rng.uniform(0, 2))}


def vec_text(v):
    return ','.join(fmt(x) for x in v)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--seed', type=int, default=0x4E434C50)
    parser.add_argument('--cases', type=int, default=3000)
    args = parser.parse_args()
    rng = random.Random(args.seed)
    oracle = Oracle(args.exe)
    lines = [f'# camera near clip oracle, seed {args.seed:#x}']
    for _ in range(args.cases):
        c = improve_case(rng)
        planes, final = oracle.improve(c)
        ped = c.get('ped', {})
        spheres = ';'.join(f'{vec_text(s[0])},{fmt(s[1])},{s[2]}' for s in ped.get('spheres', []))
        lines.append(' '.join([
            'improve', c['kind'], fmt(c['near']), vec_text(c['source']), vec_text(c['target']), vec_text(c['front']),
            fmt(c['fov']), fmt(c['curDist']), fmt(c['radius']), str(c['pedZoom']), fmt(c['ground']),
            str(c.get('subType', 0)), str(int(ped.get('standing', 0))), str(int(ped.get('swim', 0))),
            str(ped.get('swimState', 0)), str(int(ped.get('parachute', 0))), str(int(ped.get('jetpack', 0))),
            fmt(ped['water']) if ped.get('water') is not None else '-', spheres or '-',
            str(len(planes)), fmt(final)]))
    for _ in range(args.cases):
        c = col_det_case(rng)
        r = oracle.col_det(c)
        v = c['vehicle']
        vehicle = '-' if v is None else ' '.join([
            str(v['model']), str(v['type']), str(v['subType']), vec_text(sum(v['matrix'], [])),
            vec_text(v['boxMin'] + v['boxMax']),
            ';'.join(f'{vec_text(s[0])},{fmt(s[1])}' for s in v['spheres']) or '-'])
        cone = '-' if r['cone'] is None else f'{fmt(r["cone"][0])},{fmt(r["cone"][1])}'
        lines.append(' '.join([
            'coldet', str(c['colVars']), fmt(c['curDist']), fmt(c['timeStep']), str(int(c['lastSourceSet'])),
            vec_text(c['lastSource']), str(c['cacheModel']), fmt(c['cacheLowest']), vec_text(c['source']),
            vec_text(c['target']), str(int(c['world']['hit'])), fmt(c['world']['distance']),
            str(int(v is not None)), vehicle,
            '=>', vec_text(r['source']), fmt(r['curDist']), ','.join(fmt(p) for p in r['planes']) or '-',
            fmt(r['radius']), cone, str(r['cacheModel']), fmt(r['cacheLowest'])]))
    for _ in range(args.cases // 3):
        c = look_case(rng)
        r = oracle.look(c)
        v = c['vehicle']
        cone = '-' if r['cone'] is None else f'{fmt(r["cone"][0])},{fmt(r["cone"][1])}'
        lines.append(' '.join([
            'look', str(c['mode']), c['look'], str(c['colVars']), fmt(c['curDist']), fmt(c['timeStep']),
            str(int(c['lastSourceSet'])), vec_text(c['lastSource']), str(c['cacheModel']), fmt(c['cacheLowest']),
            fmt(c['caMaxDistance']), vec_text(c['fudge']), vec_text(c['front']), vec_text(c['up']),
            vec_text(c['source']), vec_text(c['lookAt']), str(int(c['world']['hit'])), fmt(c['world']['distance']),
            str(v['model']), str(v['type']), str(v['subType']), vec_text(sum(v['matrix'], [])),
            vec_text(v['boxMin'] + v['boxMax']), vec_text(v['moveSpeed']),
            ';'.join(f'{vec_text(s[0])},{fmt(s[1])}' for s in v['spheres']),
            '=>', vec_text(r['source']), vec_text(r['front']), vec_text(r['up']), ''.join(str(f) for f in r['flags']),
            fmt(r['curDist']), ','.join(fmt(p) for p in r['planes']) or '-', cone, str(r['improved'])]))
    for _ in range(args.cases // 3):
        c = special_case(rng)
        flags, count, towed_last = oracle.special(c)
        lines.append(' '.join([
            'special', vec_text(c['moveSpeed']), str(int(c['towed'])), str(c['extraCount']),
            ''.join(str(f) for f in c['flags']), fmt(c['relSpeed']),
            '=>', ''.join(str(f) for f in flags[:4]), fmt(flags[4]), str(count), str(towed_last)]))
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    args.fixture.write_text('\n'.join(lines) + '\n', encoding='ascii')
    print(f'{args.fixture}: {len(lines) - 1} cases')


if __name__ == '__main__':
    main()
