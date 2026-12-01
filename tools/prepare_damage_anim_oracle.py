"""Run the 1.0 US CEventDamage::ComputeDeathAnim and ComputeDamageAnim in Unicorn and write a fixture
for tests/damage_anim_behavior.cpp.

Executes ComputeDeathAnim (0x4B3A60) and ComputeDamageAnim (0x4B3FC0) on a synthetic CEventDamage,
damaged CPed and source entity, with CPed::IsPlayer, CVector2D::Normalise,
CGeneral::GetRandomNumberInRange and _ftol as original code. The task manager queries, the
fighting and gun tasks with their combo lookups, GetBonePosition, the clump's front association,
CStats::GetFatAndMuscleModifier, GetWeaponInfo, the event history, rand and ApplyMoveForce are
Python stubs that return the case's inputs and record their calls. Only generated data is
written; no executable bytes are stored. Needs unicorn and capstone.

The "part" records run CEventDamage::ProcessDamage (0x4B3A20) with the original
ComputeBodyPartToRemove (0x4ADC10), CPed::RemoveBodyPart (0x5F0140), CLocalisation::ShootLimbs and
CGeneral::GetRandomNumberInRange; only rand and the "Trying to remove ped component" printf are
stubs (bug 132, Source/SaGameCore/Public/RemoveBodyPart.h).

Usage: python tools/prepare_damage_anim_oracle.py <gta_sa.exe> <fixture.txt> [--seed N]
"""
import argparse
from pathlib import Path
import random
import struct

import prepare_vehicle_damage_oracle as base
from prepare_vehicle_damage_oracle import f32, fmt_f, RETURN, STACK, HEAP
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_ECX, UC_X86_REG_ESP, UC_X86_REG_FPCW

DEATH, DAMAGE = 0x4B3A60, 0x4B3FC0
PROCESS_DAMAGE, SHOOT_LIMBS, PRINTF = 0x4B3A20, 0xB9B7EC, 0x821982
STUBS = RETURN + 0x4000
TIME_MS, MEGA_PUNCH, FIRST_COMBO_GROUP = 0xB7CB84, 0x969173, 0xC170D0


class Oracle(base.Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        handlers = {
            0x681720: lambda uc: self.ret(uc, self.active, 0),
            0x6819D0: lambda uc: self.ret(uc, self.simplest, 0),
            0x600F30: lambda uc: self.ret(uc, self.fight, 0),
            0x600F70: lambda uc: self.ret(uc, self.gun, 0),
            0x4ABDC0: lambda uc: self.ret(uc, int(self.case['comboFlag']), 0),
            0x4ABDF0: lambda uc: self.ret(uc, int(self.case['hitComboFlag']), 0),
            0x4ABDA0: lambda uc: self.ret(uc, self.case['comboGroup'], 0),
            0x5E4280: self.bone,
            0x4D6A70: lambda uc: self.ret(uc, 0x7000 if self.case['front'] else 0, 0),
            0x559AF0: lambda uc: self.ret_float(uc, self.case['fatMuscle']),
            0x5429F0: self.move_force,
            0x743C60: lambda uc: self.ret(uc, self.info, 0),
            0x4B8CA0: lambda uc: self.ret(uc, self.current, 0),
            STUBS + 0x10: lambda uc: self.ret(uc, self.case['simplestType'], 0),   # GetTaskType
            STUBS + 0x20: lambda uc: self.ret(uc, int(self.case['abortable']), 0xC),  # MakeAbortable
            STUBS + 0x30: lambda uc: self.ret(uc, self.case['currentEventType'], 0),  # GetEventType
            PRINTF: self.printf,
        }
        for address, handler in handlers.items():
            if address >= STUBS:
                self.uc.mem_write(address, b'\xC3')
            if address not in self.stubs:
                self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=address, end=address)
            self.stubs[address] = handler

    def bone(self, uc):
        out = self.arg(uc, 0)
        self.write(out, '<3f', 0.0, 0.0, self.case['headZ'])
        self.ret(uc, out, 0xC)

    def move_force(self, uc):
        sp = uc.reg_read(UC_X86_REG_ESP)
        self.events.append('force ' + ' '.join(fmt_f(v) for v in struct.unpack('<3f', uc.mem_read(sp + 4, 12))))
        self.ret(uc, 0, 0xC)

    def printf(self, uc):
        self.events.append('printf')
        self.ret(uc, 0, 0)

    def run_part(self, c):
        self.case, self.top, self.events, self.rand_index = c, HEAP, [], 0
        ped = self.alloc(0x800)
        bones = self.alloc(0x40 * 20)
        for node in range(19):
            self.write(bones + 0x40 * node + 0x10, '<I', 0x7000 if c['frame'] else 0)
            self.write(ped + 0x488 + 4 * node, '<I', bones + 0x40 * node)
        self.write(ped + 0x46C, '<I', c['flags'])
        self.write(ped + 0x754, '<b', c['part'])
        self.write(SHOOT_LIMBS, '<B', int(c['shootLimbs']))
        event = self.alloc(0x60)
        self.write(event + 0x1C, '<I', c['weapon'] & 0xFFFFFFFF)
        self.write(event + 0x20, '<I', c['piece'])
        self.write(event + 0x24, '<BB', c['direction'], 0)
        self.write(event + 0x41, '<B', int(c['forceDeath']))
        self.write(STACK, '<II', RETURN, ped)
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        self.uc.reg_write(UC_X86_REG_ECX, event)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        self.uc.emu_start(PROCESS_DAMAGE, RETURN, count=200_000)
        flags, = self.read(ped + 0x46C, '<I')
        part, = self.read(ped + 0x754, '<b')
        return [flags, part, self.rand_index] + self.events

    def run_anim(self, c):
        self.case, self.top, self.events, self.rand_index = c, HEAP, [], 0
        task_vtable = self.alloc(0x40)
        self.write(task_vtable + 0x10, '<I', STUBS + 0x10)
        self.write(task_vtable + 0x18, '<I', STUBS + 0x20)
        self.active = self.alloc(0x40) if c['hasActive'] else 0
        if self.active:
            self.write(self.active, '<I', task_vtable)
        self.simplest = self.alloc(0x40) if c['simplestType'] >= 0 else 0
        if self.simplest:
            self.write(self.simplest, '<I', task_vtable)
        self.fight = 0
        if c['fighting']:
            self.fight = self.alloc(0x40)
            self.write(self.fight + 0x24, '<bb', c['comboSet'], c['currentMove'])
        self.gun = 0
        if c['usingGun']:
            self.gun = self.alloc(0x40)
            self.write(self.gun + 0x10, '<B', c['gunCommand'])
        self.info = self.alloc(0x40)
        self.write(self.info, '<I', c['weaponFire'])
        self.write(self.info + 0x22, '<h', c['weaponDamage'])
        self.current = 0
        if c['currentEventType'] >= 0:
            event_vtable = self.alloc(0x20)
            self.write(event_vtable + 4, '<I', STUBS + 0x30)
            self.current = self.alloc(0x60)
            self.write(self.current, '<I', event_vtable)
            self.write(self.current + 0x2C, '<i', c['currentEventAnim'])
        ped = self.alloc(0x800)
        self.write(ped + 4, '<3f', *c['position'])
        self.write(ped + 0x18, '<I', 0x6800)
        self.write(ped + 0x36, '<B', 3)
        self.write(ped + 0x40, '<I', 0x100 if c['submerged'] else 0)
        flags = int(c['standing']) | 2 | (0x100 if c['inVehicle'] else 0) | (0x4000000 if c['ducking'] else 0)
        self.write(ped + 0x46C, '<I', flags)
        self.write(ped + 0x478, '<I', 4 if c['upperBody'] else 0)
        self.write(ped + 0x47C, '<I', self.alloc(0x300))
        data = self.alloc(0x100)
        self.write(data + 0x28, '<I', c['hitTimer'])
        self.write(ped + 0x480, '<I', data if c['pedType'] in (0, 1) else 0)
        self.write(ped + 0x530, '<I', c['pedState'])
        self.write(ped + 0x534, '<I', c['moveState'])
        self.write(ped + 0x540, '<f', c['health'])
        self.write(ped + 0x58C, '<I', self.alloc(0x40) if c['hasVehicle'] else 0)
        self.write(ped + 0x598, '<I', c['pedType'])
        self.write(ped + 0xFC, '<I', self.alloc(0x40) if c['attached'] else 0)
        source = 0
        if c['sourceType']:
            source = self.alloc(0x800)
            self.write(source + 4, '<3f', *c['sourcePosition'])
            self.write(source + 0x36, '<B', c['sourceType'])
            self.write(source + 0x47C, '<I', self.alloc(0x300))
            if c['sourcePlayerData']:
                sdata = self.alloc(0x100)
                self.write(sdata + 0x34, '<B', 2 if c['adrenaline'] else 0)
                self.write(source + 0x480, '<I', sdata)
        event = self.alloc(0x60)
        self.write(event + 0x14, '<I', source)
        self.write(event + 0x1C, '<I', c['weapon'])
        self.write(event + 0x20, '<I', c['piece'])
        self.write(event + 0x24, '<BB', c['direction'], 0)
        self.write(event + 0x28, '<iiff', 0, -1, 8.0, 1.0)
        self.write(event + 0x38, '<ff', c['damageHealth'], c['damageArmour'])
        self.write(event + 0x41, '<B', int(c['forceDeath']))
        self.write(TIME_MS, '<I', c['time'])
        self.write(MEGA_PUNCH, '<B', int(c['megaPunch']))
        self.write(FIRST_COMBO_GROUP, '<i', c['firstComboGroup'])
        self.write(STACK, '<III', RETURN, ped, int(c['makeAbortable']))
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        self.uc.reg_write(UC_X86_REG_ECX, event)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        self.uc.emu_start(DEATH if c['death'] else DAMAGE, RETURN, count=2_000_000)
        group, anim, blend, speed = self.read(event + 0x28, '<iiff')
        fall = (self.read(event + 0x25, '<B')[0] >> 1) & 1
        standing = self.read(ped + 0x46C, '<I')[0] & 3
        timer, = self.read(data + 0x28, '<I')
        return [group, anim, fmt_f(blend), fmt_f(speed), fall, standing, timer, self.rand_index] + self.events


def random_case(rng):
    death = rng.random() < 0.4
    pos = (f32(rng.uniform(-100, 100)), f32(rng.uniform(-100, 100)), f32(rng.uniform(0, 30)))
    return {
        'death': death, 'makeAbortable': rng.random() < 0.7,
        'weapon': rng.choice(list(range(0, 55)) + [22, 24, 25, 30, 31, 34, 0, 8]),
        'piece': rng.choice([3, 3, 4, 5, 6, 7, 8, 9]), 'direction': rng.choice([0, 0, 1, 2, 3]),
        'damageHealth': f32(rng.choice([5.0, 25.0, 15.0, 10.0])), 'damageArmour': f32(rng.choice([0.0, 0.0, 8.0])),
        'forceDeath': rng.random() < 0.2,
        'position': pos, 'headZ': f32(pos[2] + rng.choice([0.6, -0.3, -0.1, 0.0])),
        'health': f32(rng.choice([100.0, 10.0, 14.9, 15.0, 0.0, 30.0])), 'pedType': rng.choice([0, 1, 4, 7, 4]),
        'inVehicle': rng.random() < 0.1, 'hasVehicle': rng.random() < 0.8, 'standing': rng.random() < 0.8,
        'ducking': rng.random() < 0.15, 'submerged': rng.random() < 0.08, 'upperBody': rng.random() < 0.15,
        'attached': rng.random() < 0.08, 'moveState': rng.choice([0, 1, 1, 4, 5, 6, 7]),
        'pedState': rng.choice([1, 1, 0x32]), 'simplestType': rng.choice([-1, -1, 0xCF, 0xCD, 0x10F]),
        'hasActive': rng.random() < 0.7, 'abortable': rng.random() < 0.85, 'front': rng.random() < 0.5,
        'hitTimer': rng.choice([0, 0, 50000, 1 << 30]), 'time': rng.choice([1000, 60000, rng.randrange(0, 1 << 31)]),
        'currentEventType': rng.choice([-1, 9, 9, 3]), 'currentEventAnim': rng.choice([0xAB, 0xAC, 0xAF, 0xB2, 0xB5, 0xB8, 0x20]),
        'sourceType': rng.choice([0, 3, 3, 3, 4, 2, 1]), 'sourcePosition': tuple(f32(pos[i] + rng.uniform(-3, 3)) for i in range(3)),
        'sourcePlayerData': rng.random() < 0.5, 'adrenaline': rng.random() < 0.2,
        'fighting': rng.random() < 0.4, 'comboSet': rng.choice([4, 5, 11, 2, 0]), 'currentMove': rng.choice([0, 1, 2, 3, 4, 5]),
        'comboFlag': rng.random() < 0.5, 'hitComboFlag': rng.random() < 0.4, 'comboGroup': rng.choice([0x2B, 0x2C, 0x2D]),
        'usingGun': rng.random() < 0.4, 'gunCommand': rng.choice([5, 5, 2, 0]),
        'fatMuscle': f32(rng.choice([1.0, 0.5, 1.5])), 'megaPunch': rng.random() < 0.15, 'firstComboGroup': 0x2B,
        'weaponFire': rng.choice([0, 1, 1]), 'weaponDamage': rng.choice([10, 46, 51, 140]),
        'rands': [rng.randrange(0, 32768) for _ in range(4)],
    }


def random_part_case(rng):
    return {
        'weapon': rng.choice(list(range(0, 56)) + [0x10, 0x23, 0x24, 0x33] * 3 + [0x18, 0x19, 0x1E, 0x1F, 0x22] * 3 + [-1, 200]),
        'piece': rng.choice([0, 3, 4, 5, 6, 7, 8, 9, 9, 10]), 'direction': rng.choice([0, 1, 2, 3]),
        'forceDeath': rng.random() < 0.7, 'frame': rng.random() < 0.9, 'shootLimbs': rng.random() < 0.85,
        'flags': rng.choice([0, 0x101, 0x8000, rng.randrange(0, 1 << 32)]), 'part': rng.choice([-1, -1, 0, 2, 5]),
        'rands': [rng.randrange(0, 32768)],
    }


PART_FIELDS = ['weapon', 'piece', 'direction', 'forceDeath', 'frame', 'shootLimbs', 'flags', 'part', 'rands']


FIELDS = ['death', 'makeAbortable', 'weapon', 'piece', 'direction', 'damageHealth', 'damageArmour', 'forceDeath',
          'position', 'headZ', 'health', 'pedType', 'inVehicle', 'hasVehicle', 'standing', 'ducking', 'submerged',
          'upperBody', 'attached', 'moveState', 'pedState', 'simplestType', 'hasActive', 'abortable', 'front',
          'hitTimer', 'time', 'currentEventType', 'currentEventAnim', 'sourceType', 'sourcePosition',
          'sourcePlayerData', 'adrenaline', 'fighting', 'comboSet', 'currentMove', 'comboFlag', 'hitComboFlag',
          'comboGroup', 'usingGun', 'gunCommand', 'fatMuscle', 'megaPunch', 'firstComboGroup', 'weaponFire',
          'weaponDamage', 'rands']
FLOATS = {'damageHealth', 'damageArmour', 'headZ', 'health', 'fatMuscle'}


def fmt(name, v):
    if name in ('position', 'sourcePosition'):
        return ' '.join(fmt_f(x) for x in v)
    if name == 'rands':
        return ' '.join(str(x) for x in v)
    if name in FLOATS:
        return fmt_f(v)
    return str(int(v))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--seed', type=int, default=20261111)
    parser.add_argument('--cases', type=int, default=20000)
    parser.add_argument('--part-cases', type=int, default=5000)
    args = parser.parse_args()
    oracle = Oracle(args.exe)
    rng = random.Random(args.seed)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    with args.fixture.open('w', newline='\n') as out:
        out.write(f'# damage anim oracle: exe sha256 {base.EXE_HASH}, unicorn {UNICORN_VERSION}, seed {args.seed}\n')
        for _ in range(args.cases):
            c = random_case(rng)
            result = oracle.run_anim(c)
            out.write('anim ' + ' '.join(fmt(n, c[n]) for n in FIELDS) + ' = ' + ' '.join(str(r) for r in result) + '\n')
        for _ in range(args.part_cases):
            c = random_part_case(rng)
            result = oracle.run_part(c)
            out.write('part ' + ' '.join(fmt(n, c[n]) for n in PART_FIELDS) + ' = ' +
                      ' '.join(str(r) for r in result) + '\n')
    print(f'damage anim oracle: {args.cases} + {args.part_cases} cases -> {args.fixture}')


if __name__ == '__main__':
    main()
