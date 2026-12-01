"""Run the 1.0 US boat physics in Unicorn on the player's own water, map and boats.

Each scene loads the water (data/water.dat through the original CWaterLevel loader) and the
buildings of the real map around a point of open water or a pier, then drives one boat from
content/vehicles frame by frame the way the game steps it: CBoat::ProcessControl (0x6F1770,
with CVehicle::ProcessBoatControl 0x6DBCE0 and cBuoyancy::ProcessBuoyancyBoat 0x6C3030), the
CWorld::Process collision passes (CPhysical::ProcessCollision 0x54DFB0 until in a safe
position, a stuck pass, two ProcessShift 0x54DB10 passes and the stuck-player damping). The
waves move with the scene's clock, water time offset and wavyness.

The player's pad is replaced as in prepare_vehicle_oracle.py; the services listed in SKIPS
(audio, wake trail, alarms, explosions, fixed guns, drive-by, the driver's breath) are
replaced. Only generated fixture data is written.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import struct

import prepare_ped_objects_oracle as objects_oracle
import prepare_ped_physics_oracle as base
import prepare_vehicle_oracle as car
from prepare_collision_oracle import RETURN, STACK
from prepare_ped_physics_oracle import bits, f32
from prepare_vehicle_oracle import HANDLING, MODEL_VTABLE, VehicleOracle, hexes
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_FPCW, UC_X86_REG_ESI
import vehicle_glb

BOAT_VTABLE = 0x8721A0
BOAT_SIZE = 0x7E8
BOAT_PROCESS_CONTROL = 0x6F1770
GET_FLYING_POINTER = 0x6F52D0
GET_BOAT_POINTER = 0x6F5300
WATER_INIT = 0x6EAE80
WATER_INIT_STOP = 0x6EB5F4
GET_WATER_LEVEL = 0x6EB690
WATER_TIME_OFFSET = 0xC228A4
WAVYNESS = 0xC812E8
BUOYANCY_WATER_LEVEL = 0xC1C8F4
BUOYANCY_IMMERSION = 0xC1C94C
PADS = 0xB73458

# Boat-only services skipped (address: bytes popped by ret, value in EAX).
BOAT_SKIPS = {
    0x6F0E20: (0, 0),     # CBoat::PruneWakeTrail
    0x6D1340: (0, 0),     # CVehicle::ProcessDelayedExplosion
    0x6D21F0: (0, 0),     # CVehicle::ProcessCarAlarm
    0x73F400: (0, 0),     # CVehicle::DoFixedMachineGuns
    0x6F2550: (0xC, 0),   # CBoat::AddWakePoint
    0x4F6420: (8, 0),     # CAEVehicleAudioEntity::AddAudioEvent(event, volume)
    0x60A8D0: (8, 0),     # CPlayerPed::HandlePlayerBreath
}

BOATS = ['squalo', 'speeder', 'reefer', 'tropic', 'coastg', 'dinghy', 'marquis', 'jetmax', 'launch', 'predator']
# Water near the shore of Los Santos and San Fierro: beaches, piers, docks, the bay.
CENTRES = [(360.0, -1950.0), (840.0, -2080.0), (2500.0, -2650.0), (2800.0, -2350.0), (150.0, -1880.0),
           (-1550.0, 1300.0), (-2100.0, 1450.0), (-1700.0, 200.0), (1000.0, -2300.0), (-2400.0, 2300.0)]


class BoatOracle(VehicleOracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.boat = 0

    def load_water(self, data):
        # CMaths::InitMathsTables (0x59AC90): the sine table the waves read.
        self.call(0x59AC90)
        stop = self.uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, _: uc.reg_write(UC_X86_REG_EIP, RETURN),
                                begin=WATER_INIT_STOP, end=WATER_INIT_STOP)
        self.load_text(WATER_INIT, (data / 'water.dat').read_text(), 0)
        self.uc.hook_del(stop)

    def water_level(self, x, y, z):
        """CWaterLevel::GetWaterLevel(x, y, z, &level, touching, null)."""
        self.write(0x3020000, '<f', 0.0)
        found = self.call(GET_WATER_LEVEL, bits(x), bits(y), bits(z), 0x3020000, 1, 0) & 0xFF
        return found, self.read(0x3020000, '<f')[0]

    def install_boat_hooks(self):
        def ret(uc, pop, value):
            sp = uc.reg_read(UC_X86_REG_ESP)
            address, = struct.unpack('<I', uc.mem_read(sp, 4))
            uc.reg_write(UC_X86_REG_EAX, value & 0xFFFFFFFF)
            uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
            uc.reg_write(UC_X86_REG_EIP, address)

        def skip(uc, address, size, _):
            ret(uc, *BOAT_SKIPS[address])
        for address in BOAT_SKIPS:
            self.uc.hook_add(UC_HOOK_CODE, skip, begin=address, end=address)
        # CPlayerPed::GetPadFromPlayer: pad 0 (its getters are replaced anyway).
        self.uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, _: ret(uc, 0, PADS), begin=0x609560, end=0x609560)
        # CStats::GetPercentageProgress (cdecl, st0): 0 %.
        self.uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, _: uc.reg_write(UC_X86_REG_EIP, car.FLOAT_STUB + 0x20),
                         begin=0x5591E0, end=0x5591E0)
        self.uc.mem_write(car.FLOAT_STUB + 0x20, b'\xd9\xee\xc3')  # fldz; ret

    def create_boat(self, vehicle, handling_index, position, heading):
        """CBoat as its constructor (0x6F2940) and the CVehicle and CPhysical constructors leave
        the fields the physics reads, with the driver in (STATUS_PLAYER)."""
        import collision_models_oracle
        colmodel = collision_models_oracle.build(self, vehicle['model'], [])
        info = self.alloc(bytes(0x400))
        self.write(info, '<I', MODEL_VTABLE)
        self.write(info + 0x14, '<I', colmodel)
        self.write(info + 0x4A, '<h', handling_index)
        model_id = vehicle['modelId']
        self.write(base.MODEL_INFO_PTRS + 4 * model_id, '<I', info)
        handling = HANDLING + 20 + 224 * handling_index
        boat = self.alloc(bytes(BOAT_SIZE))
        mat = self.alloc(bytes(0x48))
        c, s = f32(math.cos(heading)), f32(math.sin(heading))
        self.uc.mem_write(mat, struct.pack('<16f', c, s, 0, 0, -s, c, 0, 0, 0, 0, 1, 0, *position, 0))
        self.write(boat, '<I', BOAT_VTABLE)
        self.write(boat + 0x14, '<I', mat)
        self.write(boat + 0x1C, '<I', 1)                 # bUsesCollision
        self.write(boat + 0x22, '<h', model_id)
        self.uc.mem_write(boat + 0x36, bytes([2]))       # vehicle, STATUS_PLAYER
        # bApplyGravity, bCanBeCollidedWith; bTouchingWater, bSubmergedInWater (0x6F2B07).
        self.write(boat + 0x40, '<I', 0x10000002 | 0x08000100)
        mass, = self.read(handling + 4, '<f')
        turn_mass, = self.read(handling + 0xC, '<f')
        drag, = self.read(handling + 0x10, '<f')
        com = self.read(handling + 0x14, '<3f')
        buoyancy, = self.read(handling + 0x24, '<f')
        self.write(boat + 0x8C, '<3f', mass, f32(turn_mass * f32(0.5)), 1.0)
        self.write(boat + 0x98, '<f', f32(f32(drag / f32(1000.0)) * 0.5) if drag > f32(0.01) else drag)
        self.write(boat + 0x9C, '<f', f32(0.1))
        self.write(boat + 0xA0, '<f', buoyancy)
        self.write(boat + 0xA4, '<3f', *com)
        self.write(boat + 0x12C, '<f', 1.0)
        self.write(boat + 0x384, '<I', handling)
        self.write(boat + 0x388, '<I', self.call(GET_FLYING_POINTER, handling_index, ecx=HANDLING))
        flags, = self.read(handling + 0xD0, '<I')
        self.write(boat + 0x38C, '<I', flags)
        self.uc.mem_write(boat + 0x424, b'\xff')         # m_autoPilot.m_vehicleRecordingId
        self.write(boat + 0x428, '<2I', 0x30 | 0x80, 0)  # bEngineOn, bIsHandbrakeOn, bFreebies
        self.write(boat + 0x458, '<f', 1.0)
        self.uc.mem_write(boat + 0x488, b'\x08')
        self.uc.mem_write(boat + 0x48B, b'\xff')
        self.write(boat + 0x4C0, '<f', 1000.0)
        self.write(boat + 0x574, '<I', 0x48484848)
        self.write(boat + 0x590, '<2I', 5, 5)           # VEHICLE_TYPE_BOAT, subtype
        self.uc.mem_write(boat + 0x5AC, b'\x07')         # in water, engine in water, locked to XY
        self.write(boat + 0x5F8, '<I', self.call(GET_BOAT_POINTER, handling_index, ecx=HANDLING))
        self.write(boat + 0x5FC, '<I', 0xC61C3FF6)        # -10000 as the constructor writes it
        self.write(boat + 0x640, '<f', 7.0)
        self.driver = self.alloc(bytes(0x7A0))
        self.write(self.driver + 0x530, '<i', 50)        # PEDSTATE_DRIVING
        self.write(self.driver + 0x598, '<i', 0)         # player 1
        self.write(self.driver + 0x47C, '<I', self.alloc(bytes(0x400)))
        self.write(self.driver + 0x480, '<I', self.alloc(bytes(0x400)))  # player data: no wanted level
        self.write(boat + 0x460, '<I', self.driver)
        self.car = self.boat = boat
        return boat

    def boat_state(self, boat):
        index = lambda p: self.buildings.index(p) if p in self.buildings else (-1 if p == 0 else -9)
        mat, = self.read(boat + 0x14, '<I')
        values = [hexes(self.read(mat, '<3f4x3f4x3f4x3f')), hexes(self.read(boat + 0x44, '<12f')),
                  hexes(self.read(boat + 0xA4, '<3f'))]
        values.append(' '.join(f'{v:08x}' for v in (self.read(boat + 0x1C, '<I')[0], self.read(boat + 0x40, '<I')[0],
                                                     *self.read(boat + 0x428, '<2I'))))
        values.append(hexes(self.read(boat + 0x494, '<4f') + self.read(boat + 0x58C, '<f') +
                            self.read(boat + 0x4C0, '<f') + self.read(boat + 0xA0, '<f')))
        values.append(hexes(self.read(boat + 0x5A4, '<f')) + f" {self.read(boat + 0x5AC, '<B')[0]} " +
                      hexes(self.read(boat + 0x5FC, '<f') + self.read(boat + 0x630, '<3f') +
                            self.read(boat + 0x640, '<f')))
        values.append(str(self.read(boat + 0xB9, '<B')[0]) + ' ' +
                      ' '.join(str(index(p)) for p in self.read(boat + 0xBC, '<6I')))
        values.append(str(self.read(boat + 0x3C, '<I')[0]) + ' ' + hexes(self.read(boat + 0xD8, '<f')) + ' ' +
                      str(index(self.read(boat + 0xDC, '<I')[0])) + ' ' + str(self.read(boat + 0xF8, '<H')[0]))
        values.append(hexes(self.read(boat + 0xE0, '<6f') + self.read(boat + 0xD4, '<f')))
        values.append(str(self.read(boat + 0xBA, '<B')[0]))
        values.append(hexes(self.read(BUOYANCY_WATER_LEVEL, '<f') + self.read(BUOYANCY_IMMERSION, '<f')))
        return ' '.join(values)

    def boat_trace(self, boat, label):
        if self.tracing:
            print(f'{label}: {self.boat_state(boat)}')

    def boat_frame(self, boat, time_step, time_ms, frame_number, pad):
        self.write(base.TIME_STEP, '<f', time_step)
        self.write(base.TIME_MS, '<I', time_ms)
        self.write(base.FRAME_COUNTER, '<I', frame_number)
        self.uc.mem_write(base.SLOW_MOTION, b'\0')
        self.pad = pad
        self.call(BOAT_PROCESS_CONTROL, ecx=boat)
        self.boat_trace(boat, 'control')
        self.uc.mem_write(base.NO_MORE_TORQUE, b'\0')
        if not self.safe(boat):
            self.call(car.PROCESS_COLLISION, ecx=boat)
        self.uc.mem_write(base.NO_MORE_TORQUE, b'\1')
        for _ in range(4):
            if not self.safe(boat):
                self.call(car.PROCESS_COLLISION, ecx=boat)
                self.boat_trace(boat, 'collision')
        if not self.safe(boat):
            self.set_stuck(boat)
            self.call(car.PROCESS_COLLISION, ecx=boat)
            if not self.safe(boat):
                self.set_stuck(boat)
        self.uc.mem_write(base.SECOND_SHIFT, b'\0')
        if not self.safe(boat):
            self.call(car.PROCESS_SHIFT, ecx=boat)
            if not self.safe(boat):
                self.set_stuck(boat)
        self.uc.mem_write(base.SECOND_SHIFT, b'\1')
        if not self.safe(boat):
            self.call(car.PROCESS_SHIFT, ecx=boat)
            if not self.safe(boat):
                self.set_stuck(boat)
                if (self.read(boat + 0x36, '<B')[0] & 0xF8) == 0:
                    self.uc.mem_write(STACK, struct.pack('<I', RETURN))
                    self.uc.reg_write(UC_X86_REG_ESP, STACK + 4)
                    self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
                    self.uc.reg_write(UC_X86_REG_ESI, boat)
                    self.uc.emu_start(base.WORLD_STUCK_DAMP[0], base.WORLD_STUCK_DAMP[1], count=1_000_000)


def scene_inputs(rng, mode, frames):
    program = []
    lr = accelerate = brake = handbrake = 0
    for frame in range(frames):
        if mode == 'straight':
            accelerate, brake = (255, 0) if frame < 150 else (0, 255)
            lr = 0
        elif mode == 'turns':
            accelerate = 220 if frame % 80 < 60 else 0
            if frame % 40 == 0:
                lr = rng.choice([-128, -90, -40, 40, 90, 128])
        elif mode == 'handbrake':
            accelerate = 255 if frame < 120 else 0
            handbrake = 1 if 120 <= frame < 200 else 0
            if frame == 100:
                lr = rng.choice([-128, 128])
        elif mode == 'idle':
            accelerate = brake = lr = 0
        else:  # random
            if frame % rng.choice([10, 25, 40]) == 0:
                lr = rng.choice([-128, -64, 0, 0, 64, 128])
                accelerate = rng.choice([0, 0, 128, 255, 255])
                brake = rng.choice([0, 0, 0, 255, 120])
                handbrake = int(rng.random() < 0.15)
        program.append((lr, 0, accelerate, brake, handbrake))
    return program


def prepare(args):
    entities, inputs = objects_oracle.load_world(args.content)
    buildings = [e for e in entities if e['info'] is None]
    grid = {}
    for entity in buildings:
        grid.setdefault((int(entity['centre'][0] // 50), int(entity['centre'][1] // 50)), []).append(entity)
    boats = {name: vehicle_glb.load_vehicle(args.content / 'vehicles' / f'{name}.glb') for name in BOATS}
    oracle = BoatOracle(args.exe)
    oracle.run_static_initialisers(args.exe)
    oracle.load_surfaces(args.content / 'data')
    oracle.load_handling(args.content / 'data')
    oracle.load_water(args.content / 'data')
    oracle.install_hooks()
    oracle.install_boat_hooks()
    rng = random.Random(0x424F4154)
    mark = oracle.top
    frames = in_water = walls = 0
    modes = {}
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        for scene in range(args.scenes):
            oracle.top = mark
            oracle.clear_scene()
            wavyness = f32(rng.choice([0.0, 0.3, 0.6, 1.0, rng.uniform(0, 1)]))
            offset = rng.randrange(0, 1 << 20)
            time_ms = rng.randrange(0, 1 << 30)
            oracle.write(WAVYNESS, '<f', wavyness)
            oracle.write(WATER_TIME_OFFSET, '<I', offset)
            oracle.write(base.TIME_MS, '<I', time_ms)
            while True:
                cx, cy = rng.choice(CENTRES)
                x, y = f32(cx + rng.uniform(-150, 150)), f32(cy + rng.uniform(-150, 150))
                found, level = oracle.water_level(x, y, 0.0)
                if not found or abs(level) >= 5.0:
                    continue
                if not args.piers or scene % 2 == 0:
                    break
                # With --piers every other scene starts beside a building in the water (a pier,
                # a quay); docs/notes/vehicles-other.ru.md lists how those scenes still differ.
                near = [e for e in grid.get((int(x // 50), int(y // 50)), [])
                        if math.hypot(e['centre'][0] - x, e['centre'][1] - y) < e['col']['model']['sphereRadius'] + 6.0]
                if near:
                    break
            heading = f32(rng.uniform(-math.pi, math.pi))
            chosen = []
            gx0, gy0 = int(x // 50), int(y // 50)
            for gx in range(gx0 - 4, gx0 + 5):
                for gy in range(gy0 - 4, gy0 + 5):
                    for e in grid.get((gx, gy), []):
                        if math.hypot(e['centre'][0] - x, e['centre'][1] - y) - e['col']['model']['sphereRadius'] \
                                < args.radius:
                            chosen.append(e)
            name = BOATS[scene % len(BOATS)]
            vehicle = boats[name]
            index = oracle.handling_index(vehicle['handling'])
            mode = ['straight', 'turns', 'handbrake', 'random', 'idle', 'random'][scene % 6]
            modes[mode] = modes.get(mode, 0) + 1
            out.write(f'scene {scene} {name} {index} {mode} {bits(wavyness):08x} {offset} {len(chosen)}\n')
            m = vehicle['model']
            out.write(f"vehicle {vehicle['modelId']} " +
                      hexes(m['boxMin'] + m['boxMax'] + m['sphereCentre'] + (m['sphereRadius'],)) +
                      f" {len(m['spheres'])} " + ' '.join(hexes(s['centre'] + (s['radius'],)) + ' ' +
                                                         ' '.join(map(str, s['surface'])) for s in m['spheres']) +
                      f" {len(m['vertices'])} " + ' '.join(' '.join(map(str, v)) for v in m['vertices']) +
                      f" {len(m['triangles'])} " + ' '.join(' '.join(map(str, f)) for f in m['triangles']) + '\n')
            out.write('handling ' + ' '.join(f'{w:08x}' for w in oracle.read(HANDLING + 20 + 224 * index, '<56I')) + '\n')
            oracle.uc.mem_write(base.NO_MORE_TORQUE, b'\0')
            oracle.write(BUOYANCY_WATER_LEVEL, '<f', 0.0)
            oracle.write(BUOYANCY_IMMERSION, '<f', 0.0)
            for e in chosen:
                oracle.add_building(e)
                out.write(f"building {e['col']['file']} {e['col']['name']} {int(e['uses'])} " +
                          ' '.join(f'{bits(v):08x}' for row in e['matrix'] for v in row) + '\n')
            drop = rng.choice([0.0, 0.3, 1.0, 2.5])
            position = (x, y, f32(level + drop))
            boat = oracle.create_boat(vehicle, index, position, heading)
            boat_handling, = oracle.read(boat + 0x5F8, '<I')
            out.write('boat ' + hexes(position + (heading,)) + ' ' + hexes(oracle.read(boat_handling, '<15f')) + '\n')
            out.write('setup ' + oracle.boat_state(boat) + '\n')
            base_step = rng.choice([1.0, 1.0, 1.0, 0.5, 1.6666666, 2.0])
            program = scene_inputs(rng, mode, args.frames)
            for frame in range(args.frames):
                time_step = f32(base_step * (rng.uniform(0.8, 1.2) if frame % 7 == 3 else 1.0))
                time_ms = (time_ms + int(time_step * 20)) & 0xFFFFFFFF
                lr, ud, accelerate, brake, handbrake = program[frame]
                pad = {'lr': lr & 0xFFFF, 'ud': ud & 0xFFFF, 'accelerate': accelerate, 'brake': brake,
                       'handbrake': handbrake}
                oracle.tracing = args.trace == f'{scene}:{frame}'
                oracle.boat_frame(boat, time_step, time_ms, frame, pad)
                frames += 1
                in_water += bool(oracle.read(boat + 0x5AC, '<B')[0] & 1)
                walls += bool(oracle.read(boat + 0x1C, '<I')[0] & 0x1000)
                out.write(f'step {bits(time_step):08x} {time_ms} {lr} {ud} {accelerate} {brake} {handbrake} '
                          f'= {oracle.boat_state(boat)}\n')
    identity = {'executable_sha256': base.EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'scenes': args.scenes,
                'frames': frames, 'frames_in_water': in_water, 'frames_hitting_walls': walls, 'modes': modes,
                'rand_calls': oracle.rand_calls, 'boats': BOATS,
                'inputs_sha256': {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in inputs[:4]},
                'water_sha256': hashlib.sha256((args.content / 'data' / 'water.dat').read_bytes()).hexdigest(),
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original CWaterLevel loader, CBoat::ProcessControl, '
                          'ProcessCollision and ProcessShift with every routine they reach, services in SKIPS '
                          'and BOAT_SKIPS replaced'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{args.scenes} scenes, {frames} frames, {in_water} in water, {walls} hitting walls, '
          f'rand calls {oracle.rand_calls}, modes {modes}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--scenes', type=int, default=40)
    parser.add_argument('--frames', type=int, default=300)
    parser.add_argument('--radius', type=float, default=110.0)
    parser.add_argument('--trace', default='', help='scene:frame whose stages are printed')
    parser.add_argument('--piers', action='store_true', help='start every other scene beside a building')
    prepare(parser.parse_args())
