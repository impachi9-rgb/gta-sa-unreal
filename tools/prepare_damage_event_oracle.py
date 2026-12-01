"""Run the 1.0 US CWeapon::GenerateDamageEvent in Unicorn and write a fixture for
tests/damage_event_behavior.cpp.

Executes CWeapon::GenerateDamageEvent (0x73A530) with the CPedDamageResponseCalculator and
CEventDamage constructors and the event's destructor as original code, on a synthetic victim ped
and creator (none, a building, a vehicle, a ped, an object). Every other call (CLocalisation,
the task managers, the clump's associations, CAnimManager, IsAlive, AffectsPed, FindPlayerPed,
ReportCrime, ComputeDamageResponse, GetWeaponInfo, ComputeDeathAnim / ComputeDamageAnim,
CEventGroup::Add, the entity references) is a Python stub that returns the case's input and
records its arguments in order. Only generated data is written; no executable bytes are stored.
Needs unicorn and capstone.

Usage: python tools/prepare_damage_event_oracle.py <gta_sa.exe> <fixture.txt> [--seed N]
"""
import argparse
from pathlib import Path
import random
import struct

import prepare_vehicle_damage_oracle as base
from prepare_vehicle_damage_oracle import f32, fmt_f, RETURN, STACK, HEAP
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_ESP, UC_X86_REG_FPCW

GENERATE = 0x73A530
STUBS = RETURN + 0x3000
TIME = 0xB7CB84


class Oracle(base.Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        handlers = {
            0x571B70: lambda uc: self.ret(uc, 0, 4),   # CEntity::RegisterReference
            0x571A00: lambda uc: self.ret(uc, 0, 4),   # CEntity::CleanUpOldReference
            0x56D230: lambda uc: self.ret(uc, int(self.case['blood']), 0),
            0x56D270: lambda uc: self.ret(uc, int(self.case['kicking']), 0),
            0x6819D0: self.simplest_task,
            0x681720: self.active_task,
            0x4D6A70: lambda uc: self.ret(uc, int(self.case['front']), 0),
            0x4D4610: self.blend,
            0x4CEA80: self.set_time,
            0x5E0170: lambda uc: self.ret(uc, int(self.case['alive']), 0),
            0x4B35A0: self.affects,
            0x56E210: lambda uc: self.ret(uc, self.player, 0),
            0x532010: lambda uc: self.log(uc, f"crime {self.arg(uc, 0)} {self.ids.get(self.arg(uc, 1), -9)} "
                                              f"{self.ids.get(self.arg(uc, 2), -9)}", 0),
            0x4B5AC0: self.response,
            0x743C60: lambda uc: self.ret(uc, self.info, 0),
            0x4B3A60: lambda uc: self.anim(uc, 'death'),
            0x4B3FC0: lambda uc: self.anim(uc, 'damage'),
            0x4D68B0: lambda uc: self.ret(uc, self.assoc if self.case['hasPartial'] else 0, 0),
            0x4D3AA0: self.add_anim,
            0x4AB420: self.event_add,
            STUBS + 0x30: self.task_type,
        }
        for address, handler in handlers.items():
            if address >= STUBS:
                self.uc.mem_write(address, b'\xC3')
            if address not in self.stubs:
                self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=address, end=address)
            self.stubs[address] = handler

    def log(self, uc, text, pop):
        self.events.append(text)
        self.ret(uc, 0, pop)

    def task_object(self, task_type):
        if task_type < 0:
            return 0
        task = self.alloc(0x20)
        vtable = self.alloc(0x40)
        self.write(vtable + 0x10, '<I', STUBS + 0x30)
        self.write(task, '<I', vtable)
        self.task_types[task] = task_type
        return task

    def task_type(self, uc):
        self.ret(uc, self.task_types[uc.reg_read(UC_X86_REG_ECX)], 0)

    def simplest_task(self, uc):
        manager = uc.reg_read(UC_X86_REG_ECX)
        assert manager == self.victim_intelligence + 4
        self.ret(uc, self.task_object(self.case['simplestTask']), 0)

    def active_task(self, uc):
        manager = uc.reg_read(UC_X86_REG_ECX)
        if manager == self.victim_intelligence + 4:
            task = self.case['activeTask']
        else:
            assert manager == self.source_intelligence + 4
            task = self.case['sourceTask']
        self.ret(uc, self.task_object(task), 0)

    def blend(self, uc):
        group, anim, blend = self.arg(uc, 1), self.arg(uc, 2), self.arg(uc, 3, '<f')
        self.events.append(f'blend {group} {anim} {fmt_f(blend)}')
        self.ret(uc, 0 if self.case['blendNull'] and not self.past_response else self.assoc, 0)

    def set_time(self, uc):
        self.events.append(f"settime {fmt_f(self.arg(uc, 0, '<f'))}")
        self.ret(uc, 0, 4)

    def event_fields(self, event):
        time, weapon, piece = self.read(event + 0x18, '<IiB')
        direction, flags = self.read(event + 0x24, '<BB')
        group, anim, blend, speed = self.read(event + 0x28, '<iiff')
        return f'{time} {weapon} {piece} {direction} {flags & 0x1F} {group} {anim} {fmt_f(blend)} {fmt_f(speed)}'

    def affects(self, uc):
        event = uc.reg_read(UC_X86_REG_ECX)
        source, = self.read(event + 0x14, '<I')
        self.events.append(f'affects {self.ids.get(source, -9)} {self.event_fields(event)}')
        self.ret(uc, int(self.case['affects']), 4)

    def response(self, uc):
        calc = uc.reg_read(UC_X86_REG_ECX)
        damager, damage, piece, weapon, speak = self.read(calc, '<IfiiB')
        self.events.append(f'response {self.ids.get(damager, -9)} {fmt_f(damage)} {piece} {weapon} {speak} '
                           f'{self.arg(uc, 2) & 0xFF}')
        self.write(self.victim + 0x540, '<f', self.case['healthAfter'])
        self.past_response = True
        self.ret(uc, 0, 0xC)

    def anim(self, uc, kind):
        event = uc.reg_read(UC_X86_REG_ECX)
        self.events.append(f'{kind} {self.arg(uc, 1) & 0xFF}')
        self.write(event + 0x28, '<iiff', self.case['animGroup'], self.case['animId'], self.case['animBlend'],
                   self.case['animSpeed'])
        self.ret(uc, 0, 8)

    def add_anim(self, uc):
        self.events.append(f'addanim {self.arg(uc, 1)} {self.arg(uc, 2)}')
        self.ret(uc, self.assoc, 0)

    def event_add(self, uc):
        event = self.arg(uc, 0)
        assert uc.reg_read(UC_X86_REG_ECX) == self.victim_intelligence + 0x68
        source, = self.read(event + 0x14, '<I')
        self.events.append(f'add {self.ids.get(source, -9)} {self.event_fields(event)} {self.arg(uc, 1) & 0xFF}')
        self.ret(uc, 0, 8)

    def run(self, c):
        self.case, self.top, self.events, self.ids, self.task_types = c, HEAP, [], {0: -1}, {}
        self.past_response = False
        self.victim = self.alloc(0x800)
        self.victim_intelligence = self.alloc(0x300)
        self.write(self.victim + 0x47C, '<I', self.victim_intelligence)
        self.write(self.victim + 0x18, '<I', 0x7000)
        self.write(self.victim + 0x46C, '<I', (0x100 if c['inVehicle'] else 0) | c['flagsNoise'])
        self.write(self.victim + 0x540, '<f', c['health'])
        self.ids[self.victim] = 1
        self.source_intelligence = 0
        source = 0
        if c['sourceType'] >= 0:
            source = self.alloc(0x800)
            self.ids[source] = 2
            self.write(source + 0x36, '<B', (c['sourceStatus'] << 3) | c['sourceType'])
            if c['sourceType'] == 3:
                self.source_intelligence = self.alloc(0x300)
                self.write(source + 0x47C, '<I', self.source_intelligence)
        self.player = source if c['sourceIsPlayer'] and source else self.alloc(0x10)
        self.info = self.alloc(0x80)
        self.write(self.info, '<I', c['fire'])
        self.assoc = self.alloc(0x40)
        self.write(self.assoc + 0x18, '<ff', f32(1.0), f32(-2.0))
        self.write(self.assoc + 0x24, '<f', f32(0.5))
        self.write(self.assoc + 0x2E, '<H', c['assocFlags'])
        self.write(TIME, '<I', c['time'])
        self.write(STACK, '<IIIiiiI', RETURN, self.victim, source, c['weapon'], c['damage'], c['piece'],
                   c['direction'] | 0xAB00)
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        self.uc.reg_write(UC_X86_REG_ECX, 0)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        self.uc.emu_start(GENERATE, RETURN, count=2_000_000)
        result = self.uc.reg_read(UC_X86_REG_EAX) & 0xFF
        amount, delta = self.read(self.assoc + 0x18, '<ff')
        speed, = self.read(self.assoc + 0x24, '<f')
        flags, = self.read(self.assoc + 0x2E, '<H')
        self.events.append(f'assoc {fmt_f(amount)} {fmt_f(delta)} {fmt_f(speed)} {flags}')
        self.events.append(f'result {result}')
        return list(self.events)


FIELDS = ['weapon', 'damage', 'piece', 'direction', 'time', 'inVehicle', 'flagsNoise', 'health', 'healthAfter',
          'sourceType', 'sourceStatus', 'sourceIsPlayer', 'fire', 'blood', 'kicking', 'simplestTask', 'activeTask',
          'sourceTask', 'front', 'blendNull', 'alive', 'affects', 'animGroup', 'animId', 'animBlend', 'animSpeed',
          'hasPartial', 'assocFlags']
FLOATS = {'health', 'healthAfter', 'animBlend', 'animSpeed'}


def random_case(rng):
    return {
        'weapon': rng.choice([0, 1, 4, 8, 16, 22, 23, 24, 25, 31, 34, 0x25, 0x31, 0x32, 0x33, 0x35, 0x36, 0x36]),
        'damage': rng.choice([0, 1, 5, 25, 46, 120, 1000, -3]),
        'piece': rng.choice([0, 3, 4, 5, 6, 7, 8, 9]),
        'direction': rng.randrange(4),
        'time': rng.randrange(1 << 31),
        'inVehicle': rng.random() < 0.25,
        'flagsNoise': rng.choice([0, 0, 0x1, 0x200, 0x80000]),
        'health': f32(rng.choice([100.0, 50.0, 0.0, -0.0, -5.0, 0.5, 1.0])),
        'healthAfter': f32(rng.choice([100.0, 50.0, 0.0, -5.0, 0.5, 1.0, 20.0])),
        'sourceType': rng.choice([-1, 1, 2, 3, 3, 3, 4, 4]),
        'sourceStatus': rng.choice([0, 1, 4]),
        'sourceIsPlayer': rng.random() < 0.5,
        'fire': rng.choice([0, 0, 1, 2, 5]),
        'blood': rng.random() < 0.8,
        'kicking': rng.random() < 0.7,
        'simplestTask': rng.choice([-1, 0xDA, 0xDA, 0xD4, 0x10F, 0x3FE]),
        'activeTask': rng.choice([-1, 0x3FE, 0x3FE, 0xD9, 0x2BC]),
        'sourceTask': rng.choice([-1, 0x403, 0x403, 0x3FD, 0x10F]),
        'front': rng.random() < 0.5,
        'blendNull': rng.random() < 0.2,
        'alive': rng.random() < 0.85,
        'affects': rng.random() < 0.8,
        'animGroup': rng.choice([0, 0, 8, 15]),
        'animId': rng.choice([0xBF, 0xC0, 0x1C, 0x1D, 0x1E, 0x1F, 0x1B, 0x20, 0x24, 0x10, 0xAB, 0x86]),
        'animBlend': f32(rng.choice([8.0, 4.0, 16.0, 1000.0])),
        'animSpeed': f32(rng.choice([1.0, 0.5, 2.0])),
        'hasPartial': rng.random() < 0.5,
        'assocFlags': rng.choice([0, 0x8, 0x1F, 0x1238, 0xFFFF]),
    }


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--seed', type=int, default=20261116)
    parser.add_argument('--cases', type=int, default=20000)
    args = parser.parse_args()
    oracle = Oracle(args.exe)
    rng = random.Random(args.seed)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    with args.fixture.open('w', newline='\n') as out:
        out.write(f'# damage event oracle: exe sha256 {base.EXE_HASH}, unicorn {UNICORN_VERSION}, seed {args.seed}\n')
        for _ in range(args.cases):
            c = random_case(rng)
            events = oracle.run(c)
            head = [fmt_f(c[n]) if n in FLOATS else str(int(c[n])) for n in FIELDS]
            out.write('event ' + ' '.join(head) + ' = ' + '; '.join(events) + '\n')
    print(f'damage event oracle: {args.cases} cases -> {args.fixture}')


if __name__ == '__main__':
    main()
