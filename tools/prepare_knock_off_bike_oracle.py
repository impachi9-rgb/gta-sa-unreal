"""Run the executable's bike knock-off code (CBike::VehicleDamage with DamageKnockOffRider,
CEventKnockOffBike::CalcForcesAndAnims and SetPedSafePosition, CPed::GetLocalDirection) on
generated cases. Task managers, event groups, world tests and statistics are host services that
return the case's answers; the arithmetic runs unmodified."""
import argparse
import math
from pathlib import Path
import random
import struct

from population_oracle import PopulationOracle
from surfaces_handling_oracle import bits, identity, f32
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

BIKE, MATRIX, HANDLING = 0x4001000, 0x4002000, 0x4003000
DRIVER, PASSENGER, DAMAGER, PLAYER_VEHICLE = 0x4010000, 0x4011000, 0x4012000, 0x4013000
EVENT, TASK, PED_VTABLE = 0x4014000, 0x4015000, 0x4016000
PED_MATRIX, DRIVER_MATRIX = 0x4017000, 0x4018000
TASK_TYPE_STUB, TEST_COLLISION_STUB = 0x4015200, 0x4015300
SOURCES = {
    'Entity/Vehicle/Bike.cpp': '548db297ab4a0a6df5eafb192969786a96d6b1eacc1632f9fe1963d573d1478c',
    'Events/EventKnockOffBike.cpp': None,
}


class KnockOffOracle(PopulationOracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.skill = {}
        self.players = set()
        self.events = []
        self.answers = []
        self.asked = []
        self.say = self.wanted = 0
        self.progress = 0.
        self.stairs = 0
        self.be_hit = set()
        self.player_vehicle = 0
        self.out_of_collision = (0, (0., 0., 0.))
        for address in [0x5df510, 0x5591e0, 0x681720, TASK_TYPE_STUB, 0x5df8f0, 0x72dd30, 0x72dad0,
                        0x4afcf0, 0x4ab420, 0x4afe70, 0x56e0d0, 0x609f30, 0x5effe0, 0x571b70,
                        0x5df910, TEST_COLLISION_STUB, 0x56a490, 0x5e0820, 0x571a00]:
            self.uc.hook_add(UC_HOOK_CODE, self.services, begin=address, end=address)

    def ret(self, uc, sp, result, pop):
        uc.reg_write(UC_X86_REG_EAX, result & 0xffffffff)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
        uc.reg_write(UC_X86_REG_EIP, self.read(sp, '<I')[0])

    def float_result(self, uc, value):
        self.write(0x3020080, '<d', value)
        uc.reg_write(UC_X86_REG_EIP, 0x3000100)

    def services(self, uc, address, size, user):
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda n: self.read(sp + 4 + 4 * n, '<I')[0]
        this = uc.reg_read(UC_X86_REG_ECX)
        if address == 0x5df510:
            return self.float_result(uc, self.skill.get(this, 0.))
        if address == 0x5591e0:
            return self.float_result(uc, self.progress)
        if address == 0x681720:
            ped = this - 4 - 0x100
            return self.ret(uc, sp, TASK if ped in self.be_hit else 0, 0)
        if address == TASK_TYPE_STUB:
            return self.ret(uc, sp, 0x3fe, 0)
        if address == 0x5df8f0:
            return self.ret(uc, sp, int(this in self.players), 0)
        if address in (0x72dd30, 0x72dad0):
            return self.ret(uc, sp, self.stairs, 0)
        if address == 0x4afcf0:
            vehicle, speed, impact = arg(0), arg(1), arg(2)
            self.events.append([self.read(speed, '<3I'), self.read(impact, '<3I'),
                                arg(3), arg(4), arg(5) & 0xff, arg(6) & 0xff, arg(7), arg(8),
                                arg(9) & 1, arg(10) & 1, int(vehicle == BIKE)])
            return self.ret(uc, sp, this, 44)
        if address == 0x4ab420:
            return self.ret(uc, sp, 0, 8)
        if address in (0x4afe70,):
            return self.ret(uc, sp, 0, 0)
        if address == 0x56e0d0:
            return self.ret(uc, sp, self.player_vehicle, 0)
        if address == 0x609f30:
            self.wanted += 1
            return self.ret(uc, sp, 0, 4)
        if address == 0x5effe0:
            self.say += 1
            return self.ret(uc, sp, 0, 24)
        if address in (0x571b70, 0x571a00):
            return self.ret(uc, sp, 0, 4)
        if address == 0x5df910:
            # CPed::SetPedPositionInCar: the case's seated matrix.
            self.write(PED_MATRIX, '<16f', *self.seated)
            return self.ret(uc, sp, 0, 0)
        if address == TEST_COLLISION_STUB:
            self.asked.append(('C', self.read(PED_MATRIX + 0x30, '<3I')))
            return self.ret(uc, sp, self.answers.pop(0) if self.answers else 0, 4)
        if address == 0x56a490:
            self.asked.append(('L', self.read(arg(1), '<3I')))
            return self.ret(uc, sp, self.answers.pop(0) if self.answers else 1, 0)
        if address == 0x5e0820:
            ok, where = self.out_of_collision
            self.asked.append(('P', (arg(0), arg(2) & 0xff, 0)))
            if ok:
                self.write(PED_MATRIX + 0x30, '<3f', *where)
            return self.ret(uc, sp, ok, 12)
        raise RuntimeError(hex(address))


def orthonormal(rng, upright=True):
    yaw, pitch, roll = rng.uniform(-3.1, 3.1), rng.uniform(-.5, .5), rng.uniform(-1.4, 1.4)
    if not upright and rng.randrange(4) == 0:
        roll += math.pi
    c, s = math.cos(yaw), math.sin(yaw)
    cp, sp, cr, sr = math.cos(pitch), math.sin(pitch), math.cos(roll), math.sin(roll)
    forward = [-s * cp, c * cp, sp]
    right = [c * cr + s * sp * sr, s * cr - c * sp * sr, -cp * sr]
    up = [right[1] * forward[2] - right[2] * forward[1], right[2] * forward[0] - right[0] * forward[2],
          right[0] * forward[1] - right[1] * forward[0]]
    return [f32(v) for v in right + [0.] + forward + [0.] + up + [0.]]


def unit(rng):
    v = [rng.uniform(-1, 1) for _ in range(3)]
    if rng.randrange(5) == 0:
        v = [0., 0., rng.choice([-1., 1.])]
    n = math.sqrt(sum(x * x for x in v)) or 1.
    return [f32(x / n) for x in v]


def ped(o, address, matrix_address):
    o.uc.mem_write(address, bytes(0x800))
    o.write(address, '<I', PED_VTABLE)
    o.write(address + 0x14, '<I', matrix_address)
    o.write(address + 0x47c, '<I', address + 0x100)  # CPedIntelligence; its task manager at +4


def vehicle_damage(o, emit, rng):
    for case in range(6000):
        o.uc.mem_write(BIKE, bytes(0x1000))
        o.events, o.say, o.wanted = [], 0, 0
        m = orthonormal(rng, upright=False) + [0.] * 4
        m[12:15] = [f32(rng.uniform(-50, 50)) for _ in range(3)]
        model = rng.choice([461, 462, 468, 481, 509, 521, 523])
        bmx = model in (481, 509)
        subtype = rng.choice([9, 9, 9, 2]) if not bmx else 10
        status = rng.choice([0, 0, 1, 4, 5])
        mass = f32(rng.choice([100., 500., 800.]))
        intensity = f32(rng.choice([0., .5, 1., rng.uniform(1, 30), rng.uniform(30, 500), rng.uniform(500, 6000)]))
        normal = unit(rng)
        speed = [f32(rng.uniform(-.5, .5)) for _ in range(3)]
        health = f32(rng.choice([1000., 300., 260., 2., 1.]))
        multiplier = f32(rng.choice([.2, .5, 1., 2.]))
        bike_flags = rng.choice([0, 0x10, 0x40, 0x50])
        vflags = (0x200000 if rng.randrange(8) else 0) | (rng.randrange(2) * 0x8000) | rng.randrange(2)
        pflags = 0x100000 if rng.randrange(10) == 0 else 0
        damager_type = rng.choice([0, 1, 2, 2, 3, 4])
        damager_player = rng.randrange(2) if damager_type == 2 else 0
        damager_mission = rng.randrange(2)
        damager_driver = rng.randrange(2)
        player_vehicle = rng.choice([0, BIKE, PLAYER_VEHICLE])
        if damager_player:
            player_vehicle = DAMAGER
        player_speed = [f32(rng.uniform(-.6, .6)) for _ in range(3)]
        o.progress = rng.choice([0., 50., 100.])
        o.stairs = int(rng.randrange(10) == 0)
        riders = []
        o.skill, o.players, o.be_hit = {}, set(), set()
        for seat, address in ((0, DRIVER), (1, PASSENGER)):
            present = rng.randrange(5) != 0 if seat == 0 else rng.randrange(3) == 0
            ped(o, address, DRIVER_MATRIX)
            skill = f32(rng.choice([0., .3, 1.]))
            driving = rng.randrange(8) != 0
            cant = rng.choice([0, 0, 0, 1, 2, 3])
            hit = rng.randrange(8) == 0
            cop = rng.randrange(3) == 0
            player = rng.randrange(2)
            rotation = f32(rng.uniform(-6.3, 6.3))
            o.skill[address] = skill
            if player: o.players.add(address)
            if hit: o.be_hit.add(address)
            o.write(address + 0x530, '<I', 0x32 if driving else 7)
            o.write(address + 0x474, '<I', cant << 27)
            o.write(address + 0x598, '<I', 6 if cop else 4)
            o.write(address + 0x558, '<f', rotation)
            o.write(BIKE + 0x460 + 4 * seat, '<I', address if present else 0)
            riders.append([int(present), int(driving), bits(skill), cant, int(hit), int(cop), player, bits(rotation)])
        o.uc.mem_write(DAMAGER, bytes(0x800))
        o.write(DAMAGER + 0x36, '<B', damager_type)
        o.write(DAMAGER + 0x4a4, '<B', 2 if damager_mission else 1)
        o.write(DAMAGER + 0x460, '<I', DRIVER + 0x2000 if damager_driver else 0)
        o.write(DAMAGER + 0x44, '<3f', *player_speed)
        o.write(PLAYER_VEHICLE + 0x44, '<3f', *player_speed)
        o.player_vehicle = player_vehicle
        o.write(TASK, '<I', TASK + 0x100)
        o.write(TASK + 0x100 + 0x10, '<I', TASK_TYPE_STUB)
        o.write(BIKE + 0x14, '<I', MATRIX)
        o.write(MATRIX, '<16f', *m)
        o.write(BIKE + 0x22, '<H', model)
        o.write(BIKE + 0x36, '<B', status << 3)
        o.write(BIKE + 0x40, '<I', pflags)
        o.write(BIKE + 0x44, '<3f', *speed)
        o.write(BIKE + 0x8c, '<f', mass)
        o.write(BIKE + 0xd8, '<f', intensity)
        o.write(BIKE + 0xdc, '<I', DAMAGER if damager_type else 0)
        o.write(BIKE + 0xe0, '<3f', *normal)
        o.write(BIKE + 0x384, '<I', HANDLING)
        o.write(HANDLING + 0xc8, '<f', multiplier)
        o.write(BIKE + 0x428, '<I', vflags)
        o.write(BIKE + 0x4c0, '<f', health)
        o.write(BIKE + 0x590, '<2I', 9, subtype)
        o.write(BIKE + 0x614, '<B', bike_flags)
        o.write(BIKE + 0x7bc, '<f', 7.)
        emit('V', model, subtype, status, bits(mass), bits(intensity), *map(bits, normal), *map(bits, speed),
             bits(health), bits(multiplier), bike_flags, vflags, pflags, damager_type, damager_player,
             damager_mission, damager_driver, int(player_vehicle == BIKE), int(player_vehicle != 0),
             *map(bits, player_speed), int(o.progress >= 100.), o.stairs, *map(bits, m), *riders[0], *riders[1])
        o.call(0x6b8ec0, 0, 0, 0, 0, 0, 0x31, this=BIKE)
        emit('v', *o.read(BIKE + 0x4c0, '<I'), o.read(BIKE + 0x614, '<B')[0], *o.read(BIKE + 0x7bc, '<I'),
             o.read(BIKE + 0x508, '<B')[0], o.wanted, o.say, len(o.events))
        for e in o.events:
            emit('e', *e[0], *e[1], *e[2:])


def forces(o, emit, rng):
    types = [0, 0x31, 0x31, 0x33, 0x35, 0x36, 0x36, 0x37, 0x10]
    for case in range(4000):
        o.uc.mem_write(BIKE, bytes(0x1000))
        ped(o, DRIVER, PED_MATRIX)
        m = orthonormal(rng, upright=False) + [0.] * 4
        kind = rng.choice([9, 9, 0, 3])
        subtype = 10 if kind == 9 and rng.randrange(3) == 0 else kind
        wheels = rng.choice([0, 0, 1, 2])
        bike_speed = [f32(rng.choice([rng.uniform(-.2, .2), rng.uniform(-1, 1)])) for _ in range(3)]
        event_speed = [f32(rng.uniform(-1, 1)) for _ in range(3)]
        impact = unit(rng)
        intensity = f32(rng.choice([0., rng.uniform(0, 3000)]))
        bike_mass, ped_mass = f32(rng.choice([100., 500., 3000.])), f32(rng.choice([70., 100., 1.]))
        etype = rng.choice(types)
        direction = rng.randrange(4)
        pflags = rng.choice([0, 0, 0x20, 0x40, 0x80])
        ped_speed = [f32(rng.uniform(-1, 1)) for _ in range(3)]
        seed = rng.getrandbits(32)
        o.seed = seed
        o.write(BIKE + 0x14, '<I', MATRIX)
        o.write(MATRIX, '<16f', *m)
        o.write(BIKE + 0x44, '<3f', *bike_speed)
        o.write(BIKE + 0x8c, '<f', bike_mass)
        o.write(BIKE + 0x590, '<2I', kind, subtype)
        o.write(BIKE + 0x804, '<B', wheels)
        o.write(BIKE + 0x960, '<B', wheels)
        o.write(DRIVER + 0x40, '<I', pflags)
        o.write(DRIVER + 0x44, '<3f', *ped_speed)
        o.write(DRIVER + 0x8c, '<f', ped_mass)
        o.uc.mem_write(EVENT, bytes(0x40))
        o.write(EVENT + 0xc, '<6f', *event_speed, *impact)
        o.write(EVENT + 0x24, '<f', intensity)
        o.write(EVENT + 0x34, '<BBB', direction, 0, etype)
        o.write(EVENT + 0x38, '<I', BIKE)
        emit('F', etype, direction, kind, subtype, wheels, pflags, seed, *map(bits, m[:12]),
             *map(bits, bike_speed + event_speed + impact + ped_speed), bits(intensity), bits(bike_mass),
             bits(ped_mass))
        anim = o.call(0x4b0020, DRIVER, this=EVENT)
        emit('f', anim, *o.read(DRIVER + 0x44, '<3I'), o.read(DRIVER + 0x470, '<I')[0], o.rand())


def safe_position(o, emit, rng):
    for case in range(4000):
        o.uc.mem_write(BIKE, bytes(0x1000))
        ped(o, DRIVER, PED_MATRIX)
        o.write(PED_VTABLE + 0x34, '<I', TEST_COLLISION_STUB)
        m = orthonormal(rng, upright=False) + [0.] * 4
        m[12:15] = [f32(rng.uniform(-50, 50)) for _ in range(3)]
        seated = orthonormal(rng) + [0.] * 4
        seated[12:15] = [f32(m[12 + i] + rng.uniform(-1, 1)) for i in range(3)]
        o.seated = seated
        kind = rng.choice([9, 9, 9, 0])
        victim_driver = rng.randrange(2)
        forced = rng.randrange(6) == 0
        etype = rng.choice([0x31, 0x36, 0x33])
        health = f32(rng.choice([100., 0., -5.]))
        answers = [rng.randrange(2) for _ in range(8)]
        ok = rng.randrange(2)
        where = [f32(rng.uniform(-50, 50)) for _ in range(3)]
        o.answers = list(answers)
        o.asked = []
        o.out_of_collision = (ok, where)
        start = [f32(rng.uniform(-50, 50)) for _ in range(3)]
        o.write(PED_MATRIX, '<16f', *(orthonormal(rng) + [0.] * 4))
        o.write(PED_MATRIX + 0x30, '<3f', *start)
        o.write(DRIVER + 0x540, '<f', health)
        o.write(DRIVER + 0x46c, '<I', 0x103)
        o.write(DRIVER + 0x470, '<I', 0)
        o.write(BIKE + 0x14, '<I', MATRIX)
        o.write(MATRIX, '<16f', *m)
        o.write(BIKE + 0x590, '<I', kind)
        o.write(BIKE + 0x648, '<f', .3)
        o.uc.mem_write(EVENT, bytes(0x40))
        o.write(EVENT + 0x30, '<I', DRIVER + 0x3000 if forced else 0)
        o.write(EVENT + 0x35, '<BB', victim_driver, etype)
        o.write(EVENT + 0x38, '<I', BIKE)
        emit('S', kind, victim_driver, int(forced), etype, bits(health), *answers, ok, *map(bits, where),
             *map(bits, start), *map(bits, m), *map(bits, seated))
        placed = o.call(0x4b4ac0, DRIVER, this=EVENT) & 0xff
        emit('s', placed, *o.read(PED_MATRIX, '<16I'), *o.read(DRIVER + 0x558, '<2I'),
             o.read(DRIVER + 0x46c, '<I')[0], o.read(DRIVER + 0x470, '<I')[0], len(o.asked))
        for kind_asked, value in o.asked:
            emit('a', kind_asked, *value)


def local_direction(o, emit, rng):
    ped(o, DRIVER, PED_MATRIX)
    for case in range(4000):
        x, y = f32(rng.uniform(-1, 1)), f32(rng.uniform(-1, 1))
        if case < 40:
            angle = case * math.pi / 20
            x, y = f32(math.sin(angle)), f32(math.cos(angle))
        rotation = f32(rng.uniform(-7, 7))
        o.write(DRIVER + 0x558, '<f', rotation)
        o.write(EVENT, '<2f', x, y)
        result = o.call(0x5def60, EVENT, this=DRIVER)
        emit('D', bits(x), bits(y), bits(rotation), result)


def main():
    p = argparse.ArgumentParser()
    p.add_argument('exe', type=Path)
    p.add_argument('output', type=Path)
    p.add_argument('--upstream', type=Path)
    a = p.parse_args()
    o = KnockOffOracle(a.exe)
    a.output.parent.mkdir(parents=True, exist_ok=True)
    with a.output.open('w', encoding='ascii', newline='\n') as f:
        emit = lambda *v: f.write(' '.join(map(str, v)) + '\n')
        rng = random.Random(0xB1CE0FF)
        vehicle_damage(o, emit, rng)
        forces(o, emit, rng)
        safe_position(o, emit, rng)
        local_direction(o, emit, rng)
    identity(a.exe, [], a.output, {}, None)


if __name__ == '__main__':
    main()
