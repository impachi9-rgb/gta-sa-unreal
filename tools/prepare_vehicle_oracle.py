"""Run the 1.0 US automobile physics in Unicorn on the player's own map and vehicles.

Each scene loads the buildings of the real map (maps/gta.dat, default.dat and the streamed
IPLs, no LODs) around a car path node, then drives one automobile from content/vehicles
(its compiled glb collision, wheel dummies, wheel sizes and handling line) frame by frame
the way the game steps it: CAutomobile::ProcessControl (0x6B1880), the CWorld::Process
collision passes (CPhysical::ProcessCollision 0x54DFB0 until in a safe position, a stuck
pass, two ProcessShift 0x54DB10 passes and the stuck-player damping) and the physics part
of CAutomobile::PreRender (0x6AAB50): DoBurstAndSoftGroundRatios, the wheel positions and
the wheel rotation of the wheels on the ground. The handling comes from the original
cHandlingDataMgr::LoadHandlingData, the surfaces from the original loaders, the suspension
lines from the original CAutomobile::SetupSuspensionLines (0x6A65D0).

The player's pad is replaced: CPad::GetSteeringLeftRight, GetSteeringUpDown,
GetAccelerate, GetBrake and GetHandBrake return the scene's inputs. Other replaced
services (audio, damage, particles, references, buoyancy outside water, tasks, stats,
drive-by, nitro, sirens) are listed in SKIPS. Objects with an object.dat row are left out
of the world: the scenes test buildings only. Only generated fixture data is written.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import struct

import collision_models_oracle
import prepare_ped_objects_oracle as objects_oracle
import prepare_ped_physics_oracle as base
from prepare_collision_oracle import RETURN, STACK
from prepare_ped_physics_oracle import PedOracle, bits, f32
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import (UC_X86_REG_EAX, UC_X86_REG_EBP, UC_X86_REG_EBX, UC_X86_REG_EDI, UC_X86_REG_EIP,
                               UC_X86_REG_ESI, UC_X86_REG_ESP, UC_X86_REG_FPCW, UC_X86_REG_GDTR, UC_X86_REG_SS)
import vehicle_glb

AUTOMOBILE_VTABLE = 0x871120
AUTOMOBILE_SIZE = 0x988
# CQuadBike (--quad-scenes): its vtable, size, ProcessControl and cHandlingDataMgr's bike rows
# as the constructor (0x6CE370) indexes them by the model's handling id.
QUAD_VTABLE = 0x871AE8
QUAD_SIZE = 0x9BC
QUAD_PROCESS_CONTROL = 0x6CDCC0
BIKE_HANDLING = 0xC3491C
PROCESS_CONTROL = 0x6B1880
PROCESS_COLLISION = 0x54DFB0
PROCESS_SHIFT = 0x54DB10
SETUP_SUSPENSION_LINES = 0x6A65D0
DO_BURST = 0x6A47F0
WHEEL_POSITIONS = (0x6AABBB, 0x6AADCF)    # CAutomobile::PreRender, esi = car, edi = col data
WHEEL_ROTATION = (0x6ABD0B, 0x6ABFC6)     # CAutomobile::PreRender, esi = car
HANDLING = 0xC2B9C8
HANDLING_LOAD = 0x5BD830
HANDLING_NAMES = 0x8D3978
GET_WHEEL_POSN = 0x4C7D20
MALLOC = 0x72F420
WORLD_HEAP = 0x10000000
WORLD_HEAP_SIZE = 0x10000000
PLANE_STUB = RETURN + 0x300
MODEL_VTABLE = RETURN + 0x380
GDT = RETURN + 0x500
FLOAT_STUB = RETURN + 0x600
BUILDING_MODEL_BASE = 1000

# Functions skipped (address: bytes popped by ret, value in EAX).
SKIPS = {
    0x542560: (0, 0),     # CPhysical::RemoveAndAdd (sector lists of the car itself)
    0x571B70: (4, 0),     # CEntity::RegisterReference
    0x571A00: (4, 0),     # CEntity::CleanUpOldReference
    0x571A90: (0, 0),     # CEntity::PruneReferences
    0x502280: (0, 0),     # CAEVehicleAudioEntity::Service
    0x4F7580: (8, 0),     # CAEVehicleAudioEntity::AddAudioEvent
    0x506EB0: (0x28, 0),  # CAudioEngine::ReportCollision
    0x6D2980: (0, 0),     # CVehicle::UpdateClumpAlpha
    0x6A7650: (0x18, 0),  # CAutomobile::VehicleDamage (no damage model)
    0x6A7090: (4, 0),     # CAutomobile::ProcessCarOnFireAndExplode
    0x6A3BD0: (4, 0),     # CAutomobile::DoNitroEffect (the flames)
    0x6D3630: (4, 0),     # CVehicle::RemoveUpgrade (the last nitro boost)
    0x741FD0: (0, 0),     # CVehicle::DoDriveByShootings
    0x6C3EF0: (0x10, 0),  # cBuoyancy::ProcessBuoyancy: no water anywhere
    0x681740: (4, 0),     # CTaskManager::FindActiveTaskByType: the driver runs no tasks
    0x6819D0: (0, 0),     # CTaskManager::GetSimplestActiveTask
    0x441E10: (0, 1),     # CGameLogic::IsPlayerAllowedToGoInThisDirection (cdecl)
    0x60C1E0: (0, 0),     # CPlayerPed::KeepAreaAroundPlayerClear
    0x53FFE0: (0, 0),     # CPad::CarGunJustDown
    0x5400D0: (0, 0),     # CPad::GetExitVehicle
    0x42CE40: (0, 0),     # CCarCtrl::ScanForPedDanger (cdecl; no peds)
    0x6E0950: (4, 0),     # CVehicle::ProcessSirenAndHorn
    0x49F040: (0x28, 0),  # FxSystem_c::AddParticle (sparks of ApplyFriction)
}

STATE_FIELDS = ('matrix move turn fmove fturn com eflags pflags vflags compression prev wheelcounts colpoints '
                'wheelrot wheelpos wheelspeed wheelstates steer raw2 gas brake gear gearcount inertia '
                'spinaudio contact drive fake numcollided collided ctime damage dentity piece impact posn moving '
                'surface entityon skid buoyancy')


def hexes(values):
    return ' '.join(f'{bits(v):08x}' for v in values)


def vehicle_nodes(content, areas):
    """Car path nodes (CPathNode, 0x1C bytes, vehicle nodes first) with a linked neighbour."""
    points = []
    for area in areas:
        data = (content / 'paths' / f'nodes{area}.dat').read_bytes()
        total, vehicles, _peds, navis, _links = struct.unpack_from('<5I', data, 0)
        nodes = [struct.unpack_from('<2I3hHHHHBBI', data, 20 + 0x1C * i) for i in range(total)]
        links_at = 20 + 0x1C * total + 0xE * navis
        for i in range(vehicles):
            _, _, x, y, z, _, base_link, _, _, _, _, flags = nodes[i]
            if flags & 0xF == 0:
                continue
            link_area, link_node = struct.unpack_from('<2H', data, links_at + 4 * base_link)
            if link_area != area or link_node >= vehicles:
                continue
            nx, ny = nodes[link_node][2:4]
            heading = math.atan2(-(nx - x) / 8.0, (ny - y) / 8.0)
            points.append((x / 8.0, y / 8.0, z / 8.0, heading))
    return points


class VehicleOracle(PedOracle):
    def __init__(self, executable):
        super().__init__(executable)
        flat = lambda access: struct.pack('<HHBBBB', 0xFFFF, 0, 0, access, 0xCF, 0)
        self.uc.mem_write(GDT, bytes(8) + flat(0x9B) + flat(0x93))
        self.uc.reg_write(UC_X86_REG_GDTR, (0, GDT, 24 - 1, 0))
        self.uc.reg_write(UC_X86_REG_SS, 0x10)
        self.uc.mem_map(WORLD_HEAP, WORLD_HEAP_SIZE)
        self.world_top = WORLD_HEAP
        # A model info vtable whose AsAtomicModelInfoPtr (+4) returns null.
        self.uc.mem_write(MODEL_VTABLE + 0x40, b'\x31\xc0\xc3')
        self.uc.mem_write(MODEL_VTABLE, struct.pack('<16I', *([MODEL_VTABLE + 0x40] * 16)))
        # fld dword [FLOAT_STUB + 0x10]; ret: GetFatAndMuscleModifier's result (cdecl).
        self.uc.mem_write(FLOAT_STUB, b'\xd9\x05' + struct.pack('<I', FLOAT_STUB + 0x10) + b'\xc3')
        self.write(FLOAT_STUB + 0x10, '<f', 1.0)
        # Loop over CColTrianglePlane::Set: esi triangles, edi planes, ebx count, ebp vertices.
        call = objects_oracle.TRIANGLE_PLANE_SET - (PLANE_STUB + 9)
        self.uc.mem_write(PLANE_STUB, b'\x56\x55\x89\xf9\xe8' + struct.pack('<i', call) +
                          b'\x83\xc6\x08\x83\xc7\x0a\x4b\x75\xee\xc3')
        self.colmodels = {}
        self.buildings = []
        self.pad = {'lr': 0, 'ud': 0, 'accelerate': 0, 'brake': 0, 'handbrake': 0}
        self.wheels = None
        self.car = 0
        self.driver = 0
        self.rand_calls = 0
        self.tracing = False

    def run_static_initialisers(self, executable):
        """The CRT's float static initialisers (fld/fmul/fdiv... fstp [static]; ret), in address
        order, as the start-up runs them: CAutomobile's traction and speed scales (0xC1BFE8..)
        and the other vehicle classes' unit statics."""
        import capstone
        from exe_disasm import Image
        image = Image(executable)
        md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
        start, end = 0x850000, 0x858000
        pure = {'fld', 'fild', 'fmul', 'fdiv', 'fdivr', 'fadd', 'fsub', 'fsubr', 'fstp', 'ret'}
        current, kinds = None, []
        for ins in md.disasm(image.read(start, end - start), start):
            if current is None:
                if ins.mnemonic == 'nop':
                    continue
                current, kinds = ins.address, []
            kinds.append(ins.mnemonic)
            if ins.mnemonic == 'ret':
                if set(kinds) <= pure and 'fstp' in kinds:
                    # The CRT runs them under the process's initial x87 control word
                    # (0x27F: double precision), before RenderWare selects single precision.
                    self.uc.mem_write(STACK, struct.pack('<I', RETURN))
                    self.uc.reg_write(UC_X86_REG_ESP, STACK)
                    self.uc.reg_write(UC_X86_REG_FPCW, 0x27F)
                    self.uc.emu_start(current, RETURN, count=1000)
                current = None

    def world_alloc(self, data):
        address = self.world_top
        self.uc.mem_write(address, bytes(data))
        self.world_top += (len(data) + 15) & ~15
        if self.world_top >= WORLD_HEAP + WORLD_HEAP_SIZE:
            raise RuntimeError('World heap exhausted')
        return address

    def load_text(self, address, text, ecx):
        hooks = [self.uc.hook_add(UC_HOOK_CODE, self.service, begin=a, end=a)
                 for a in (0x536F80, 0x5387D0, 0x538900, 0x5389D0, 0x8220AD, 0x82244B, 0x82258E, 0x823CEE)]
        chunks = []
        for line in text.splitlines(keepends=True):
            chunks.extend(line[i:i + 511] for i in range(0, len(line), 511))
        self.lines = iter(chunks)
        self.call(address, ecx=ecx)
        for hook in hooks:
            self.uc.hook_del(hook)

    def load_handling(self, data):
        self.call(0x854350)
        self.call(0x854390)
        self.load_text(HANDLING_LOAD, (data / 'handling.cfg').read_text(), HANDLING)
        # CGame::Init2 (0x5BFAA4): the handling manager's friction constants.
        self.write(HANDLING, '<5I', 0x3DCCCCCD, 0x3F666666, 0x3F800000, 0x3F4CCCCD, 0x3F7AE148)

    def flying_pointer(self, handling_index):
        if 186 <= handling_index <= 209:
            return HANDLING + 0xBB14 + 0x58 * (handling_index - 186)
        return HANDLING + 0xBB14

    def handling_index(self, name):
        for i in range(210):
            if self.cstring(HANDLING_NAMES + 14 * i) == name:
                return i
        raise KeyError(name)

    def install_hooks(self):
        def ret(uc, pop, value):
            sp = uc.reg_read(UC_X86_REG_ESP)
            address, = struct.unpack('<I', uc.mem_read(sp, 4))
            uc.reg_write(UC_X86_REG_EAX, value & 0xFFFFFFFF)
            uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
            uc.reg_write(UC_X86_REG_EIP, address)

        def skip(uc, address, size, _):
            ret(uc, *SKIPS[address])
        for address in SKIPS:
            self.uc.hook_add(UC_HOOK_CODE, skip, begin=address, end=address)

        def hook(address, function):
            self.uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, _: function(uc), begin=address, end=address)

        hook(0x56E0D0, lambda uc: ret(uc, 0, self.car))      # FindPlayerVehicle (cdecl)
        hook(0x56E210, lambda uc: ret(uc, 0, self.driver))   # FindPlayerPed (cdecl)
        hook(0x53FB80, lambda uc: ret(uc, 0, self.pad['lr']))          # CPad::GetSteeringLeftRight
        hook(0x53FBD0, lambda uc: ret(uc, 0, self.pad['ud']))          # CPad::GetSteeringUpDown
        hook(0x5403F0, lambda uc: ret(uc, 0, self.pad['accelerate']))  # CPad::GetAccelerate
        hook(0x540080, lambda uc: ret(uc, 0, self.pad['brake']))       # CPad::GetBrake
        hook(0x540040, lambda uc: ret(uc, 0, self.pad['handbrake']))   # CPad::GetHandBrake
        hook(0x53FF30, lambda uc: ret(uc, 0, self.pad.get('horn', 0)))  # CPad::HornJustDown
        hook(0x53FF90, lambda uc: ret(uc, 0, self.pad.get('fire', 0)))  # CPad::GetCarGunFired
        hook(0x53FC10, lambda uc: ret(uc, 0, self.pad.get('gunud', 0)))  # CPad::GetCarGunUpDown

        def rand(uc):
            self.rand_calls += 1
            ret(uc, 0, 0)
        hook(0x821B1E, rand)
        # CStats::GetFatAndMuscleModifier (cdecl): the scene's value in st0.
        hook(0x559AF0, lambda uc: uc.reg_write(UC_X86_REG_EIP, FLOAT_STUB))

        def malloc(uc):
            sp = uc.reg_read(UC_X86_REG_ESP)
            size, = struct.unpack('<I', uc.mem_read(sp + 4, 4))
            ret(uc, 0, self.alloc(bytes(size)))
        hook(MALLOC, malloc)

        def wheel_posn(uc):  # CVehicleModelInfo::GetWheelPosn (thiscall wheel, out, local)
            sp = uc.reg_read(UC_X86_REG_ESP)
            wheel, out = struct.unpack('<2I', uc.mem_read(sp + 4, 8))
            uc.mem_write(out, struct.pack('<3f', *self.wheels[wheel]))
            ret(uc, 0xC, 0)
        hook(GET_WHEEL_POSN, wheel_posn)

        def clear(uc):  # CWorld::ClearScanCodes
            for entity in self.buildings:
                uc.mem_write(entity + 0x2C, b'\0\0')
            ret(uc, 0, 0)
        hook(base.CLEAR_SCAN_CODES, clear)

    # --- world ---

    def colmodel(self, entry):
        """A building's CColModel, built once per model in the world heap with the planes
        from the original CColTrianglePlane::Set."""
        key = (entry['file'], entry['name'])
        if key not in self.colmodels:
            m = entry['model']
            alloc = self.world_alloc
            spheres = b''.join(struct.pack('<4f4B', *s['centre'], s['radius'], *s['surface']) for s in m['spheres'])
            boxes = b''.join(struct.pack('<6f4B', *b['min'], *b['max'], *b['surface']) for b in m['boxes'])
            vertices = b''.join(struct.pack('<3h', *v) for v in m['vertices'])
            groups = m.get('groups', [])
            faces = b''.join(struct.pack('<3H2B', *t) for t in m['triangles'])
            sp = alloc(spheres) if spheres else 0
            bp = alloc(boxes) if boxes else 0
            vp = alloc(vertices) if vertices else 0
            tp = planes = 0
            if faces:
                prefix = b''.join(struct.pack('<6f2H', *g['min'], *g['max'], g['first'], g['last']) for g in groups)
                if groups:
                    prefix += struct.pack('<I', len(groups))
                block = alloc(prefix + faces)
                tp = block + len(prefix)
                planes = alloc(bytes(10 * len(m['triangles'])))
                self.run_fragment(PLANE_STUB, RETURN, {UC_X86_REG_ESI: tp, UC_X86_REG_EDI: planes,
                                                        UC_X86_REG_EBX: len(m['triangles']), UC_X86_REG_EBP: vp},
                                  ret=True)
            data = struct.pack('<3hBB6I', len(m['spheres']), len(m['boxes']), len(m['triangles']), 0,
                               2 if groups else 0, sp, bp, 0, vp, tp, planes) + bytes(16)
            cd = alloc(data)
            colmodel = struct.pack('<6f4f', *m['boxMin'], *m['boxMax'], *m['sphereCentre'], m['sphereRadius'])
            colmodel += bytes(4) + struct.pack('<I', cd) + bytes(16)
            self.colmodels[key] = alloc(colmodel)
        return self.colmodels[key]

    def clear_scene(self):
        self.clear_sectors()
        self.uc.mem_write(objects_oracle.REPEAT_SECTORS, bytes(256 * 12))
        self.buildings = []

    def add_building(self, entity):
        model_id = BUILDING_MODEL_BASE + len(self.buildings)
        info = self.alloc(struct.pack('<I12xhxxI40x', MODEL_VTABLE, -1, self.colmodel(entity['col'])))
        self.write(base.MODEL_INFO_PTRS + 4 * model_id, '<I', info)
        matrix = entity['matrix']
        mat = self.alloc(collision_models_oracle.matrix_bytes(matrix))
        address = self.alloc(bytes(0x38))
        self.write(address + 0x14, '<I', mat)
        self.write(address + 0x1C, '<I', 1 if entity['uses'] else 0)
        self.write(address + 0x22, '<h', model_id)
        self.uc.mem_write(address + 0x36, b'\x01')
        for x, y in base.building_sectors(matrix, entity['col']['model']):
            head_address = base.SECTORS + (y * 120 + x) * 8
            head, = self.read(head_address, '<I')
            self.write(head_address, '<I', self.alloc(struct.pack('<2I', address, head)))
        self.buildings.append(address)
        return address

    # --- the car ---

    def create_car(self, vehicle, handling_index, position, heading, quad=False):
        """CAutomobile as its constructor (0x6B0A90) and the CVehicle and CPhysical
        constructors leave the fields the physics reads, with the driver in (STATUS_PLAYER),
        then the original CAutomobile::SetupSuspensionLines. A quad then takes what
        CQuadBike::CQuadBike (0x6CE370) writes."""
        colmodel = collision_models_oracle.build(self, vehicle['model'], [])
        info = self.alloc(bytes(0x400))
        self.write(info, '<I', MODEL_VTABLE)
        self.write(info + 0x14, '<I', colmodel)
        self.write(info + 0x40, '<2f', vehicle['wheelSizeFront'], vehicle['wheelSizeRear'])
        self.write(info + 0x4A, '<h', handling_index)
        model_id = vehicle['modelId']
        self.write(base.MODEL_INFO_PTRS + 4 * model_id, '<I', info)
        self.wheels = vehicle['wheels']
        handling = HANDLING + 20 + 224 * handling_index
        car = self.alloc(bytes(QUAD_SIZE if quad else AUTOMOBILE_SIZE))
        mat = self.alloc(bytes(0x48))
        c, s = f32(math.cos(heading)), f32(math.sin(heading))
        self.uc.mem_write(mat, struct.pack('<16f', c, s, 0, 0, -s, c, 0, 0, 0, 0, 1, 0, *position, 0))
        self.write(car, '<I', QUAD_VTABLE if quad else AUTOMOBILE_VTABLE)
        self.write(car + 0x14, '<I', mat)
        self.write(car + 0x1C, '<I', 1)                 # bUsesCollision
        self.write(car + 0x22, '<h', model_id)
        self.uc.mem_write(car + 0x36, bytes([2]))        # vehicle, STATUS_PLAYER
        self.write(car + 0x40, '<I', 0x10000002)         # bApplyGravity, bCanBeCollidedWith
        mass, = self.read(handling + 4, '<f')
        turn_mass, = self.read(handling + 0xC, '<f')
        drag, = self.read(handling + 0x10, '<f')
        com = self.read(handling + 0x14, '<3f')
        buoyancy, = self.read(handling + 0x24, '<f')
        self.write(car + 0x8C, '<3f', mass, turn_mass, 1.0)
        # 0x6B1083: drag above 0.01 is divided by 1000 and halved.
        self.write(car + 0x98, '<f', f32(f32(drag / f32(1000.0)) * 0.5) if drag > f32(0.01) else drag)
        self.write(car + 0x9C, '<f', f32(0.05))
        self.write(car + 0xA0, '<f', buoyancy)
        self.write(car + 0xA4, '<3f', *com)
        self.write(car + 0x12C, '<f', 1.0)
        self.write(car + 0x384, '<I', handling)
        # m_pFlyingHandlingData (+0x388): cHandlingDataMgr::GetFlyingPointer (0x6F52D0) of the car's id.
        self.write(car + 0x388, '<I', self.flying_pointer(handling_index))
        flags, = self.read(handling + 0xD0, '<I')
        self.write(car + 0x38C, '<I', flags)
        model_flags, = self.read(handling + 0xCC, '<I')
        self.uc.mem_write(car + 0x424, b'\xff')             # m_autoPilot.m_vehicleRecordingId
        # bEngineOn, bIsHandbrakeOn, bFreebies; bIsVan, bIsBus, bIsBig, bLowVehicle from the
        # model flags (0x6B0C33).
        van_bits = (model_flags & 1) | (model_flags & 2) | (4 if model_flags & 8 else 0) | (8 if model_flags & 4 else 0)
        self.write(car + 0x428, '<2I', 0x30 | 0x80 | van_bits << 8, 0)
        self.write(car + 0x458, '<f', 1.0)
        self.uc.mem_write(car + 0x488, b'\x08')
        self.uc.mem_write(car + 0x48B, b'\xff')             # m_vehicleSpecialColIndex
        self.uc.mem_write(car + 0x4B4, b'\x01')             # m_nCurrentGear
        self.write(car + 0x4C0, '<f', 1000.0)
        self.write(car + 0x574, '<I', 0x48484848)         # CVehicle: SetCollisionLighting(0x48) (0x6D624B)
        self.write(car + 0x5A0, '<f', f32(0.5))             # m_damageManager.m_fWheelDamageEffect
        self.write(car + 0x7D4, '<8f', *([1.0] * 8))       # suspension compression, previous
        self.write(car + 0x804, '<f', 20.0)                 # m_fBrakeCount
        self.write(car + 0x8A0, '<2f', 1.0, 1.0)            # m_fCarTraction, m_fTireTemperature
        self.driver = self.alloc(bytes(0x7A0))
        self.write(self.driver + 0x530, '<i', 50)           # PEDSTATE_DRIVING
        self.write(self.driver + 0x598, '<i', 0)            # player 1
        self.write(self.driver + 0x47C, '<I', self.alloc(bytes(0x400)))
        self.write(car + 0x460, '<I', self.driver)
        self.car = car
        self.quad = quad
        self.call(SETUP_SUSPENSION_LINES, ecx=car)
        if quad:
            self.write(car + 0x988, '<I', self.bike_pointer(handling_index))  # m_pHandling
            self.write(car + 0x594, '<I', 2)                                   # VEHICLE_QUAD
            self.write(car + 0x98C, '<I', 10)                                  # m_rideAnimData.m_nAnimGroup
            self.write(car + 0x9A8, '<f', 1.0)
        return car

    def bike_pointer(self, handling_index):
        return BIKE_HANDLING + 0x40 * (handling_index & 0xFF)

    def state(self, car):
        index = lambda p: self.buildings.index(p) if p in self.buildings else (-1 if p == 0 else -9)
        mat, = self.read(car + 0x14, '<I')
        values = [hexes(self.read(mat, '<3f4x3f4x3f4x3f')), hexes(self.read(car + 0x44, '<12f')),
                  hexes(self.read(car + 0xA4, '<3f'))]
        values.append(' '.join(f'{v:08x}' for v in (self.read(car + 0x1C, '<I')[0], self.read(car + 0x40, '<I')[0],
                                                     *self.read(car + 0x428, '<2I'))))
        values.append(hexes(self.read(car + 0x7D4, '<12f')))
        for i in range(4):
            point = self.read(car + 0x724 + 0x2C * i, '<3f4x3f4x6B2xf')
            values.append(hexes(point[:6]) + ' ' + ' '.join(map(str, point[6:12])) + ' ' + hexes(point[12:]))
        values.append(hexes(self.read(car + 0x828, '<12f')))
        values.append(' '.join(map(str, self.read(car + 0x968, '<4I'))))
        values.append(hexes(self.read(car + 0x494, '<4f')))
        gear, = self.read(car + 0x4B4, '<B')
        values.append(f'{gear} ' + hexes(self.read(car + 0x4B8, '<2f') + self.read(car + 0x808, '<2f')))
        values.append(hexes(self.read(car + 0x7F4, '<5f')))
        values.append(' '.join(map(str, self.read(car + 0x960, '<3B'))) + ' ' + str(self.read(car + 0xB8, '<B')[0]))
        values.append(hexes(self.read(car + 0x8A0, '<2f')))
        values.append(str(self.read(car + 0xB9, '<B')[0]) + ' ' +
                      ' '.join(str(index(p)) for p in self.read(car + 0xBC, '<6I')))
        values.append(str(self.read(car + 0x3C, '<I')[0]) + ' ' + hexes(self.read(car + 0xD8, '<f')) + ' ' +
                      str(index(self.read(car + 0xDC, '<I')[0])) + ' ' + str(self.read(car + 0xF8, '<H')[0]))
        values.append(hexes(self.read(car + 0xE0, '<6f') + self.read(car + 0xD4, '<f')))
        values.append(f"{self.read(car + 0xBA, '<B')[0]} {index(self.read(car + 0x48C, '<I')[0])} "
                      f"{self.read(car + 0x86A, '<B')[0]}")
        values.append(hexes(self.read(car + 0xA0, '<f') + self.read(car + 0x898, '<2f') + self.read(car + 0x58C, '<f')))
        values.append(' '.join(map(str, self.read(car + 0x574, '<4B') + self.read(car + 0x810, '<4I') +
                                   self.read(car + 0x868, '<B'))))
        if self.quad:
            # CQuadBike: m_rideAnimData.m_fAnimLean (+0x994) and the lean input (+0x99C).
            values.append('q ' + hexes(self.read(car + 0x994, '<f') + self.read(car + 0x99C, '<f')))
        return ' '.join(values)

    def model_line(self, car):
        """The car's collision bounds, suspension lines and spheres as SetupSuspensionLines left them."""
        info, = self.read(base.MODEL_INFO_PTRS + 4 * self.read(car + 0x22, '<h')[0], '<I')
        colmodel, = self.read(info + 0x14, '<I')
        coldata, = self.read(colmodel + 0x2C, '<I')
        lines, = self.read(coldata + 0x10, '<I')
        values = self.read(colmodel, '<10f')
        for i in range(4):
            values += self.read(lines + 0x20 * i, '<3f4x3f')
        sphere_data, = self.read(coldata + 8, '<I')
        spheres = [self.read(sphere_data + 20 * i, '<4f') for i in range(self.read(coldata, '<h')[0])]
        return hexes(values) + ' ' + ' '.join(hexes(s) for s in spheres)

    def safe(self, car):
        return self.read(car + 0x1C, '<I')[0] & 0x20

    def set_stuck(self, car):
        value, = self.read(car + 0x1C, '<I')
        self.write(car + 0x1C, '<I', value | 0x10)

    def run_fragment(self, start, end, registers, ret=False):
        self.uc.mem_write(STACK - 0x400, bytes(0x800))
        self.uc.reg_write(UC_X86_REG_ESP, STACK - 0x200)
        if ret:
            self.uc.mem_write(STACK - 0x200, struct.pack('<I', RETURN))
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        for register, value in registers.items():
            self.uc.reg_write(register, value)
        self.uc.emu_start(start, end, count=200_000_000)
        if self.uc.reg_read(UC_X86_REG_EIP) != end:
            raise RuntimeError(f'fragment {start:x} did not reach {end:x}')

    def trace(self, car, label):
        if self.tracing:
            print(f'{label}: {self.state(car)}')
            for i in range(8):
                v = self.read(0xB73710 + 0x2C * i, '<3f4x3f4x6B2xf')
                print('   cp', hexes(v[:6] + (v[12],)), *v[6:12])

    def frame(self, car, time_step, time_ms, frame_number, pad):
        self.write(base.TIME_STEP, '<f', time_step)
        self.write(base.TIME_MS, '<I', time_ms)
        self.write(base.FRAME_COUNTER, '<I', frame_number)
        self.uc.mem_write(base.SLOW_MOTION, b'\0')
        self.pad = pad
        self.call(QUAD_PROCESS_CONTROL if self.quad else PROCESS_CONTROL, ecx=car)
        self.trace(car, 'control')
        self.uc.mem_write(base.NO_MORE_TORQUE, b'\0')
        if not self.safe(car):
            self.call(PROCESS_COLLISION, ecx=car)
            self.trace(car, 'collision')
        self.uc.mem_write(base.NO_MORE_TORQUE, b'\1')
        for _ in range(4):
            if not self.safe(car):
                self.call(PROCESS_COLLISION, ecx=car)
                self.trace(car, 'collision')
        if not self.safe(car):
            self.set_stuck(car)
            self.call(PROCESS_COLLISION, ecx=car)
            self.trace(car, 'stuck collision')
            if not self.safe(car):
                self.set_stuck(car)
        self.uc.mem_write(base.SECOND_SHIFT, b'\0')
        if not self.safe(car):
            self.call(PROCESS_SHIFT, ecx=car)
            self.trace(car, 'shift')
            if not self.safe(car):
                self.set_stuck(car)
        self.uc.mem_write(base.SECOND_SHIFT, b'\1')
        if not self.safe(car):
            self.call(PROCESS_SHIFT, ecx=car)
            self.trace(car, 'second shift')
            if not self.safe(car):
                self.set_stuck(car)
                if (self.read(car + 0x36, '<B')[0] & 0xF8) == 0:
                    self.uc.mem_write(STACK, struct.pack('<I', RETURN))
                    self.uc.reg_write(UC_X86_REG_ESP, STACK + 4)
                    self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
                    self.uc.reg_write(UC_X86_REG_ESI, car)
                    self.uc.emu_start(base.WORLD_STUCK_DAMP[0], base.WORLD_STUCK_DAMP[1], count=1_000_000)
                    self.trace(car, 'stuck damping')
        # CAutomobile::PreRender, physics part.
        info, = self.read(base.MODEL_INFO_PTRS + 4 * self.read(car + 0x22, '<h')[0], '<I')
        coldata, = self.read(self.read(info + 0x14, '<I')[0] + 0x2C, '<I')
        if self.read(car + 0x42B, '<B')[0] & 1 and self.read(car + 0x594, '<I')[0] != 1:
            self.call(DO_BURST, ecx=car)
            self.run_fragment(*WHEEL_POSITIONS, {UC_X86_REG_ESI: car, UC_X86_REG_EDI: coldata})
        self.run_fragment(*WHEEL_ROTATION, {UC_X86_REG_ESI: car})
        self.trace(car, 'prerender')


VEHICLES = ['greenwoo', 'admiral', 'sultan', 'glendale', 'stratum', 'blistac']
AREAS = [13, 14, 15, 21, 22, 23]


def scene_inputs(rng, mode, frames):
    """The pad program of a scene: (steering left/right, up/down, accelerate, brake, handbrake)."""
    program = []
    lr = ud = accelerate = brake = handbrake = 0
    for frame in range(frames):
        if mode == 'straight':
            accelerate, brake = (255, 0) if frame < 110 else (0, 255)
            lr = 0
        elif mode == 'turns':
            accelerate = 200 if frame % 60 < 45 else 0
            if frame % 30 == 0:
                lr = rng.choice([-128, -90, -40, 40, 90, 128])
        elif mode == 'handbrake':
            accelerate = 255 if frame < 90 else 0
            handbrake = 1 if 90 <= frame < 140 else 0
            if frame == 80:
                lr = rng.choice([-128, 128])
        elif mode == 'reverse':
            accelerate, brake = (0, 255) if frame < 100 else (255, 0)
            if frame % 40 == 0:
                lr = rng.choice([-128, 0, 128])
        elif mode == 'lean':
            # The quad's rider leaning back and forward at speed, with the brake now and then
            # (CQuadBike::ProcessAI's wheelie and stoppie pushes).
            accelerate = 255 if frame % 80 < 60 else 0
            brake = 255 if frame % 80 >= 65 else 0
            if frame % 25 == 0:
                ud = rng.choice([-128, -128, 0, 128, 128])
            if frame % 50 == 0:
                lr = rng.choice([-128, 0, 0, 128])
        else:  # random
            if frame % rng.choice([10, 20, 35]) == 0:
                lr = rng.choice([-128, -64, 0, 0, 64, 128])
                ud = rng.choice([-128, 0, 0, 128])
                accelerate = rng.choice([0, 0, 128, 255, 255])
                brake = rng.choice([0, 0, 0, 255, 180])
                handbrake = int(rng.random() < 0.15)
        program.append((lr, ud, accelerate, brake, handbrake))
    return program


def prepare(args):
    entities, inputs = objects_oracle.load_world(args.content)
    buildings = [e for e in entities if e['info'] is None]
    grid = {}
    for entity in buildings:
        grid.setdefault((int(entity['centre'][0] // 50), int(entity['centre'][1] // 50)), []).append(entity)
    points = vehicle_nodes(args.content, AREAS)
    vehicles = {name: vehicle_glb.load_vehicle(args.content / 'vehicles' / f'{name}.glb') for name in VEHICLES}
    oracle = VehicleOracle(args.exe)
    oracle.run_static_initialisers(args.exe)
    oracle.load_surfaces(args.content / 'data')
    oracle.load_handling(args.content / 'data')
    oracle.install_hooks()
    rng = random.Random(0x56454849)
    mark = oracle.top
    frames = touching = walls = cheat_scenes = fly_scenes = quad_scenes = 0
    quad_vehicle = vehicle_glb.load_vehicle(args.content / 'vehicles' / 'quad.glb')
    modes = {}
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        for scene in range(args.scenes + args.cheat_scenes + args.fly_scenes + args.quad_scenes):
            oracle.top = mark
            oracle.clear_scene()
            x, y, z, heading = rng.choice(points)
            heading = f32(heading + (rng.uniform(-0.6, 0.6) if scene % 4 == 3 else 0.0))
            chosen = []
            cx, cy = int(x // 50), int(y // 50)
            for gx in range(cx - 4, cx + 5):
                for gy in range(cy - 4, cy + 5):
                    for e in grid.get((gx, gy), []):
                        if math.hypot(e['centre'][0] - x, e['centre'][1] - y) - e['col']['model']['sphereRadius'] \
                                < args.radius:
                            chosen.append(e)
            name = VEHICLES[scene % len(VEHICLES)] if scene % 3 else rng.choice(VEHICLES[:2])
            vehicle = vehicles[name]
            # The --quad-scenes after the flying ones drive CQuadBike (QUAD, 471) without cheats.
            quad = scene >= args.scenes + args.cheat_scenes + args.fly_scenes
            if quad:
                name, vehicle = 'quad', quad_vehicle
                quad_scenes += 1
            index = oracle.handling_index(vehicle['handling'])
            mode = ['straight', 'turns', 'handbrake', 'reverse', 'random', 'random'][scene % 6]
            if scene >= args.scenes + args.cheat_scenes + args.fly_scenes and scene % 2 == 0:
                mode = 'lean'
            modes[mode] = modes.get(mode, 0) + 1
            fat = f32(rng.choice([1.0, 1.0, 0.75, 1.25]))
            oracle.write(FLOAT_STUB + 0x10, '<f', fat)
            out.write(f'scene {scene} {name} {index} {mode} {bits(fat):08x} {len(chosen)}\n')
            # The scenes after --scenes run with the cheat flags PerfectHandling (0x96914C) and
            # AllCarsHaveNitro (0x969165); the horn (BoostJumpControl) and the fire button
            # (NitrousControl) go down every `period` frames.
            # The --fly-scenes after them run with CarsFly (0x969160) alone: CAutomobile::
            # ProcessFlyingCarStuff (0x6A8500) flies the car with FlyingControl(FLIGHTMODEL_PLANE).
            extra = -1 if quad else scene - args.scenes
            fly = int(extra >= args.cheat_scenes)
            perfect = int(extra >= 0 and not fly and extra % 3 != 1)
            nitro = int(extra >= 0 and not fly and extra % 3 != 0)
            period = 47
            oracle.uc.mem_write(0x96914C, bytes([perfect]))
            oracle.uc.mem_write(0x969165, bytes([nitro]))
            oracle.uc.mem_write(0x969160, bytes([fly]))
            if extra >= 0:
                cheat_scenes += not fly
                fly_scenes += fly
                out.write(f'cheats {perfect} {nitro} {period} {fly}\n')
            m = vehicle['model']
            out.write(f"vehicle {vehicle['modelId']} " + hexes((vehicle['wheelSizeFront'], vehicle['wheelSizeRear'])) + ' ' +
                      ' '.join(hexes(w) for w in vehicle['wheels']) + ' ' +
                      hexes(m['boxMin'] + m['boxMax'] + m['sphereCentre'] + (m['sphereRadius'],)) +
                      f" {len(m['spheres'])} " + ' '.join(hexes(s['centre'] + (s['radius'],)) + ' ' +
                                                         ' '.join(map(str, s['surface'])) for s in m['spheres']) +
                      f" {len(m['vertices'])} " + ' '.join(' '.join(map(str, v)) for v in m['vertices']) +
                      f" {len(m['triangles'])} " + ' '.join(' '.join(map(str, f)) for f in m['triangles']) + '\n')
            out.write('handling ' + ' '.join(f'{w:08x}' for w in oracle.read(HANDLING + 20 + 224 * index, '<56I')) + '\n')
            if quad:
                out.write('quad ' + ' '.join(f'{w:08x}' for w in oracle.read(oracle.bike_pointer(index), '<16I')) + '\n')
            if fly:
                out.write('flying ' + ' '.join(f'{w:08x}' for w in oracle.read(oracle.flying_pointer(index), '<22I')) +
                          '\n')
            # Statics a new VehiclePhysicsWorld starts from: ProcessWheel's "already skidding"
            # and CAutomobile's line contact points.
            oracle.uc.mem_write(0xC1CDAC, b'\0')
            oracle.uc.mem_write(0xC1BFF8, bytes(4 * 0x2C))
            # and CWorld::bNoMoreCollisionTorque as before the first CWorld::Process.
            oracle.uc.mem_write(base.NO_MORE_TORQUE, b'\0')
            for e in chosen:
                oracle.add_building(e)
                out.write(f"building {e['col']['file']} {e['col']['name']} {int(e['uses'])} " +
                          ' '.join(f'{bits(v):08x}' for row in e['matrix'] for v in row) + '\n')
            drop = rng.uniform(0.6, 1.2) if scene % 5 else rng.uniform(1.5, 3.0)
            position = (f32(x), f32(y), f32(z + drop))
            car = oracle.create_car(vehicle, index, position, heading, quad)
            if scene % 4 == 1 or fly:
                speed = rng.uniform(0.2, 0.7)
                oracle.write(car + 0x44, '<3f', f32(-math.sin(heading) * speed), f32(math.cos(heading) * speed), 0.0)
            out.write('car ' + hexes(position + (heading,)) + ' ' + hexes(oracle.read(car + 0x44, '<3f')) + '\n')
            out.write('setup ' + oracle.state(car) + '\n')
            out.write('lines ' + oracle.model_line(car) + '\n')
            base_step = rng.choice([1.0, 1.0, 1.0, 0.5, 1.6666666, 2.0])
            time_ms = rng.randrange(0, 1 << 30)
            program = scene_inputs(rng, mode, args.frames)
            for frame in range(args.frames):
                time_step = f32(base_step * (rng.uniform(0.8, 1.2) if frame % 7 == 3 else 1.0))
                time_ms = (time_ms + int(time_step * 20)) & 0xFFFFFFFF
                lr, ud, accelerate, brake, handbrake = program[frame]
                pad = {'lr': lr & 0xFFFF, 'ud': ud & 0xFFFF, 'accelerate': accelerate, 'brake': brake,
                       'handbrake': handbrake}
                if extra >= 0 and not fly and frame % period == period - 1:
                    pad['horn'] = 1
                    pad['fire'] = 1
                if fly and frame % 50 >= 40:
                    pad['gunud'] = (-128 if (frame // 50) % 2 else 128) & 0xFFFF
                oracle.tracing = args.trace == f'{scene}:{frame}'
                oracle.frame(car, time_step, time_ms, frame, pad)
                state = oracle.state(car)
                frames += 1
                touching += any(v < 1.0 for v in oracle.read(car + 0x7E4, '<4f'))
                walls += bool(oracle.read(car + 0x1C, '<I')[0] & 0x1000)
                gunud = pad.get('gunud', 0)
                gunud = gunud - 0x10000 if gunud & 0x8000 else gunud
                out.write(f'step {bits(time_step):08x} {time_ms} {lr} {ud} {accelerate} {brake} {handbrake} '
                          + (f'g {gunud} ' if fly else '') + f'= {state}\n')
    identity = {'executable_sha256': base.EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'scenes': args.scenes,
                'cheat_scenes': cheat_scenes, 'fly_scenes': fly_scenes, 'quad_scenes': quad_scenes,
                'frames': frames, 'frames_with_wheels_on_ground': touching, 'frames_hitting_walls': walls,
                'modes': modes, 'rand_calls': oracle.rand_calls, 'vehicles': VEHICLES,
                'inputs_sha256': {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in inputs[:4]},
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'state_fields': STATE_FIELDS,
                'method': 'Unicorn x86, x87 PC=24; original CAutomobile::ProcessControl, ProcessCollision, '
                          'ProcessShift, SetupSuspensionLines, DoBurstAndSoftGroundRatios, CQuadBike::ProcessControl and the wheel parts of '
                          'PreRender with every routine they reach, services in SKIPS replaced'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{args.scenes} scenes, {frames} frames, {touching} with wheels on the ground, {walls} hitting walls, '
          f'rand calls {oracle.rand_calls}, modes {modes}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--scenes', type=int, default=60)
    parser.add_argument('--cheat-scenes', type=int, default=12)
    parser.add_argument('--fly-scenes', type=int, default=8)
    parser.add_argument('--quad-scenes', type=int, default=12)
    parser.add_argument('--frames', type=int, default=200)
    parser.add_argument('--radius', type=float, default=110.0)
    parser.add_argument('--trace', default='', help='scene:frame whose stages are printed')
    prepare(parser.parse_args())
