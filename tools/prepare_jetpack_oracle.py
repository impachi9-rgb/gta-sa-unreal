"""Run CTaskSimpleJetPack::ProcessPed of gta_sa.exe 1.0 US in Unicorn over generated flights.

Usage: python tools/prepare_jetpack_oracle.py <gta_sa.exe> <fixture> [--upstream DIR]

Each sequence sets a task, a player ped (matrix, speed, mass, flags, health, headings, player
data, targeted object) and its ped audio entity, then steps ProcessPed (0x6801F0) one to six
times with new pads, time steps, camera and ground heights. Gameplay instructions run
unmodified: ProcessPed, ProcessControlInput (0x67E7B0), ProcessThrust (0x67EF20), DropJetPack
(0x67B660), MakeAbortable (0x67E6E0), CPhysical::ApplyMoveForce (0x5429F0),
CGeneral::GetRadianAngleBetweenPoints / LimitRadianAngle, the CRT pow (SSE2 path) and
CAEPedAudioEntity::UpdateJetPack (0x4E0EE0, on three fake sounds).

Replaced services (their entry points patched to stubs): CPlayerPed::GetPadFromPlayer and the
CPad queries (the case's pad), CPed::IsPlayer, CPed::GetWeaponSkill, CWeaponInfo::GetWeaponInfo
(a fake info), CCamera::GetLookDirection and CalculateGroundHeight (the case's values), rand
(drawn here and written to the fixture), ProcessAnims (returns true: the clump and the idle blend
are the host's), and counters in place of RemoveWeaponWhenEnteringVehicle,
ReplaceWeaponWhenExitingVehicle, CTaskSimplePlayerOnFoot::ProcessPlayerWeapon, FxSystem_c::Kill,
TurnOnJetPack and TurnOffJetPack. CPickups::CreatePickupCoorsCloseToCoors returns its input and
GenerateNewOne is recorded. tests/jetpack_comparison.cpp replays the fixture.
"""
import argparse
import math
from pathlib import Path
import random
import struct

from surfaces_handling_oracle import Oracle, bits, f32, identity
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_MXCSR

SOURCES = {
    'Tasks/TaskTypes/TaskSimpleJetPack.cpp': '8b1eb703de40f0c5077b2377a495ae62c3f2ef6442ffc5d942079bfcb1f5f71b',
    'Tasks/TaskTypes/TaskSimpleJetPack.h': 'b47c90a2c60216d9f35616755b657ec551ed6197b94a4091959a97781afdda81',
    'Audio/Entities/AEPedAudioEntity.cpp': '8083541001084dbd10876fc860a5942f3ba640512885838c2ed8d319ad60f7d4',
}

PROCESS_PED = 0x6801F0
TASK_VTABLE = 0x8705C4
SSE2_AVAILABLE = 0xC9C400
BASE = 0x4000000
TASK, PED, MATRIX, PLAYER_DATA, INTEL = BASE, BASE + 0x1000, BASE + 0x2000, BASE + 0x2100, BASE + 0x2200
FAKE_TASK, FAKE_VTABLE, OBJECT, OBJECT_MATRIX = BASE + 0x2300, BASE + 0x2340, BASE + 0x2400, BASE + 0x2500
INFO, SOUNDS, VARS, STUBS = BASE + 0x2600, BASE + 0x2700, BASE + 0x3000, BASE + 0x4000
AUDIO = PED + 0x138

# VARS slots the stubs read or count into.
V = {name: VARS + 4 * i for i, name in enumerate([
    'walk_ud', 'walk_lr', 'brake', 'accel', 'exit', 'target', 'look_behind', 'look_left', 'look_right',
    'is_player', 'look_direction', 'ground', 'task_type',
    'n_remove', 'n_replace', 'n_weapon', 'n_kill', 'n_on', 'n_off'])}

# Stubs: (address, kind, slot, bytes popped).
READS = [
    (0x53FD30, 'walk_ud', 0), (0x53FC90, 'walk_lr', 0), (0x540080, 'brake', 0), (0x5403F0, 'accel', 0),
    (0x5400D0, 'exit', 0), (0x540670, 'target', 0), (0x53FE70, 'look_behind', 0), (0x53FDD0, 'look_left', 0),
    (0x53FE10, 'look_right', 0), (0x5DF8F0, 'is_player', 0), (0x50AE90, 'look_direction', 0),
]
COUNTS = [
    (0x5E6370, 'n_remove', 4), (0x5E6490, 'n_replace', 0), (0x6859A0, 'n_weapon', 4), (0x4AA3F0, 'n_kill', 0),
    (0x4E28A0, 'n_on', 0), (0x4E2A70, 'n_off', 0),
]


def ret(popped):
    return b'\xc3' if popped == 0 else b'\xc2' + struct.pack('<H', popped)


class JetPackOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.uc.mem_map(BASE, 0x100000)
        self.write(SSE2_AVAILABLE, '<I', 1)
        self.stub_at = STUBS
        for address, slot, popped in READS:
            self.patch(address, b'\xa1' + struct.pack('<I', V[slot]) + ret(popped))  # mov eax, [slot]
        for address, slot, popped in COUNTS:
            self.patch(address, b'\xff\x05' + struct.pack('<I', V[slot]) + ret(popped))  # inc dword [slot]
        self.patch(0x609560, b'\xb8' + struct.pack('<I', VARS + 0x800) + b'\xc3')  # GetPadFromPlayer
        self.patch(0x5E6580, b'\x31\xc0\xc3')                                     # GetWeaponSkill: 0
        self.patch(0x743C60, b'\xb8' + struct.pack('<I', INFO) + b'\xc3')          # GetWeaponInfo
        self.patch(0x514B80, b'\xd9\x05' + struct.pack('<I', V['ground']) + ret(4))  # fld [ground]
        self.patch(0x67B5C0, b'\xb0\x01' + ret(4))                                 # ProcessAnims: true
        # The CRT's static initializer of UpdateJetPack's speed scale (0xB613B0 = 0.93 - 1.0).
        self.call(0x84C7E0)
        self.task_type_stub = self.stub(b'\xa1' + struct.pack('<I', V['task_type']) + b'\xc3')
        self.rand_values = []
        self.pickups = []
        for address in (0x821B1E, 0x458A80, 0x456F20):
            self.uc.hook_add(UC_HOOK_CODE, self.host, begin=address, end=address)

    def patch(self, address, code):
        self.uc.mem_write(address, code)

    def stub(self, code):
        address = self.stub_at
        self.uc.mem_write(address, code)
        self.stub_at += 0x20
        return address

    def host(self, uc, address, size, user):
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda n: self.read(sp + 4 + 4 * n, '<I')[0]
        result = 0
        if address == 0x821B1E:
            result = self.rng.randrange(32768)
            self.rand_values.append(result)
        elif address == 0x458A80:  # CreatePickupCoorsCloseToCoors(x, y, z, &x, &y, &z): the same point
            for i in range(3):
                self.write(arg(3 + i), '<I', arg(i))
        elif address == 0x456F20:  # GenerateNewOne(x, y, z, model, type, ...)
            self.pickups.append([arg(0), arg(1), arg(2), arg(3), arg(4)])
        back, = self.read(sp, '<I')
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4)
        uc.reg_write(UC_X86_REG_EIP, back)

    def step(self):
        self.uc.reg_write(UC_X86_REG_MXCSR, 0x1F80)
        return self.call(PROCESS_PED, PED, this=TASK) & 0xFF


def rotation(rng):
    heading = rng.uniform(-math.pi, math.pi)
    tilt = rng.choice([0.0, 0.0, rng.uniform(-0.3, 0.3)])
    ch, sh, ct, st = math.cos(heading), math.sin(heading), math.cos(tilt), math.sin(tilt)
    right = [ch, sh, 0.0]
    forward = [-sh * ct, ch * ct, st]
    up = [sh * st, -ch * st, ct]
    return [f32(v) for v in right + forward + up]


def choose_float(rng, *options):
    return f32(rng.choice(options) if rng.random() < 0.5 else rng.uniform(min(options), max(options)))


def write_floats(values):
    return ' '.join(str(bits(f32(v))) for v in values)


def scene(o, rng, out):
    o.uc.mem_write(BASE, bytes(0x4000))
    # The task.
    finished = int(rng.random() < 0.05)
    switched = rng.randrange(2)
    stop = int(rng.random() < 0.2)
    fwd = rng.choice([-1, 0, 1])
    strafe = choose_float(rng, 0.0, 0.0, 1.0, -1.0, 0.04, -0.04, 3.5, -3.5)
    angle = choose_float(rng, 0.0, 1.3, -1.3)
    legs = [choose_float(rng, 0.0, 0.78, -0.78, 0.9) for _ in range(3)]
    speeds = [choose_float(rng, 0.0, 0.05, -0.05) for _ in range(2)]
    prev = [choose_float(rng, 0.0, 0.2, -0.2) for _ in range(3)]
    fx = [rng.choice([0, 0, 0x5000000]) for _ in range(2)]
    o.write(TASK, '<I', TASK_VTABLE)
    o.write(FAKE_VTABLE + 0x10, '<I', o.task_type_stub)
    o.write(TASK + 0x08, '<B', finished)
    o.write(TASK + 0x0C, '<BBb', switched, stop, fwd)
    o.write(TASK + 0x10, '<ff', strafe, angle)
    o.write(TASK + 0x18, '<5f', *legs, *speeds)
    o.write(TASK + 0x30, '<3f', *prev)
    o.write(TASK + 0x64, '<II', *fx)
    # The ped.
    matrix = rotation(rng)
    ground = f32(rng.choice([0.0, 10.0, rng.uniform(-50, 200)]))
    height = rng.choice([rng.uniform(0, 100), rng.uniform(99, 125), rng.uniform(120, 300), 100.0, 0.0])
    position = [f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-3000, 3000)), f32(ground + height)]
    speed = [choose_float(rng, 0.0, 0.0, 0.001, -0.001, 0.4, -0.4) for _ in range(3)]
    mass = f32(rng.choice([70.0, 70.0, rng.uniform(40, 200)]))
    physical = rng.choice([0, 0, 0, 0, 0x80, 0x20, 0x40, 0x10])
    standing, was_standing = rng.randrange(2), rng.randrange(2)
    move_state = rng.randrange(8)
    health = f32(rng.choice([100.0, 100.0, 100.0, 1.0, 0.99, 0.0, -5.0, rng.uniform(-10, 200)]))
    current, aim = f32(rng.uniform(-math.pi, math.pi)), f32(rng.uniform(-3.5, 3.5))
    is_player = int(rng.random() < 0.9)
    blend = choose_float(rng, 0.0, 1.0, 2.0)
    has_target = int(rng.random() < 0.25)
    target_matrix = rng.randrange(2)
    target = [f32(position[0] + rng.uniform(-6, 6)), f32(position[1] + rng.uniform(-6, 6)),
              f32(position[2] + rng.uniform(-8, 8))]
    if rng.random() < 0.05:
        target = position[:]
    o.write(MATRIX, '<3f', *matrix[0:3])
    o.write(MATRIX + 0x10, '<3f', *matrix[3:6])
    o.write(MATRIX + 0x20, '<3f', *matrix[6:9])
    o.write(MATRIX + 0x30, '<3f', *position)
    o.write(PED + 0x14, '<I', MATRIX)
    o.write(PED + 0x40, '<I', physical)
    o.write(PED + 0x44, '<3f', *speed)
    o.write(PED + 0x8C, '<f', mass)
    o.write(PED + 0x46C, '<I', standing | (was_standing << 1))
    o.write(PED + 0x534, '<i', move_state)
    o.write(PED + 0x540, '<f', health)
    o.write(PED + 0x558, '<ff', current, aim)
    o.write(PED + 0x480, '<I', PLAYER_DATA)
    o.write(PLAYER_DATA + 0x14, '<f', blend)
    o.write(PED + 0x47C, '<I', INTEL)
    o.write(PED + 0x718, '<b', 0)
    if has_target:
        o.write(PED + 0x71C, '<I', OBJECT)
        if target_matrix:
            o.write(OBJECT + 0x14, '<I', OBJECT_MATRIX)
            o.write(OBJECT_MATRIX + 0x30, '<3f', *target)
        else:
            o.write(OBJECT + 0x04, '<3f', *target)
    o.write(V['is_player'], '<I', is_player)
    # The audio entity: three playing sounds, or nothing.
    playing = int(rng.random() < 0.85)
    volumes = [choose_float(rng, -100.0, -15.0), choose_float(rng, -100.0, -17.0), choose_float(rng, 2.0, 11.0),
               choose_float(rng, 0.4, 0.71)]
    o.write(AUDIO + 0x84, '<4f', *volumes)
    o.write(AUDIO + 0x98, '<B', playing)
    if playing:
        o.write(AUDIO + 0x9C, '<3I', SOUNDS, SOUNDS + 0x100, SOUNDS + 0x200)
    out.write('S %d %d %d %d %s %d %d ' % (finished, switched, stop, fwd,
              write_floats([strafe, angle, *legs, *speeds, *prev]), int(fx[0] != 0), int(fx[1] != 0)))
    out.write('%s %d %d %d %d %d %s %d %s %d %s\n' % (
        write_floats(matrix + position + speed + [mass]), physical, standing, was_standing, move_state, is_player,
        write_floats([health, current, aim, blend]), has_target, write_floats(target), playing,
        write_floats(volumes)))

    for _ in range(rng.randint(1, 6)):
        dt = f32(rng.choice([1.0, 1.0, 0.5, 50.0 / 30.0, 2.0, 3.0, rng.uniform(0.1, 3.0)]))
        ms = rng.choice([rng.randrange(1 << 31), rng.randrange(1 << 32), 0])
        mouse = int(rng.random() < 0.4)
        front = [f32(rng.uniform(-1, 1)) for _ in range(3)]
        look_direction = rng.choice([3, 3, 0, 1, 2])
        orientation = f32(rng.uniform(-math.pi, math.pi))
        fire_type, weapon_flags = rng.choice([0, 1, 1, 2]), rng.getrandbits(4)
        has_task, task_type = int(rng.random() < 0.8), rng.choice([0, 0, 0x3F2])
        walk = lambda: rng.choice([0, 0, 128, -128, rng.randint(-128, 128)])
        pad = [walk(), walk(), rng.choice([0, 0, 0, 255]), rng.choice([0, 0, 255]), int(rng.random() < 0.1),
               int(rng.random() < 0.2), int(rng.random() < 0.15), int(rng.random() < 0.15),
               int(rng.random() < 0.15)]
        o.write(0xB7CB5C, '<f', dt)
        o.write(0xB7CB84, '<I', ms)
        o.write(0xB6EC2E, '<B', mouse)
        o.write(0xB6F081, '<B', 0)
        o.write(0xB6F32C, '<3f', *front)
        o.write(0xB6F178, '<f', orientation)
        o.write(V['look_direction'], '<I', look_direction)
        o.write(V['ground'], '<f', ground)
        o.write(INFO, '<I', fire_type)
        o.write(INFO + 0x18, '<I', weapon_flags)
        o.write(INTEL + 0x14, '<I', FAKE_TASK if has_task else 0)
        o.write(FAKE_TASK, '<I', FAKE_VTABLE)
        o.write(V['task_type'], '<I', task_type)
        for name, value in zip(('walk_ud', 'walk_lr', 'brake', 'accel', 'exit', 'target', 'look_behind',
                                'look_left', 'look_right'), pad):
            o.write(V[name], '<i', value)
        for name in ('n_remove', 'n_replace', 'n_weapon', 'n_kill', 'n_on', 'n_off'):
            o.write(V[name], '<I', 0)
        arm = int(fire_type == 1 and (weapon_flags >> 1) & 1 and has_task and task_type == 0)
        o.rand_values, o.pickups = [], []
        result = o.step()
        out.write('F %s %d %d %s %d %s %d %s\n' % (write_floats([dt]), ms, mouse, write_floats(front), look_direction,
                  write_floats([orientation, ground]), arm, ' '.join(str(v) for v in pad)))
        out.write('R %d %s\n' % (len(o.rand_values), ' '.join(map(str, o.rand_values))))
        t = o.read(TASK + 0x08, '<B')[0], o.read(TASK + 0x0C, '<B')[0], o.read(TASK + 0x0D, '<B')[0]
        fwd_now = o.read(TASK + 0x0E, '<b')[0]
        task_floats = o.read(TASK + 0x10, '<7I') + o.read(TASK + 0x24, '<2I') + o.read(TASK + 0x30, '<3I')
        fx_now = o.read(TASK + 0x64, '<II')
        ped_floats = o.read(PED + 0x44, '<3I') + o.read(PED + 0x55C, '<I') + o.read(PLAYER_DATA + 0x14, '<I')
        flags = o.read(PED + 0x46C, '<I')[0] & 1, (o.read(PED + 0x478, '<I')[0] >> 8) & 1
        counts = [o.read(V[n], '<I')[0] for n in ('n_remove', 'n_replace', 'n_weapon', 'n_on', 'n_off', 'n_kill')]
        audio = o.read(AUDIO + 0x84, '<4I')
        sounds = []
        for i in range(3):
            sounds += o.read(SOUNDS + 0x100 * i + 0x14, '<I') + o.read(SOUNDS + 0x100 * i + 0x1C, '<I')
        pickup = ' '.join(map(str, o.pickups[0])) if o.pickups else ''
        out.write('O %d %d %d %d %d %s %d %d %s %d %d %s %d %s %s %s\n' % (
            result, *t, fwd_now, ' '.join(map(str, task_floats)), int(fx_now[0] != 0), int(fx_now[1] != 0),
            ' '.join(map(str, ped_floats)), *flags, ' '.join(map(str, counts)), len(o.pickups), pickup,
            ' '.join(map(str, audio)), ' '.join(map(str, sounds))))
        # The sounds' last values stay for the next frame's comparison.


def main():
    p = argparse.ArgumentParser()
    p.add_argument('exe', type=Path)
    p.add_argument('output', type=Path)
    p.add_argument('--upstream', type=Path)
    p.add_argument('--count', type=int, default=6000)
    a = p.parse_args()
    o = JetPackOracle(a.exe)
    o.rng = random.Random(0x67EF20)
    a.output.parent.mkdir(parents=True, exist_ok=True)
    with a.output.open('w', encoding='ascii', newline='\n') as out:
        for _ in range(a.count):
            scene(o, o.rng, out)
    identity(a.exe, [], a.output, SOURCES, a.upstream)


if __name__ == '__main__':
    main()
