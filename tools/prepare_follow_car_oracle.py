"""Run the 1.0 US vehicle follow camera in Unicorn and write a fixture for
tests/follow_car_comparison.cpp.

Executes CCam::Process_FollowCar_SA (0x5245B0) for TheCamera.Cams[0] with a synthetic vehicle
as CamTargetEntity: the camera type selection and CARCAM_SET rows of cars, bikes, quads,
helicopters, the Hydra, planes, the Vortex, boats and RC models, CCamera::GetArrPosForVehicleType,
SetColVarsVehicle, CameraColDetAndReact (with the cone cast reporting no hit), the CPad steering
query and the CRT pow/asin run as original code. Replaced by Python stubs that return the case's
inputs: CEntity::GetColModel, CVehicle::GetVehicleAppearance, the vehicle's GetHeightAboveRoad
(vtable +0xD4), ApplyVehicleCameraTweaks (1, 1, 0), CPad::AimWeaponLeftRight / UpDown (the
right stick), CTaskManager::GetActiveTask (a drive task, or leave car), CameraVehicleModeSpecialCases and
ImproveNearClip. The trailer branch is not generated (no trailer attached). Only generated data
is written; no executable bytes are stored. Needs unicorn and capstone.

Usage: python tools/prepare_follow_car_oracle.py <gta_sa.exe> <fixture.txt> [--seed N]
       python tools/prepare_follow_car_oracle.py <gta_sa.exe> <fixture.txt> --trace LINE
           re-runs that fixture line and prints every float the function stores (address,
           destination, value), to find where a port first differs.
"""
import argparse
import math
from pathlib import Path
import random
import struct

from prepare_follow_camera_oracle import (CAM, CAMERA, EXE_HASH, HEAP, MOUSE_X, PADS, RETURN, TIME_MS, TIME_STEP,
                                          Oracle, bits, f32, fmt)
from unicorn import __version__ as UNICORN_VERSION

FOLLOW_CAR = 0x5245B0
HEIGHT_STUB = RETURN + 0x300   # FLD dword [HEIGHT_VALUE]; RET
HEIGHT_VALUE = RETURN + 0x340

STATE = [
    ('resetStatics', 'b', CAM + 0xA), ('rotating', 'b', CAM + 0xB), ('collisionChecksOn', 'b', CAM + 0x3),
    ('alpha', 'f', CAM + 0xAC), ('alphaSpeed', 'f', CAM + 0xB0), ('fov', 'f', CAM + 0xB4),
    ('beta', 'f', CAM + 0xBC), ('betaSpeed', 'f', CAM + 0xC0), ('distance', 'f', CAM + 0xC4),
    ('caMaxDistance', 'f', CAM + 0xD0), ('fudge', 'v', CAM + 0x148), ('front', 'v', CAM + 0x190),
    ('source', 'v', CAM + 0x19C), ('up', 'v', CAM + 0x1B4), ('history0', 'v', CAM + 0x1D8),
    ('history1', 'v', CAM + 0x1E4), ('history2', 'v', CAM + 0x1F0), ('historyTime0', 'i', CAM + 0x208),
    ('historyPoints', 'i', CAM + 0x218), ('carZoom', 'i', 0xB6F0DC), ('carZoomSmoothed', 'f', 0xB6F0E8),
    ('camDirectlyBehind', 'b', 0xB6F042), ('camDirectlyInFront', 'b', 0xB6F043), ('resetOldMatrix', 'b', 0xB6F999),
    ('carHeliOffset', 'f', 0xB7011C), ('carMouseHold', 'f', 0xB70118), ('carAutoAlphaDone', 'b', 0xB70114),
    ('carLastAlpha', 'f', 0x8CCEB0), ('carLastBeta', 'f', 0x8CCEA8), ('cameraDirection', 'i', 0x8CC384),
    ('colVarsIndex', 'b', 0x8CCB80), ('curDistForCam', 'f', 0x8CCB84), ('colLastSourceSet', 'g', 0xB700E8),
    ('colLastSource', 'v', 0xB700DC), ('lastCollisionRadius', 'f', 0xB6EC6C), ('colVehicleModel', 'i', 0xB700F0),
    ('colVehicleLowestZ', 'f', 0xB700EC), ('carLookAt', 'v', 0xB6F018),
]

# (model, class +0x590, subtype +0x594, appearance) of the vehicles the cases drive.
VEHICLES = {
    'car': (0x190, 0, 0, 1), 'bike': (0x1FA, 9, 9, 2), 'bmx': (0x1E1, 9, 10, 2), 'quad': (0x1d3, 0, 2, 1),
    'mtruck': (0x1BC, 0, 1, 1), 'heli': (0x1E7, 0, 3, 3), 'plane': (0x1FF, 0, 4, 5), 'hydra': (0x208, 0, 4, 5),
    'vortex': (0x21B, 0, 4, 1), 'boat': (0x1D2, 5, 5, 4), 'rccar': (0x1B9, 0, 0, 1), 'rcheli': (0x1D1, 0, 3, 3),
    'rcbaron': (0x1D0, 0, 4, 5),
}

VEHICLE = [('right', 'v'), ('forward', 'v'), ('up', 'v'), ('position', 'v'), ('moveSpeed', 'v'), ('turnSpeed', 'v'),
           ('boxMin', 'v'), ('boxMax', 'v'), ('lowestSphereZ', 'f'), ('modelId', 'i'), ('status', 'i'),
           ('numContactWheels', 'i'), ('handlingFlags', 'i'), ('heightAboveRoad', 'f'), ('appearance', 'i'),
           ('vehicleType', 'i'), ('vehicleSubType', 'i'), ('vtolNozzle', 'i'), ('hasPassenger', 'b'),
           ('driverLeaving', 'b')]
INPUTS = [('timeStep', 'f'), ('timeMs', 'i'), ('useMouse', 'b'), ('mouseX', 'f'), ('mouseY', 'f'), ('accel', 'f'),
          ('mouseSteering', 'b'), ('mouseFlying', 'b'), ('lookingAtVector', 'b'), ('cameraMode', 'i'),
          ('scriptCall', 'b'), ('target', 'v'), ('aimX', 'i'), ('aimY', 'i'), ('leftStickY', 'i'),
          ('mouseLook', 'i'), ('disable', 'i'), ('padMode', 'i')]


class CarOracle(Oracle):
    state_spec = STATE

    def __init__(self, executable):
        super().__init__(executable)
        # FLD dword [HEIGHT_VALUE]; RET: the virtual GetHeightAboveRoad returns its float in ST0.
        self.uc.mem_write(HEIGHT_STUB, b'\xD9\x05' + struct.pack('<I', HEIGHT_VALUE) + b'\xC3')
        extra = {
            0x535300: lambda uc: self.ret(uc, self.colmodel, 0),
            0x6D1080: lambda uc: self.ret(uc, self.vehicle_in['appearance'], 0),
            0x50A480: self.tweaks,
            0x541040: lambda uc: self.ret(uc, self.inputs['aimX'] & 0xFFFF, 4),
            0x5410C0: lambda uc: self.ret(uc, self.inputs['aimY'] & 0xFFFF, 4),
            0x50CDE0: lambda uc: self.record(uc, 'specialCases', 4),
        }
        from unicorn import UC_HOOK_CODE
        for address, handler in extra.items():
            self.stubs[address] = handler
            self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=address, end=address)
        self.active = 0

    def tweaks(self, uc):
        self.write(0xB6FD70, '<3f', 1.0, 1.0, 0.0)
        self.ret(uc, 0, 4)

    def car_frame(self, vehicle_in, inputs, state):
        self.vehicle_in, self.inputs = vehicle_in, inputs
        self.world = {'hit': False, 'distance': 1.0}
        self.top, self.events = HEAP, {}
        self.cone, self.near = None, None
        v = vehicle_in
        # The driver's (and passenger's) active task: TASK_COMPLEX_LEAVE_CAR (704) or a drive task.
        task_vtable = self.alloc(0x20)
        from prepare_follow_camera_oracle import TASK_TYPE_STUB
        self.write(task_vtable + 0x10, '<I', TASK_TYPE_STUB)
        self.active = self.alloc(0x40)
        self.write(self.active, '<I', task_vtable)
        self.task_type = 0x2C0 if v['driverLeaving'] else 0x2C5

        vehicle = self.alloc(0xA00)
        matrix = self.alloc(0x48)
        self.write(matrix, '<3f', *v['right'])
        self.write(matrix + 0x10, '<3f', *v['forward'])
        self.write(matrix + 0x20, '<3f', *v['up'])
        self.write(matrix + 0x30, '<3f', *v['position'])
        vtable = self.alloc(0x200)
        self.write(vtable + 0xD4, '<I', HEIGHT_STUB)
        self.write(HEIGHT_VALUE, '<f', v['heightAboveRoad'])
        self.write(vehicle, '<I', vtable)
        self.write(vehicle + 0x4, '<3f', *v['position'])
        self.write(vehicle + 0x14, '<I', matrix)
        self.write(vehicle + 0x22, '<h', v['modelId'])
        self.write(vehicle + 0x36, '<B', 2 | (v['status'] << 3))
        self.write(vehicle + 0x44, '<3f', *v['moveSpeed'])
        self.write(vehicle + 0x50, '<3f', *v['turnSpeed'])
        self.write(vehicle + 0x38C, '<I', v['handlingFlags'])
        driver = self.alloc(0x600)
        self.write(driver + 0x47C, '<I', self.alloc(0x300))
        self.write(vehicle + 0x460, '<I', driver)
        if v['hasPassenger']:
            passenger = self.alloc(0x600)
            self.write(passenger + 0x47C, '<I', self.alloc(0x300))
            self.write(vehicle + 0x464, '<I', passenger)
        self.write(vehicle + 0x590, '<II', v['vehicleType'], v['vehicleSubType'])
        self.write(vehicle + 0x86C, '<H', v['vtolNozzle'])
        wheels_at = 0x804 if v['vehicleType'] == 9 else 0x960
        self.write(vehicle + wheels_at, '<B', v['numContactWheels'])
        # The model's ColModel: the box and one sphere whose bottom is lowestSphereZ.
        self.colmodel = self.alloc(0x40)
        self.write(self.colmodel, '<3f', *v['boxMin'])
        self.write(self.colmodel + 0xC, '<3f', *v['boxMax'])
        data = self.alloc(0x40)
        spheres = self.alloc(0x20)
        self.write(spheres, '<4f', 0.0, 0.0, f32(v['lowestSphereZ'] + 0.5), 0.5)  # exact: see random_vehicle
        self.write(data, '<h', 1)
        self.write(data + 0x8, '<I', spheres)
        self.write(self.colmodel + 0x2C, '<I', data)
        # CModelInfo::ms_modelInfoPtrs[model]->m_pColModel for the non-automobile branch.
        info = self.alloc(0x40)
        self.write(info + 0x14, '<I', self.colmodel)
        self.write(0xA9B0C8 + 4 * v['modelId'], '<I', info)

        self.write_state(state)
        self.write(CAM + 0x21C, '<I', vehicle)
        i = inputs
        self.write(0xB6EC2E, '<B', int(i['useMouse']))
        self.write(0xB6EC1C, '<f', i['accel'])
        self.write(MOUSE_X, '<2f', i['mouseX'], i['mouseY'])
        self.write(0xC1CC02, '<BB', int(i['mouseSteering']), int(i['mouseFlying']))
        self.write(0xB6F050, '<B', int(i['lookingAtVector']))
        self.write(0x8CC388, '<i', i['cameraMode'])
        self.write(TIME_STEP, '<f', i['timeStep'])
        self.write(TIME_MS, '<I', i['timeMs'])
        values = [0] * 24
        values[1] = i['leftStickY']
        values[22] = i['mouseLook']
        self.write(PADS, '<24h', *values)
        self.write(PADS + 0x10A, '<hhh', i['padMode'], 0, i['disable'])
        target = self.alloc(0x10)
        self.write(target, '<3f', *i['target'])
        # thiscall (const CVector& target, float, float, float, bool scriptCall), RET 0x14.
        sp = 0x20F0000 - 0x40
        self.uc.mem_write(sp, struct.pack('<IIfffI', RETURN, target, 0.0, 0.0, 0.0, int(i['scriptCall'])))
        from unicorn.x86_const import UC_X86_REG_ECX, UC_X86_REG_ESP, UC_X86_REG_FPCW, UC_X86_REG_MXCSR, UC_X86_REG_EIP
        self.uc.reg_write(UC_X86_REG_ESP, sp)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        self.uc.reg_write(UC_X86_REG_MXCSR, 0x1F80)
        self.uc.reg_write(UC_X86_REG_ECX, CAM)
        self.uc.emu_start(FOLLOW_CAR, RETURN, count=5_000_000)
        if self.uc.reg_read(UC_X86_REG_EIP) != RETURN:
            raise RuntimeError('Process_FollowCar_SA did not return')
        if self.cone is not None and self.cone[0] == self.cone[1]:
            return None
        return self.read_state()


def unit(rng):
    while True:
        v = [rng.uniform(-1, 1) for _ in range(3)]
        n = math.sqrt(sum(c * c for c in v))
        if 0.1 < n <= 1:
            return tuple(f32(c / n) for c in v)


def rotation(heading, pitch, roll):
    """A vehicle matrix (right, forward, up) from heading about z, pitch about right, roll."""
    ch, sh, cp, sp, cr, sr = (math.cos(heading), math.sin(heading), math.cos(pitch), math.sin(pitch),
                              math.cos(roll), math.sin(roll))
    forward = (-sh * cp, ch * cp, sp)
    right0 = (ch, sh, 0.0)
    up0 = (sh * sp, -ch * sp, cp)
    right = tuple(right0[k] * cr - up0[k] * sr for k in range(3))
    up = tuple(right0[k] * sr + up0[k] * cr for k in range(3))
    return tuple(f32(c) for c in right), tuple(f32(c) for c in forward), tuple(f32(c) for c in up)


def random_vehicle(rng, kind=None, heading=None, position=None, speed=None):
    kind = kind or rng.choice(list(VEHICLES) + ['heli', 'heli', 'plane', 'plane', 'car', 'bike'])
    model, cls, sub, appearance = VEHICLES[kind]
    upright = rng.random() < 0.6
    right, forward, up = rotation(heading if heading is not None else rng.uniform(-math.pi, math.pi),
                                  0.0 if upright else rng.uniform(-0.8, 0.8),
                                  0.0 if upright else rng.choice([rng.uniform(-0.8, 0.8), rng.uniform(2.5, 3.1)]))
    half = (f32(rng.uniform(0.4, 6.0)), f32(rng.uniform(0.8, 9.0)), f32(rng.uniform(0.5, 3.0)))
    box_min = (f32(-half[0]), f32(-half[1]), f32(-rng.uniform(0.3, 1.5)))
    box_max = (half[0], f32(half[1] * rng.uniform(0.8, 1.2)), f32(rng.uniform(0.3, 3.5)))
    if position is None:
        position = tuple(f32(rng.uniform(-2000, 2000)) for _ in range(2)) + (f32(rng.uniform(0, 300)),)
    if speed is None:
        s = rng.choice([0.0, 0.01, 0.1, 0.3, 0.6, rng.uniform(0, 1.2)])
        speed = tuple(f32(forward[k] * s + rng.uniform(-0.05, 0.05)) for k in range(3))
    return {
        'right': right, 'forward': forward, 'up': up, 'position': tuple(position), 'moveSpeed': tuple(speed),
        'turnSpeed': tuple(f32(rng.choice([0.0, rng.uniform(-0.08, 0.08)])) for _ in range(3)),
        'boxMin': box_min, 'boxMax': box_max,
        # The one sphere's bottom as the executable computes it: centre.z - 0.5 in floats.
        'lowestSphereZ': f32(f32(box_min[2] + rng.uniform(0, 0.4) + 0.5) - 0.5),
        'modelId': model, 'status': rng.choice([0, 0, 0, 0, 8]),
        'numContactWheels': rng.choice([0, 0, 1, 2, 3, 4, 4]),
        'handlingFlags': rng.choice([0, 0, 0x20000]),
        'heightAboveRoad': f32(rng.uniform(0.2, 1.5)), 'appearance': appearance, 'vehicleType': cls,
        'vehicleSubType': sub, 'vtolNozzle': rng.choice([0, 1500, 2999, 3000, 5000]) if kind == 'hydra' else 0,
        'hasPassenger': rng.random() < 0.3, 'driverLeaving': rng.random() < 0.1,
    }


def random_inputs(rng, vehicle):
    p = vehicle['position']
    use_mouse = rng.random() < 0.6
    inputs = {
        'timeStep': f32(rng.choice([1.0, 1.0, 0.5, 2.0, rng.uniform(0.3, 3.0)])), 'timeMs': rng.randrange(1 << 24),
        'useMouse': use_mouse, 'mouseX': f32(rng.choice([0.0, 0.0, rng.uniform(-20, 20)])),
        'mouseY': f32(rng.choice([0.0, 0.0, rng.uniform(-10, 10)])), 'accel': f32(0.0025),
        'mouseSteering': rng.random() < 0.3, 'mouseFlying': rng.random() < 0.3,
        'lookingAtVector': rng.random() < 0.05, 'cameraMode': rng.choice([18, 18, 18, 16]),
        'scriptCall': rng.random() < 0.05,
        'target': tuple(f32(p[k] + rng.uniform(-0.3, 0.3)) for k in range(3)),
        'aimX': rng.choice([0, 0, 64, -128, 128]), 'aimY': rng.choice([0, 0, 64, -128]),
        'leftStickY': rng.choice([0, 0, 0, 100, -128, 128]), 'mouseLook': rng.choice([0, 0, 255]),
        'disable': rng.choice([0, 0, 0, 0, 1]), 'padMode': 0,
    }
    if inputs['disable']:
        # CPad::AimWeaponLeftRight / UpDown (stubbed) return 0 while the controls are off.
        inputs['aimX'] = inputs['aimY'] = 0
    return inputs


def random_state(rng, vehicle, inputs):
    t = inputs['target']
    around = lambda r: tuple(f32(t[k] + rng.uniform(-r, r)) for k in range(3))
    s = {
        'resetStatics': int(rng.random() < 0.1), 'rotating': 0, 'collisionChecksOn': 1,
        'alpha': f32(rng.uniform(-0.6, 0.6)), 'alphaSpeed': f32(rng.choice([0.0, rng.uniform(-0.05, 0.05)])),
        'fov': f32(rng.choice([70.0, rng.uniform(70, 100)])), 'beta': f32(rng.uniform(-math.pi, math.pi)),
        'betaSpeed': f32(rng.choice([0.0, rng.uniform(-0.05, 0.05)])), 'distance': f32(rng.uniform(1, 30)),
        'caMaxDistance': f32(rng.uniform(1, 30)), 'fudge': around(1.0), 'front': unit(rng),
        'source': around(15.0), 'up': unit(rng), 'history0': around(20.0), 'history1': around(12.0),
        'history2': around(20.0), 'historyTime0': rng.randrange(1 << 20), 'historyPoints': rng.randrange(4),
        'carZoom': rng.choice([1, 2, 2, 3]), 'carZoomSmoothed': f32(rng.uniform(-3, 16)),
        'camDirectlyBehind': int(rng.random() < 0.05), 'camDirectlyInFront': int(rng.random() < 0.03),
        'resetOldMatrix': 0, 'carHeliOffset': f32(rng.choice([0.0, 0.0, 1.0, rng.uniform(0, 1)])),
        'carMouseHold': f32(rng.choice([0.0, 0.0, rng.uniform(0, 50)])), 'carAutoAlphaDone': int(rng.random() < 0.5),
        'carLastAlpha': -9999.0, 'carLastBeta': -9999.0, 'cameraDirection': rng.choice([3, 3, 3, 3, 0, 1]),
        'colVarsIndex': rng.choice([9, 10, 11, 12, 13, 15, 16, 18, 19, 21, 24, 26]),
        'curDistForCam': f32(rng.choice([1.0, rng.uniform(0.1, 1.0)])), 'colLastSourceSet': int(rng.random() < 0.8),
        'colLastSource': around(15.0), 'lastCollisionRadius': 0.0,
        'colVehicleModel': rng.choice([-1, vehicle['modelId']]), 'colVehicleLowestZ': f32(vehicle['lowestSphereZ']),
        'carLookAt': around(1.0),
    }
    s['carLastAlpha'] = f32(rng.choice([-9999.0, s['alpha'], f32(s['alpha'] + 0.00005)]))
    s['carLastBeta'] = f32(rng.choice([-9999.0, s['beta'], f32(s['beta'] - 0.00005)]))
    return s


def fields(spec, values):
    return ' '.join(fmt(kind, values[name]) for name, kind in spec)


def frame_line(vehicle, inputs, before, after):
    state = [(n, k) for n, k, _ in STATE]
    return (f'frame {fields(VEHICLE, vehicle)} | {fields(INPUTS, inputs)} | {fields(state, before)} | '
            f'{fields(state, after)}\n')


def parse_fields(spec, tokens):
    values = {}
    for name, kind in spec:
        if kind == 'v':
            values[name] = tuple(struct.unpack('<f', struct.pack('<I', int(tokens.pop(0), 16)))[0] for _ in range(3))
        elif kind == 'f':
            values[name] = struct.unpack('<f', struct.pack('<I', int(tokens.pop(0), 16)))[0]
        else:
            values[name] = int(tokens.pop(0))
    if tokens and tokens[0] == '|':
        tokens.pop(0)
    return values


def trace(oracle, fixture, line_number):
    import capstone
    from unicorn import UC_HOOK_CODE
    from unicorn.x86_const import UC_X86_REG_ESP
    line = fixture.read_text().splitlines()[line_number - 1]
    tokens = line.split()[1:]
    vehicle = parse_fields(VEHICLE, tokens)
    inputs = parse_fields(INPUTS, tokens)
    state = parse_fields([(n, k) for n, k, _ in STATE], tokens)
    disassembler = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    pending = []

    def code(uc, address, size, _):
        if pending:
            insn_address, text, target = pending.pop()
            value, = struct.unpack('<f', uc.mem_read(target, 4))
            print(f'{insn_address:08x} {text:40s} {value!r}')
        if not 0x5245B0 <= address < 0x525E43:
            return
        insn = next(disassembler.disasm(bytes(uc.mem_read(address, size)), address))
        if insn.mnemonic in ('fstp', 'fst') and 'dword ptr' in insn.op_str:
            insn.detail if False else None
            operand = insn.op_str
            # Evaluate the memory operand with the register values before the store.
            from unicorn.x86_const import (UC_X86_REG_EAX, UC_X86_REG_EBX, UC_X86_REG_ECX, UC_X86_REG_EDX,
                                           UC_X86_REG_ESI, UC_X86_REG_EDI, UC_X86_REG_EBP)
            regs = {'eax': UC_X86_REG_EAX, 'ebx': UC_X86_REG_EBX, 'ecx': UC_X86_REG_ECX, 'edx': UC_X86_REG_EDX,
                    'esi': UC_X86_REG_ESI, 'edi': UC_X86_REG_EDI, 'ebp': UC_X86_REG_EBP, 'esp': UC_X86_REG_ESP}
            expr = operand.split('[', 1)[1].rstrip(']')
            total = 0
            for term in expr.replace('- ', '+ -').split('+'):
                term = term.strip()
                negative = term.startswith('-')
                term = term.lstrip('- ').strip()
                if '*' in term:
                    reg, scale = term.split('*')
                    v = uc.reg_read(regs[reg.strip()]) * int(scale)
                elif term in regs:
                    v = uc.reg_read(regs[term])
                else:
                    v = int(term, 0)
                total += -v if negative else v
            pending.append((address, f'{insn.mnemonic} {operand}', total & 0xFFFFFFFF))

    oracle.uc.hook_add(UC_HOOK_CODE, code)
    oracle.car_frame(vehicle, inputs, state)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--seed', type=int, default=20261124)
    parser.add_argument('--random', type=int, default=6000)
    parser.add_argument('--sequences', type=int, default=36)
    parser.add_argument('--frames', type=int, default=120)
    parser.add_argument('--trace', type=int, help='re-run this line of an existing fixture and trace it')
    args = parser.parse_args()
    oracle = CarOracle(args.exe)
    if args.trace:
        trace(oracle, args.fixture, args.trace)
        return
    rng = random.Random(args.seed)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    lines = skipped = 0
    with args.fixture.open('w', newline='\n') as out:
        out.write(f'# follow car oracle: exe sha256 {EXE_HASH}, unicorn {UNICORN_VERSION}, seed {args.seed}\n')
        for _ in range(args.random):
            vehicle = random_vehicle(rng)
            inputs = random_inputs(rng, vehicle)
            before = random_state(rng, vehicle, inputs)
            after = oracle.car_frame(vehicle, inputs, before)
            if after is None:
                skipped += 1
                continue
            out.write(frame_line(vehicle, inputs, before, after))
            lines += 1
        # A vehicle flying or driving about, the camera carried from frame to frame.
        kinds = ['heli', 'plane', 'hydra', 'rcheli', 'car', 'bike', 'boat', 'quad', 'vortex']
        for sequence in range(args.sequences):
            kind = kinds[sequence % len(kinds)]
            heading = rng.uniform(-math.pi, math.pi)
            position = [f32(rng.uniform(-2000, 2000)), f32(rng.uniform(-2000, 2000)), f32(rng.uniform(0, 300))]
            state = None
            for frame in range(args.frames):
                if frame % 30 == 0:
                    turn, speed = rng.uniform(-0.05, 0.05), rng.choice([0.0, 0.2, 0.5, 0.9])
                heading += turn
                forward = (-math.sin(heading), math.cos(heading), 0.0)
                move = tuple(f32(forward[k] * speed) for k in range(3))
                position = [f32(position[k] + move[k]) for k in range(3)]
                vehicle = random_vehicle(rng, kind, heading, position, move)
                vehicle['status'] = 0
                inputs = random_inputs(rng, vehicle)
                inputs['target'] = vehicle['position']
                inputs['timeStep'] = f32(rng.choice([1.0, 1.0, 0.5, 2.0]))
                inputs['lookingAtVector'] = False
                inputs['scriptCall'] = False
                if state is None:
                    state = random_state(rng, vehicle, inputs)
                    state['resetStatics'] = 1
                after = oracle.car_frame(vehicle, inputs, state)
                if after is None:
                    skipped += 1
                    break
                out.write(frame_line(vehicle, inputs, state, after))
                lines += 1
                state = after
    print(f'follow car oracle: {lines} frames -> {args.fixture} ({skipped} skipped: source equals target)')


if __name__ == '__main__':
    main()
