"""Run the 1.0 US CWeapon::DoBulletImpact in Unicorn and write a fixture for
tests/bullet_impact_behavior.cpp.

Executes CWeapon::DoBulletImpact (0x73B550) with CPed::IsPlayer, CVector::Normalise, the CRT
asin, vector subtraction, Magnitude and the float min as original code, on synthetic firers
(peds, a vehicle) and victims (none, a building, a vehicle, a ped, an object, and the firer's
targeted entity). Every call into another system (GetWeaponInfo, crimes, traces, stats, the
effects, events, BurstTyre, InflictDamage, ApplyForce, ObjectDamage, SetIsStatic, the pad
shake) is a Python stub that returns the case's input and records its arguments in order.
Only generated data is written; no executable bytes are stored. Needs unicorn and capstone.

Usage: python tools/prepare_bullet_impact_oracle.py <gta_sa.exe> <fixture.txt> [--seed N]
"""
import argparse
import math
from pathlib import Path
import random
import struct

import prepare_vehicle_damage_oracle as base
from prepare_vehicle_damage_oracle import f32, fmt_f, RETURN, STACK, HEAP
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_ECX, UC_X86_REG_ESP, UC_X86_REG_FPCW

IMPACT = 0x73B550
STUBS = RETURN + 0x3000
CAMERA_ACTIVE, CAM0_MODE = 0xB6F081, 0xB6F1A8
LOAD_LEVEL = 0xB7298C


def vec_hex(v):
    return ' '.join(fmt_f(c) for c in v)


class Oracle(base.Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        handlers = {
            0x743C60: self.weapon_info,
            0x5E6580: lambda uc: self.ret(uc, self.case['skill'], 0),
            0x532010: lambda uc: self.log(uc, f"crime {self.arg(uc, 0)}", 0),
            0x726AF0: self.trace,
            0x558E40: self.stat_value,
            0x55C180: lambda uc: self.log(uc, f"stat {self.arg(uc, 0)} {fmt_f(self.arg(uc, 1, '<f'))}", 0),
            0x5F7F40: lambda uc: self.ret(uc, int(self.case['sameGroup']), 0),
            0x55CEB0: lambda uc: self.log(uc, f"weaponhit {self.arg(uc, 0)}", 0),
            0x506EC0: lambda uc: self.log(uc, f"audio {self.arg(uc, 1)} {fmt_f(self.arg(uc, 3, '<f'))}", 0x10),
            0x5DEF60: self.local_direction,
            0x73A530: self.damage_event,
            0x56D230: lambda uc: self.ret(uc, int(self.case['blood']), 0),
            0x49EB00: lambda uc: self.log(uc, f"blood {self.arg(uc, 2)} {fmt_f(self.arg(uc, 3, '<f'))}", 0x10),
            0x71C0D0: lambda uc: self.log(uc, 'glass', 0),
            0x420D40: lambda uc: self.ret(uc, int(self.case['visible']), 8),
            0x59F0C0: lambda uc: self.ret_float(uc, f32(0.25 + 0.01 * (self.arg(uc, 0) & 0xFF))),
            0x49F3D0: lambda uc: self.log(uc, f"impactfx {self.arg(uc, 2)} {self.arg(uc, 3)} "
                                              f"{fmt_f(self.arg(uc, 4, '<f'))}", 0x14),
            0x49F300: lambda uc: self.log(uc, 'tyrefx', 8),
            0x61C2E0: lambda uc: self.ret(uc, uc.reg_read(UC_X86_REG_ECX), 0xC),
            0x6D7C90: lambda uc: self.log(uc, f"inflict {fmt_f(self.arg(uc, 2, '<f'))}", 0x18),
            0x4633E0: lambda uc: self.ret(uc, int(self.static), 0),
            0x542800: lambda uc: self.ret(uc, 0, 0),
            0x542B50: self.apply_force,
            0x5A0D90: lambda uc: self.log(uc, f"objectdamage {fmt_f(self.arg(uc, 0, '<f'))}", 0x14),
            0x53FB70: lambda uc: self.ret(uc, 0x7700 + self.arg(uc, 0), 0),
            0x53F9A0: self.shake,
            STUBS + 0x10: self.burst,
            STUBS + 0x20: self.set_static,
        }
        for address, handler in handlers.items():
            if address >= STUBS:
                self.uc.mem_write(address, b'\xC3')
            if address not in self.stubs:
                self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=address, end=address)
            self.stubs[address] = handler
        self.stubs[0x4AB420] = self.event_add
        self.stubs[0x56E210] = lambda uc: self.ret(uc, self.player, 0)

    def log(self, uc, text, pop):
        self.events.append(text)
        self.ret(uc, 0, pop)

    def weapon_info(self, uc):
        self.ret(uc, self.info, 0)

    def trace(self, uc):
        start, end = self.read(self.arg(uc, 0), '<3f'), self.read(self.arg(uc, 1), '<3f')
        self.events.append(f'trace {vec_hex(start)} {vec_hex(end)}')
        self.ret(uc, 0, 0)

    def stat_value(self, uc):
        self.ret_float(uc, self.case['stat7E'] if self.arg(uc, 0) == 0x7E else self.case['stat80'])

    def local_direction(self, uc):
        x, y = self.read(self.arg(uc, 0), '<2f')
        self.events.append(f'localdir {fmt_f(x)} {fmt_f(y)}')
        self.ret(uc, self.case['direction'], 4)

    def damage_event(self, uc):
        self.events.append(f"damage {self.arg(uc, 3, '<i')} {self.arg(uc, 4)} {self.arg(uc, 5)}")
        self.ret(uc, int(self.case['eventResult']), 0)

    def event_add(self, uc):
        intelligence = uc.reg_read(UC_X86_REG_ECX) - 0x68
        self.events.append(f'vehicleevent {self.seats[intelligence]}')
        self.ret(uc, 0, 8)

    def apply_force(self, uc):
        sp = uc.reg_read(UC_X86_REG_ESP)
        force = struct.unpack('<3f', uc.mem_read(sp + 4, 12))
        offset = struct.unpack('<3f', uc.mem_read(sp + 16, 12))
        self.events.append(f'force {vec_hex(force)} {vec_hex(offset)}')
        self.ret(uc, 0, 0x1C)

    def shake(self, uc):
        self.events.append(f"shake {uc.reg_read(UC_X86_REG_ECX) - 0x7700} "
                           f"{fmt_f(self.arg(uc, 2, '<f'))} {fmt_f(self.arg(uc, 3, '<f'))} {fmt_f(self.arg(uc, 4, '<f'))}")
        self.ret(uc, 0, 0x14)

    def burst(self, uc):
        entity = uc.reg_read(UC_X86_REG_ECX)
        self.events.append(f"burst {self.ids[entity]} {self.arg(uc, 0) & 0xFF} {self.arg(uc, 1) & 0xFF}")
        self.ret(uc, int(self.case['burstResult']), 8)

    def set_static(self, uc):
        self.events.append('notstatic')
        self.static = bool(self.arg(uc, 0) & 0xFF)
        self.ret(uc, 0, 4)

    def entity(self, e, ident):
        address = self.alloc(0xA00)
        self.ids[address] = ident
        vtable = self.alloc(0x200)
        self.write(vtable + 0xB0, '<I', STUBS + 0x10)
        self.write(vtable + 0x10, '<I', STUBS + 0x20)
        self.write(address, '<I', vtable)
        self.write(address + 4, '<3f', *e['position'])
        self.write(address + 0x22, '<h', e['model'])
        self.write(address + 0x36, '<B', (e['status'] << 3) | e['type'])
        self.write(address + 0x40, '<I', e['physical'])
        if e['type'] == 3:
            self.write(address + 0x598, '<I', e['pedType'])
            self.write(address + 0x540, '<f', e['health'])
            self.write(address + 0x470, '<I', 0x1000 if e['noCrit'] else 0)
            self.write(address + 0x12C, '<f', e['brightness'])
            if e['playerData']:
                data = self.alloc(0x200)
                self.write(data + 0x9C, '<i', -1)
                self.write(address + 0x480, '<I', data)
        elif e['type'] == 2:
            self.write(address + 0x4C0, '<f', e['health'])
            self.write(address + 0x42A, '<B', 0x20 if e['canDamage'] else 0)
            self.write(address + 0x8C, '<f', e['mass'])
            if e['driver']:
                driver = self.ped_with_seat(-1)
                self.write(address + 0x460, '<I', driver)
            self.write(address + 0x488, '<B', e['maxPassengers'])
            for seat, present in enumerate(e['passengers']):
                self.write(address + 0x464 + 4 * seat, '<I', self.ped_with_seat(seat) if present else 0)
        elif e['type'] == 4:
            self.write(address + 0x154, '<f', e['health'])
            self.write(address + 0x144, '<B', e['effect'])
            info = self.alloc(0x80)
            self.write(info + 0x48, '<I', e['breakMode'])
            self.write(info + 0x34, '<f', e['smash'])
            self.write(info + 0x18, '<f', e['colMult'])
            self.write(info + 0x14, '<f', e['uproot'])
            self.write(address + 0x160, '<I', info)
        return address

    def ped_with_seat(self, seat):
        ped = self.alloc(0x800)
        intelligence = self.alloc(0x300)
        self.write(ped + 0x47C, '<I', intelligence)
        self.seats[intelligence] = seat
        return ped

    def run_impact(self, c):
        self.case, self.top, self.events, self.seats, self.ids = c, HEAP, [], {}, {}
        self.static = c['victim'] is not None and c['victim'].get('static', False)
        self.info = self.alloc(0x80)
        self.write(self.info + 0x22, '<h', c['damage'])
        firer = self.entity(c['firer'], 1)
        victim = self.entity(c['victim'], 2) if c['victim'] else 0
        if c['targeted']:
            self.write(firer + 0x71C, '<I', self.entity(c['targeted'], 3))
        self.player = self.alloc(0x200)
        self.write(self.player + 4, '<3f', *c['playerPosition'])
        hit = self.alloc(0x40)
        self.write(hit, '<3f', *c['point'])
        self.write(hit + 0x10, '<3f', *c['normal'])
        self.write(hit + 0x23, '<BBB', c['surface'], c['piece'], c['lighting'])
        start, end = self.alloc(0x10), self.alloc(0x10)
        self.write(start, '<3f', *c['start'])
        self.write(end, '<3f', *c['end'])
        self.write(CAMERA_ACTIVE, '<B', 0)
        self.write(CAM0_MODE, '<h', c['camMode'])
        self.write(LOAD_LEVEL, '<i', c['loadLevel'])
        weapon = self.alloc(0x20)
        self.write(weapon, '<I', c['weapon'])
        self.write(STACK, '<IIIIIIi', RETURN, firer, victim, start, end, hit, c['incremental'])
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        self.uc.reg_write(UC_X86_REG_ECX, weapon)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        self.uc.emu_start(IMPACT, RETURN, count=2_000_000)
        last_building = None
        if c['firer']['type'] == 3 and c['firer']['playerData']:
            data, = self.read(firer + 0x480, '<I')
            last_building, = self.read(data + 0x9C, '<i')
        if last_building is not None and last_building != -1:
            self.events.append(f'lastbuilding {last_building}')
        return list(self.events)


def unit(rng):
    while True:
        v = [rng.uniform(-1, 1) for _ in range(3)]
        n = math.sqrt(sum(c * c for c in v))
        if n > 0.1:
            return tuple(f32(c / n) for c in v)


def random_entity(rng, kind, around):
    def near(r):
        return tuple(f32(around[i] + rng.uniform(-r, r)) for i in range(3))
    return {
        'type': kind, 'status': rng.choice([0, 0, 1, 4, 5]), 'position': near(rng.choice([0.5, 3.0, 30.0])),
        'model': rng.choice([400, 1000, 3000, -1]), 'physical': rng.choice([0, 0, 0x40000, 4, 0x20, 0x80, 0xA4]),
        'pedType': rng.choice([0, 1, 4, 5, 7, 7, 8]), 'health': f32(rng.choice([100.0, 0.0, -5.0, 1000.0, 300.0])),
        'noCrit': rng.random() < 0.2, 'brightness': f32(rng.uniform(0, 1)), 'playerData': rng.random() < 0.7,
        'canDamage': rng.random() < 0.85, 'mass': f32(rng.choice([1500.0, 500.0, 800.0, 3000.0])),
        'driver': rng.random() < 0.5, 'maxPassengers': rng.choice([0, 1, 3]),
        'passengers': [rng.random() < 0.5 for _ in range(3)],
        'effect': rng.choice([0, 1, 20, 199, 200, 202]), 'breakMode': rng.choice([0, 1, 2]),
        'smash': f32(rng.uniform(0, 3)), 'colMult': f32(rng.choice([0.2, 0.5, 1.0, 99.9, 100.0])),
        'uproot': f32(rng.choice([0.0, -1.0, 50.0])), 'static': rng.random() < 0.6,
    }


def random_case(rng):
    start = tuple(f32(rng.uniform(-2000, 2000)) for _ in range(2)) + (f32(rng.uniform(0, 50)),)
    direction = unit(rng)
    length = rng.uniform(0.5, 60)
    point = tuple(f32(start[i] + direction[i] * length) for i in range(3))
    end = tuple(f32(start[i] + direction[i] * (length + rng.uniform(0, 30))) for i in range(3))
    normal = unit(rng) if rng.random() < 0.5 else tuple(f32(-c) for c in direction)
    firer = random_entity(rng, rng.choice([3, 3, 3, 2]), start)
    firer['pedType'] = rng.choice([0, 0, 1, 4, 7])
    victim_kind = rng.choice([None, 1, 2, 3, 4, 3, 2, 4])
    victim = random_entity(rng, victim_kind, point) if victim_kind else None
    if victim and victim['type'] == 3 and rng.random() < 0.3:
        victim['position'] = tuple(f32(start[i] + rng.uniform(-0.6, 0.6)) for i in range(3))
    targeted = random_entity(rng, rng.choice([2, 3, 4]), point) if rng.random() < 0.2 else None
    return {
        'weapon': rng.choice([22, 23, 24, 25, 27, 28, 30, 31, 32, 33, 34, 38, 0, 16]), 'skill': rng.choice([0, 1, 2]),
        'damage': rng.choice([8, 25, 30, 46, 140, -5]), 'firer': firer, 'victim': victim, 'targeted': targeted,
        'start': start, 'end': end, 'point': point, 'normal': normal,
        'surface': rng.randrange(180), 'piece': rng.choice([0, 3, 9, 13, 14, 16, 17, 5]), 'lighting': rng.randrange(256),
        'incremental': rng.choice([0, 0, 0, 1, 2, -1, -3]), 'camMode': rng.choice([4, 53, 0x31]),
        'loadLevel': rng.choice([0, 1, 2]), 'playerPosition': tuple(f32(rng.uniform(-100, 100)) for _ in range(3)),
        'stat7E': f32(rng.choice([10.0, 5.0, 0.0])), 'stat80': f32(rng.choice([5.0, 10.0, 0.0])),
        'sameGroup': rng.random() < 0.2, 'blood': rng.random() < 0.8, 'visible': rng.random() < 0.7,
        'direction': rng.randrange(4), 'eventResult': rng.random() < 0.7, 'burstResult': rng.random() < 0.6,
    }


ENTITY_FIELDS = ['type', 'status', 'position', 'model', 'physical', 'pedType', 'health', 'noCrit', 'brightness',
                 'playerData', 'canDamage', 'mass', 'driver', 'maxPassengers', 'passengers', 'effect', 'breakMode',
                 'smash', 'colMult', 'uproot', 'static']
FLOATS = {'health', 'brightness', 'mass', 'smash', 'colMult', 'uproot'}


def format_entity(e):
    if e is None:
        return '0'
    out = []
    for name in ENTITY_FIELDS:
        v = e[name]
        if name == 'position':
            out.append(vec_hex(v))
        elif name == 'passengers':
            out.append(' '.join(str(int(p)) for p in v))
        elif name in FLOATS:
            out.append(fmt_f(v))
        else:
            out.append(str(int(v)))
    return '1 ' + ' '.join(out)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--seed', type=int, default=20261110)
    parser.add_argument('--cases', type=int, default=6000)
    args = parser.parse_args()
    oracle = Oracle(args.exe)
    rng = random.Random(args.seed)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    with args.fixture.open('w', newline='\n') as out:
        out.write(f'# bullet impact oracle: exe sha256 {base.EXE_HASH}, unicorn {UNICORN_VERSION}, seed {args.seed}\n')
        for _ in range(args.cases):
            c = random_case(rng)
            events = oracle.run_impact(c)
            head = [c['weapon'], c['skill'], c['damage'], format_entity(c['firer']), format_entity(c['victim']),
                    format_entity(c['targeted']), vec_hex(c['start']), vec_hex(c['end']), vec_hex(c['point']),
                    vec_hex(c['normal']), c['surface'], c['piece'], c['lighting'], c['incremental'], c['camMode'],
                    c['loadLevel'], vec_hex(c['playerPosition']), fmt_f(c['stat7E']), fmt_f(c['stat80']),
                    int(c['sameGroup']), int(c['blood']), int(c['visible']), c['direction'], int(c['eventResult']),
                    int(c['burstResult'])]
            out.write('impact ' + ' '.join(str(h) for h in head) + ' = ' + '; '.join(events) + '\n')
    print(f'bullet impact oracle: {args.cases} cases -> {args.fixture}')


if __name__ == '__main__':
    main()
