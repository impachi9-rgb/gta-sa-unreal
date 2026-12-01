"""Car tyres x86 oracle: the executable's own instructions for shooting tyres out.

Six kinds of case, one line each, floats as bits:
  L  CWorld::ProcessLineOfSightSectorList (0x566EE0) over a vehicle list of one CAutomobile
     with bIncludeCarTyres: the body test (CCollision::ProcessLineOfSight on a model of spheres
     and boxes) and the tyre branch through the real virtual CAutomobile::SetUpWheelColModel
     (0x6A3060) on the car's wheel frames.
  B  CAutomobile::BurstTyre (0x6A32B0) with the real ApplyMoveForce / ApplyTurnForce.
  N  CVehicle::FindTyreNearestPoint (0x6D7BC0).
  D  CAutomobile::DoBurstAndSoftGroundRatios (0x6A47F0) with missing and burst wheels (intact
     wheels sit at compression 1, which skips the surface branches).
  W  CVehicle::ProcessWheel's side force from 0x6D6D15 to 0x6D6DAB (a burst wheel's wobble).
  A  CAutomobile::UpdateWheelMatrix's Rotate arguments from 0x6AA689 to 0x6AA6CD.
  S  CAutomobile::UpdateWheelMatrix's SetScale arguments from 0x6AA4AF to 0x6AA670: no wheel
     model (+0x48 = -1, every vanilla car), the tyre width flags, the monster truck and quad
     subtypes (1, 2) that keep width 1, a wheel scale (+0x458).
rand (0x821B1E) is the MSVC LCG seeded per case; CStats::IncrementStat (0x55C180),
CAEVehicleAudioEntity::AddAudioEvent (0x4F6420) and CCarCtrl::SwitchVehicleToRealPhysics
(0x423FC0) are recorded and return. Everything else is the original code, x87 PC=24.
"""
import argparse
import math
import random
import struct
from pathlib import Path

from surfaces_handling_oracle import Oracle, bits, f32, identity
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EBP, UC_X86_REG_EBX, UC_X86_REG_ECX, UC_X86_REG_EDI, UC_X86_REG_EIP, UC_X86_REG_ESI, \
    UC_X86_REG_ESP, UC_X86_REG_FPCW

BASE = 0x4000000
CAR = BASE                 # the CAutomobile (0x1000)
MATRIX = BASE + 0x2000     # its CMatrix
MODEL_INFO = BASE + 0x3000
BODY = BASE + 0x4000       # CColModel of the body
BODY_DATA = BASE + 0x4100  # CCollisionData
SPHERES = BASE + 0x4200
BOXES = BASE + 0x4400
FRAMES = BASE + 0x5000     # RwFrames of the wheels, 0x100 apart
LINE = BASE + 0x7000
POINT = BASE + 0x7100
TOUCH = BASE + 0x7200
ENTITY = BASE + 0x7210
NODE = BASE + 0x7220       # CPtrNode {item, next}
LIST = BASE + 0x7230       # CPtrList {first}
STACK = BASE + 0x9000      # stack of the snippets
FPCW = BASE + 0x7300
TRAMPOLINE = 0x3000300
VTABLE_AUTOMOBILE = 0x871120
MODEL_INFOS = 0xA9B0C8


class TyreOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.uc.mem_map(BASE, 0x10000)
        # fs is the null selector with base 0: the SEH prologues read and write ExceptionList at 0.
        self.uc.mem_map(0, 0x1000)
        # CCollision::ProcessLineOfSight's static CMatrix is constructed (its guard bit set), so
        # the first call does not register its destructor with atexit.
        self.write(0x9659F8, '<I', self.read(0x9659F8, '<I')[0] | 1)
        self.seed = 1
        self.rand_calls = 0
        self.calls = []
        for address in [0x821B1E, 0x55C180, 0x4F6420, 0x423FC0]:
            self.uc.hook_add(UC_HOOK_CODE, self.stub, begin=address, end=address)
        self.write(FPCW, '<H', 0x7F)
        # fninit; fldcw [FPCW]; fld1; fld1; jmp to the snippet (patched per call).
        self.uc.mem_write(TRAMPOLINE, b'\xdb\xe3\xd9\x2d' + struct.pack('<I', FPCW) + b'\xd9\xe8\xd9\xe8')

    def stub(self, uc, address, size, data):
        sp = uc.reg_read(UC_X86_REG_ESP)
        ret = self.read(sp, '<I')[0]
        pop = 0
        result = 0
        if address == 0x821B1E:
            self.seed = (self.seed * 214013 + 2531011) & 0xFFFFFFFF
            result = (self.seed >> 16) & 0x7FFF
            self.rand_calls += 1
        elif address == 0x55C180:
            self.calls.append(('stat', self.read(sp + 4, '<I')[0], self.read(sp + 8, '<I')[0]))
        elif address == 0x4F6420:
            self.calls.append(('audio', self.read(sp + 4, '<I')[0], self.read(sp + 8, '<I')[0]))
            pop = 8
        elif address == 0x423FC0:
            self.calls.append(('switch', self.read(sp + 4, '<I')[0]))
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def snippet(self, start, stop, esp, esi=0, edi=0):
        """Runs [start, stop) after resetting the x87 unit and pushing two values; returns ST0."""
        jump = TRAMPOLINE + 12
        self.uc.mem_write(jump, b'\xe9' + struct.pack('<i', start - (jump + 5)))
        self.uc.reg_write(UC_X86_REG_ESP, esp)
        self.uc.reg_write(UC_X86_REG_ESI, esi)
        self.uc.reg_write(UC_X86_REG_EDI, edi)
        self.uc.emu_start(TRAMPOLINE, stop, count=100000)
        if self.uc.reg_read(UC_X86_REG_EIP) != stop:
            raise RuntimeError(f'snippet {start:x} did not reach {stop:x}')
        self.uc.emu_start(0x3000000, 0x3000006)
        return self.read(0x3020040, '<I')[0]


def matrix(rng, tilt=0.3):
    yaw = rng.uniform(-math.pi, math.pi)
    pitch = rng.uniform(-tilt, tilt)
    roll = rng.uniform(-tilt, tilt)
    cy, sy, cp, sp, cr, sr = math.cos(yaw), math.sin(yaw), math.cos(pitch), math.sin(pitch), math.cos(roll), math.sin(roll)
    # rows: right, forward, up (orthonormal), rounded to float
    right = (cy * cr - sy * sp * sr, sy * cr + cy * sp * sr, -cp * sr)
    forward = (-sy * cp, cy * cp, sp)
    up = (cy * sr + sy * sp * cr, sy * sr - cy * sp * cr, cp * cr)
    return [tuple(f32(v) for v in row) for row in (right, forward, up)]


def write_matrix(o, address, m, position):
    o.uc.mem_write(address, bytes(0x48))
    for i, row in enumerate(m):
        o.write(address + 0x10 * i, '<3f', *row)
    o.write(address + 0x30, '<3f', *position)


def rnd(rng, a, b):
    return f32(rng.uniform(a, b))


def car_reset(o, model):
    o.uc.mem_write(CAR, bytes(0x1000))
    o.write(CAR, '<I', VTABLE_AUTOMOBILE)
    o.write(CAR + 0x14, '<I', MATRIX)
    o.write(CAR + 0x22, '<H', model)
    o.write(CAR + 0x48B, '<B', 0xFF)  # no special col model
    o.write(MODEL_INFOS + 4 * model, '<I', MODEL_INFO)


def line_case(o, rng, out):
    model = rng.choice([400, 411, 415, 433, 455, 515, 531, 532, 571, 596, 602])
    car_reset(o, model)
    m = matrix(rng)
    position = (rnd(rng, -2000, 2000), rnd(rng, -2000, 2000), rnd(rng, 0, 50))
    write_matrix(o, MATRIX, m, position)
    uses = int(rng.random() < 0.9)
    o.write(CAR + 0x1C, '<I', uses)          # bUsesCollision
    o.write(CAR + 0x36, '<B', 2)             # ENTITY_TYPE_VEHICLE
    o.write(CAR + 0x2C, '<H', 1)             # scan code != CWorld::ms_nCurrentScanCode
    # The body: its box and sphere, a few spheres and boxes.
    half = (rnd(rng, 0.8, 1.4), rnd(rng, 2.0, 3.5), rnd(rng, 0.6, 1.2))
    box_min = (f32(-half[0]), f32(-half[1]), f32(-half[2]))
    box_max = (half[0], half[1], rnd(rng, 0.6, 1.5))
    radius = f32(math.sqrt(sum(v * v for v in half)) + 0.3)
    spheres = []
    for _ in range(rng.randrange(0, 4)):
        spheres.append(((rnd(rng, -0.5, 0.5), rnd(rng, -2, 2), rnd(rng, -0.3, 0.5)), rnd(rng, 0.3, 1.0),
                        rng.randrange(0, 180), rng.randrange(0, 20), rng.randrange(256)))
    boxes = []
    for _ in range(rng.randrange(1, 3)):
        lo = (rnd(rng, -1.0, -0.4), rnd(rng, -2.5, -0.5), rnd(rng, -0.5, 0.0))
        hi = (rnd(rng, 0.4, 1.0), rnd(rng, 0.5, 2.5), rnd(rng, 0.2, 1.0))
        boxes.append((lo, hi, rng.randrange(0, 180), rng.randrange(0, 20), rng.randrange(256)))
    o.uc.mem_write(BODY, bytes(0x30))
    o.write(BODY, '<6f', *box_min, *box_max)
    o.write(BODY + 0x18, '<4f', 0.0, 0.0, 0.0, radius)
    o.write(BODY + 0x2C, '<I', BODY_DATA)
    o.uc.mem_write(BODY_DATA, bytes(0x30))
    o.write(BODY_DATA, '<HHHBB', len(spheres), len(boxes), 0, 0, 0)
    o.write(BODY_DATA + 8, '<II', SPHERES, BOXES)
    for i, (c, r, mat, piece, light) in enumerate(spheres):
        o.write(SPHERES + 0x14 * i, '<4f4B', *c, r, mat, piece, light, 0)
    for i, (lo, hi, mat, piece, light) in enumerate(boxes):
        o.write(BOXES + 0x1C * i, '<6f4B', *lo, *hi, mat, piece, light, 0)
    # The model info: the body's col model and the wheel sizes.
    o.uc.mem_write(MODEL_INFO, bytes(0x100))
    o.write(MODEL_INFO + 0x14, '<I', BODY)
    sizes = (rnd(rng, 0.5, 1.3), rnd(rng, 0.5, 1.3))
    o.write(MODEL_INFO + 0x40, '<2f', *sizes)
    # The wheel frames (m_aCarNodes 2..7 at +0x648): x, y of the dummy, z of the suspension.
    x = rnd(rng, 0.6, 1.0)
    yf, yb = rnd(rng, 1.0, 1.8), f32(-rng.uniform(1.0, 1.8))
    wheels = {5: (f32(-x), yf), 7: (f32(-x), yb), 2: (x, yf), 4: (x, yb), 6: (f32(-x), f32(yb + 0.9)),
              3: (x, f32(yb + 0.9))}
    middle = int(rng.random() < 0.2)
    frames = {}
    for node, (wx, wy) in wheels.items():
        if node in (3, 6) and not middle:
            o.write(CAR + 0x648 + 4 * node, '<I', 0)
            continue
        frame = FRAMES + 0x100 * node
        z = rnd(rng, -0.7, -0.1)
        o.uc.mem_write(frame, bytes(0x100))
        o.write(frame + 0x10, '<3f', 1.0, 0.0, 0.0)
        o.write(frame + 0x20, '<3f', 0.0, 1.0, 0.0)
        o.write(frame + 0x30, '<3f', 0.0, 0.0, 1.0)
        o.write(frame + 0x40, '<3f', wx, wy, z)
        o.write(CAR + 0x648 + 4 * node, '<I', frame)
        frames[node] = (wx, wy, z)
    # The line: from a few metres away towards a wheel, the body or past the car.
    target_local = rng.choice([frames[n] for n in frames] + [(0.0, 0.0, 0.0)]) if rng.random() < 0.85 \
        else (rnd(rng, -2, 2), rnd(rng, -3, 3), rnd(rng, -1, 1))
    jitter = [rng.uniform(-0.25, 0.25) for _ in range(3)]
    target = [position[k] + sum(m[r][k] * (target_local[r] + jitter[r]) for r in range(3)) for k in range(3)]
    direction = [rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-0.6, 0.3)]
    if rng.random() < 0.7:
        # across the car along its right axis, now and then from the far side of the wheel
        side = rng.choice([-1, 1])
        direction = [m[0][k] * side + rng.uniform(-0.8, 0.8) for k in range(3)]
    norm = math.sqrt(sum(v * v for v in direction)) or 1.0
    distance = rng.uniform(2.0, 30.0)
    start = tuple(f32(target[k] - direction[k] / norm * distance) for k in range(3))
    end = tuple(f32(target[k] + direction[k] / norm * rng.uniform(1.0, 20.0)) for k in range(3))
    o.write(LINE, '<8f', *start, 0.0, *end, 0.0)
    touch = 1.0 if rng.random() < 0.7 else rnd(rng, 0.05, 1.0)
    o.write(TOUCH, '<f', touch)
    o.uc.mem_write(POINT, b'\x5a' * 0x2C)
    o.write(ENTITY, '<I', 0)
    o.write(NODE, '<II', CAR, 0)
    o.write(LIST, '<I', NODE)
    o.write(0xB7CD70, '<B', 1)   # CWorld::bIncludeCarTyres
    o.write(0xB7CD71, '<B', 0)   # bIncludeDeadPeds
    o.write(0xB7CD6F, '<B', 0)   # bIncludeBikers
    o.write(0xB7CD78, '<H', 2)   # ms_nCurrentScanCode
    o.write(0xB7CD68, '<I', 0)   # pIgnoreEntity
    o.write(0xB7CD64, '<f', 0.0) # fWeaponSpreadRate
    shoot = rng.randrange(2)
    result = o.call(0x566EE0, LIST, LINE, POINT, TOUCH, ENTITY, 0, 0, shoot) & 0xFF
    hit_entity = o.read(ENTITY, '<I')[0]
    point = o.read(POINT, '<3f')
    normal = o.read(POINT + 0x10, '<3f')
    surf = o.read(POINT + 0x20, '<3B')
    surf_b = o.read(POINT + 0x23, '<3B')
    depth = o.read(POINT + 0x28, '<I')[0]
    fields = [model, bits(position[0]), bits(position[1]), bits(position[2])]
    fields += [bits(v) for row in m for v in row]
    fields += [uses, *map(bits, box_min), *map(bits, box_max), bits(radius)]
    fields += [len(spheres)]
    for c, r, mat, piece, light in spheres:
        fields += [*map(bits, c), bits(r), mat, piece, light]
    fields += [len(boxes)]
    for lo, hi, mat, piece, light in boxes:
        fields += [*map(bits, lo), *map(bits, hi), mat, piece, light]
    fields += [bits(sizes[0]), bits(sizes[1]), middle]
    for node in (5, 7, 2, 4, 6, 3):
        fields += list(map(bits, frames.get(node, (0.0, 0.0, 0.0))))
    fields += [*map(bits, start), *map(bits, end), bits(touch), shoot]
    fields += [result, int(hit_entity == CAR), o.read(TOUCH, '<I')[0]]
    fields += [*map(bits, point), *map(bits, normal), *surf, *surf_b, depth]
    out.write('L ' + ' '.join(map(str, fields)) + '\n')


def burst_case(o, rng, out):
    model = rng.choice([400, 411, 432, 470, 560])
    car_reset(o, model)
    m = matrix(rng, 1.0)
    write_matrix(o, MATRIX, m, (rnd(rng, -100, 100), rnd(rng, -100, 100), rnd(rng, 0, 20)))
    flags42b = 0x80 if rng.random() < 0.1 else rng.randrange(0, 0x80)
    physical = rng.choice([0, 0, 0, 0x10, 0x20, 0x40, 0x80, 0x20000000]) | 0x2
    statuses = [rng.choice([0, 0, 0, 1, 2]) for _ in range(4)]
    status = rng.choice([0, 1, 2, 2, 3, 4])
    piece = rng.choice([13, 14, 15, 16])
    effect = rng.randrange(2)
    mass, turn_mass = rnd(rng, 500, 5000), rnd(rng, 500, 15000)
    com = (rnd(rng, -0.3, 0.3), rnd(rng, -0.5, 0.5), rnd(rng, -0.4, 0.2))
    move = tuple(rnd(rng, -1, 1) for _ in range(3))
    turn = tuple(rnd(rng, -0.1, 0.1) for _ in range(3))
    fake = rng.randrange(256)
    o.write(CAR + 0x36, '<B', 2 | (status << 3))
    o.write(CAR + 0x40, '<I', physical)
    o.write(CAR + 0x42B, '<B', flags42b)
    o.write(CAR + 0x5A5, '<4B', *statuses)
    o.write(CAR + 0x44, '<6f', *move, *turn)
    o.write(CAR + 0x8C, '<2f', mass, turn_mass)
    o.write(CAR + 0xA4, '<3f', *com)  # m_vecCentreOfMass
    o.write(CAR + 0xB8, '<B', fake)
    o.seed = rng.getrandbits(32)
    seed = o.seed
    o.rand_calls = 0
    o.calls = []
    result = o.call(0x6A32B0, piece, effect, this=CAR) & 0xFF
    after = o.read(CAR + 0x5A5, '<4B')
    speeds = o.read(CAR + 0x44, '<6I')
    stat = sum(1 for c in o.calls if c[0] == 'stat' and c[1] == 0x81 and c[2] == 0x3F800000)
    audio = sum(1 for c in o.calls if c[0] == 'audio' and c[1] == 0x5A and c[2] == 0)
    switch = sum(1 for c in o.calls if c[0] == 'switch' and c[1] == CAR)
    fields = [model, *[bits(v) for row in m for v in row], flags42b, physical, *statuses, status, piece, effect,
              bits(mass), bits(turn_mass), *map(bits, com), *map(bits, move), *map(bits, turn), fake, seed,
              result, *after, *speeds, o.read(CAR + 0xB8, '<B')[0], stat, audio, switch, o.rand_calls]
    out.write('B ' + ' '.join(map(str, fields)) + '\n')


def nearest_case(o, rng, out):
    car_reset(o, 400)
    m = matrix(rng, 1.2)
    position = (rnd(rng, -100, 100), rnd(rng, -100, 100), rnd(rng, 0, 20))
    axis = rng.random() < 0.2
    if axis:
        # the identity's axes: a point straight ahead or behind is on neither side
        m = [(1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0)]
    write_matrix(o, MATRIX, m, position)
    kind = rng.choice([0, 9, 10, 3])
    o.write(CAR + 0x590, '<I', kind)
    if axis:
        x, y = position[0], f32(position[1] + rng.choice([-2.0, 2.0]))
    elif rng.random() < 0.15:
        x, y = position[0], position[1]
    else:
        x, y = f32(position[0] + rng.uniform(-3, 3)), f32(position[1] + rng.uniform(-3, 3))
    result = o.call(0x6D7BC0, bits(x), bits(y), this=CAR)
    out.write('N ' + ' '.join(map(str, [*[bits(v) for row in m for v in row], *map(bits, position), kind,
                                          bits(x), bits(y), result])) + '\n')


def ratios_case(o, rng, out):
    car_reset(o, 400)
    m = matrix(rng, 1.0)
    write_matrix(o, MATRIX, m, (0.0, 0.0, 0.0))
    move = tuple(rnd(rng, -2, 2) if rng.random() < 0.7 else 0.0 for _ in range(3))
    if rng.random() < 0.1:
        # past 1638 the range's (uint16)(int)(speed * 40) wraps
        move = tuple(rnd(rng, -3000, 3000) for _ in range(3))
    o.write(CAR + 0x44, '<3f', *move)
    statuses = [rng.choice([0, 1, 1, 2]) for _ in range(4)]
    comp = [1.0 if s == 0 else (rnd(rng, 0, 1.2) if rng.random() < 0.9 else 1.0) for s in statuses]
    spring = [rnd(rng, 0.1, 0.4) for _ in range(4)]
    line = [rnd(rng, 0.3, 0.9) for _ in range(4)]
    o.write(CAR + 0x5A5, '<4B', *statuses)
    o.write(CAR + 0x7D4, '<4f', *comp)
    o.write(CAR + 0x878, '<4f', *spring)
    o.write(CAR + 0x888, '<4f', *line)
    o.seed = rng.getrandbits(32)
    seed = o.seed
    o.rand_calls = 0
    o.call(0x6A47F0, this=CAR)
    after = o.read(CAR + 0x7D4, '<4I')
    out.write('D ' + ' '.join(map(str, [*[bits(v) for row in m for v in row], *map(bits, move), *statuses,
                                          *map(bits, comp), *map(bits, spring), *map(bits, line), seed, *after,
                                          o.rand_calls])) + '\n')


def wobble_case(o, rng, out):
    status = 1 if rng.random() < 0.8 else rng.choice([0, 2])
    wheels = rng.choice([1, 2, 3, 4])
    right_speed = rnd(rng, -3, 3) if rng.random() < 0.9 else 0.0
    fwd = rnd(rng, -1, 1) if rng.random() < 0.8 else rng.choice([0.3, f32(0.3), 0.29999998, 0.30000004, -0.3, 0.0])
    fwd = f32(fwd)
    o.uc.mem_write(STACK, bytes(0x100))
    o.write(STACK + 0x88, '<H', status)
    o.write(STACK + 0x6C, '<i', wheels)
    o.write(STACK + 0x64, '<f', right_speed)
    o.write(STACK + 0x5C, '<f', fwd)
    o.seed = rng.getrandbits(32)
    seed = o.seed
    o.rand_calls = 0
    result = o.snippet(0x6D6D15, 0x6D6DAB, STACK)
    out.write('W ' + ' '.join(map(str, [status, wheels, bits(right_speed), bits(fwd), seed, result,
                                          o.rand_calls])) + '\n')


def angle_case(o, rng, out):
    car_reset(o, 400)
    wheel = rng.randrange(4)
    status = 1 if rng.random() < 0.7 else rng.choice([0, 2])
    statuses = [0, 0, 0, 0]
    statuses[wheel] = status
    o.write(CAR + 0x5A5, '<4B', *statuses)
    rotation = rnd(rng, -500, 500) if rng.random() < 0.8 else rnd(rng, -7, 7)
    o.write(CAR + 0x828 + 4 * wheel, '<f', rotation)
    side = rng.choice([-1.0, 1.0])
    steer = rnd(rng, -0.7, 0.7) if rng.random() < 0.7 else 0.0
    esp = STACK + 0x40
    o.uc.mem_write(STACK, bytes(0x100))
    o.write(esp + 0x18, '<f', side)
    o.write(esp + 0x10, '<f', steer)
    o.write(esp + 0x1C, '<f', 0.0)
    o.snippet(0x6AA689, 0x6AA6CD, esp, esi=CAR, edi=wheel)  # the trampoline's two fld1 stay below
    sp = o.uc.reg_read(UC_X86_REG_ESP)
    x, y, z = o.read(sp, '<3I')
    out.write('A ' + ' '.join(map(str, [status, bits(rotation), bits(side), bits(steer), x, y, z])) + '\n')


def scale_case(o, rng, out):
    car_reset(o, rng.choice([400, 444, 556, 471]))
    subtype = rng.choice([0, 0, 1, 2, 3, 5])
    o.write(CAR + 0x594, '<I', subtype)
    flags = rng.randrange(0x10000) if rng.random() < 0.7 else 0
    o.write(CAR + 0x38C, '<I', flags)
    scale = rnd(rng, 0.8, 1.5) if rng.random() < 0.3 else 1.0
    o.write(CAR + 0x458, '<f', scale)
    front, rear = rnd(rng, 0.4, 1.6), rnd(rng, 0.4, 1.6)
    o.write(MODEL_INFO + 0x40, '<2f', front, rear)
    o.write(MODEL_INFO + 0x48, '<h', -1)
    is_rear = rng.random() < 0.5
    esp = STACK + 0x40
    o.uc.mem_write(STACK, bytes(0x100))
    o.write(esp + 0x20, '<I', MODEL_INFO)
    o.write(esp + 0x14, '<B', 0 if is_rear else 1)
    o.uc.reg_write(UC_X86_REG_EBX, 1 if is_rear else 0)
    o.uc.reg_write(UC_X86_REG_EBP, 2)  # a front or rear wheel node, not the combine's
    o.snippet(0x6AA4AF, 0x6AA670, esp, esi=CAR)
    sp = o.uc.reg_read(UC_X86_REG_ESP)
    width, radius, radius2 = o.read(sp, '<3I')
    out.write('S ' + ' '.join(map(str, [subtype, flags, bits(scale), bits(front), bits(rear), int(is_rear),
                                        width, radius, radius2])) + '\n')


def main():
    p = argparse.ArgumentParser()
    p.add_argument('exe', type=Path)
    p.add_argument('output', type=Path)
    p.add_argument('--upstream', type=Path)
    a = p.parse_args()
    o = TyreOracle(a.exe)
    rng = random.Random(0x6A32B0)
    a.output.parent.mkdir(parents=True, exist_ok=True)
    with a.output.open('w', encoding='ascii') as out:
        for _ in range(12000):
            line_case(o, rng, out)
        for _ in range(3000):
            burst_case(o, rng, out)
        for _ in range(2000):
            nearest_case(o, rng, out)
        for _ in range(2000):
            ratios_case(o, rng, out)
        for _ in range(3000):
            wobble_case(o, rng, out)
        for _ in range(2000):
            angle_case(o, rng, out)
        for _ in range(3000):
            scale_case(o, rng, out)
    identity(a.exe, [], a.output, {}, a.upstream)


if __name__ == '__main__':
    main()
