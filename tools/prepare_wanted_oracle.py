"""CWanted 1.0 US: crimes, chaos level, wanted stars and decay, run unmodified in Unicorn.

Boundaries (hooked, their effects recorded): CStats, CGangWars::GangWarFightingGoingOn,
the police scanner audio, CWorld::FindPlayerVehicle/FindPlayerCoors, IsLawEnforcementVehicle,
WorkOutPolicePresence and CGameLogic::SetPlayerWantedLevelForForbiddenTerritories.
The fixture is derived state only and belongs in the ignored build directory.
"""

import argparse
import random
import struct
from pathlib import Path

from surfaces_handling_oracle import Oracle
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

WANTED, VEHICLE, POS = 0x2010000, 0x2020000, 0x2030000
TIME, CHEAT, DARKEL, WEATHER, AREA = 0xB7CB84, 0x969171, 0x96A704, 0xC81314, 0xB72914
MAXLEVEL, MAXCHAOS = 0x8CDEE4, 0x8CDEE8
FUNCS = {
    'init': 0x562390, 'update_level': 0x561C90, 'set_max': 0x561E70, 'swat': 0x561F40,
    'fbi': 0x561F60, 'army': 0x561F80, 'helis': 0x561FA0, 'report': 0x562120,
    'crimes_q': 0x562760, 'register': 0x562410, 'immediately': 0x562430, 'set': 0x562470,
    'cheat': 0x562540, 'update': 0x562C90,
}


def f32(v):
    return struct.unpack('<f', struct.pack('<f', v))[0]


class WantedOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.case = {}
        self.events = {}
        hooks = {
            0x55C180: self.increment_stat, 0x55C410: lambda uc: self.ret(uc, 0, 0), 0x55A070: self.chase_stat,
            0x443AC0: lambda uc: self.ret(uc, int(self.case['gang']), 0),
            0x4E71E0: self.scanner,
            0x56E0D0: lambda uc: self.ret(uc, VEHICLE if self.case['vehicle'] else 0, 0),
            0x6D2370: lambda uc: self.ret(uc, int(self.case['law']), 0),
            0x56E010: lambda uc: self.ret(uc, self.arg(uc, 0), 0),
            0x5625F0: lambda uc: self.ret(uc, self.case['presence'], 0),
            0x441770: self.forbidden,
            0x821982: lambda uc: self.ret(uc, 0, 0),
        }
        self.hooks = hooks
        for address in hooks:
            self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=address, end=address)

    def arg(self, uc, i, fmt='<I'):
        return self.read(uc.reg_read(UC_X86_REG_ESP) + 4 + 4 * i, fmt)[0]

    def ret(self, uc, value, pop):
        sp = uc.reg_read(UC_X86_REG_ESP)
        uc.reg_write(UC_X86_REG_EAX, value)
        uc.reg_write(UC_X86_REG_EIP, self.read(sp, '<I')[0])
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)

    def dispatch(self, uc, address, size, user):
        self.hooks[address](uc)

    def increment_stat(self, uc):
        stat, value = self.arg(uc, 0), self.arg(uc, 1, '<f')
        if stat == 0x83:
            self.events['attained'] = f32(self.events['attained'] + value)
        elif stat == 0x84:
            self.events['evaded'] += int(value)
        self.ret(uc, 0, 0)

    def chase_stat(self, uc):
        self.events['chase'] += 1
        self.ret(uc, 0, 0)

    def scanner(self, uc):
        self.events['scanner'] += 1
        self.events['last'] = self.arg(uc, 1)
        self.ret(uc, 0, 0xC)

    def forbidden(self, uc):
        self.events['forbidden'] += 1
        self.ret(uc, 0, 0)

    def apply_world(self, c):
        self.case = c
        self.write(TIME, '<I', c['time'])
        self.write(CHEAT, '<B', int(c['cheat']))
        self.write(DARKEL, '<H', 1 if c['frenzy'] else 0)
        self.write(WEATHER, '<H', c['weather'])
        self.write(AREA, '<i', c['area'])
        self.write(VEHICLE + 0x594, '<I', c['subclass'])

    def snapshot(self):
        w = lambda off, fmt: self.read(WANTED + off, fmt)[0]
        fields = [w(0, '<I'), w(4, '<I'), w(8, '<I'), w(0xC, '<I'), w(0x10, '<I'), w(0x14, '<I'),
                  w(0x18, '<B'), w(0x19, '<B'), w(0x1A, '<B'), w(0x1C, '<H'), w(0x1E, '<B') & 0x3F,
                  w(0x20, '<I'), w(0x24, '<I'), w(0x28, '<B'), w(0x2C, '<i'), w(0x30, '<i')]
        for i in range(16):
            b = WANTED + 0x34 + 0x1C * i
            fields += [self.read(b, '<I')[0], self.read(b + 4, '<I')[0], self.read(b + 8, '<I')[0],
                       self.read(b + 0x18, '<B')[0], self.read(b + 0x19, '<B')[0]]
        fields += [w(0x298, '<B'), self.read(MAXLEVEL, '<i')[0], self.read(MAXCHAOS, '<i')[0]]
        e = self.events
        fields += [struct.unpack('<I', struct.pack('<f', e['attained']))[0], e['evaded'], e['scanner'],
                   e['last'], e['forbidden'], e['chase']]
        return ' '.join('%x' % (v & 0xFFFFFFFF) for v in fields)


def main():
    p = argparse.ArgumentParser()
    p.add_argument('exe', type=Path)
    p.add_argument('fixture', type=Path)
    args = p.parse_args()
    o = WantedOracle(args.exe)
    rng = random.Random(0x562120)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    multipliers = [1.0, 0.5, 2.0, 0.0, -1.0, 1.7, 0.333, 3.25, float('nan')]
    with args.fixture.open('w', encoding='ascii', newline='\n') as f:
        for sequence in range(120):
            o.uc.mem_write(WANTED, bytes(0x2A0))
            o.write(MAXLEVEL, '<i', 6)
            o.write(MAXCHAOS, '<i', 9200)
            o.events = dict(attained=0.0, evaded=0, scanner=0, last=0, forbidden=0, chase=0)
            time = rng.choice([0, 1000, 50000, 0xFFFF0000])
            o.apply_world(dict(time=time, cheat=0, frenzy=0, gang=0, weather=0, area=0, vehicle=0,
                               law=0, subclass=0, presence=0))
            o.call(FUNCS['init'], this=WANTED)
            f.write('begin %x\n' % time)
            for step in range(rng.randint(10, 60)):
                time = (time + rng.choice([0, 16, 33, 400, 500, 501, 1000, 1001, 1500, 9000, 10000, 10001, 21000])) & 0xFFFFFFFF
                c = dict(time=time, cheat=int(rng.random() < 0.05), frenzy=int(rng.random() < 0.15),
                         gang=int(rng.random() < 0.08), weather=rng.choice([0, 1, 2, 3, 4]),
                         area=rng.choice([0, 0, 0, 3]), vehicle=int(rng.random() < 0.3),
                         law=int(rng.random() < 0.3), subclass=rng.choice([0, 3, 4, 9]),
                         presence=rng.choice([0, 0, 0, 1, 2]))
                o.apply_world(c)
                op = rng.choice(['report', 'register', 'immediately', 'immediately', 'update', 'update',
                                 'update', 'update', 'crimes_q', 'set', 'cheat', 'set_max', 'helis',
                                 'swat', 'fbi', 'army', 'update_level', 'poke'])
                a = [rng.randint(0, 24), rng.randint(0, 3), int(rng.random() < 0.3), rng.randint(-1, 7)]
                if op == 'poke':
                    # External writers: script multiplier, back-off flags, parole and chaos.
                    mult = rng.choice(multipliers)
                    o.write(WANTED + 0x14, '<f', mult)
                    flags = rng.choice([0, 0, 1, 2, 4, 8, 16, 32, 0x38])
                    o.write(WANTED + 0x1E, '<B', flags)
                    chaos = rng.choice([0, 49, 50, 179, 180, 549, 550, 551, 1199, 1200, 2399, 2400, 4599, 4600, 9999, 0xFFFFFFF0])
                    o.write(WANTED, '<I', chaos)
                    parole = rng.choice([0, 30, 600])
                    o.write(WANTED + 4, '<I', parole)
                    o.write(WANTED + 0x10, '<I', time)
                    a = [struct.unpack('<I', struct.pack('<f', mult))[0], flags, chaos, parole]
                    result = 0
                elif op in ('report',):
                    result = o.call(FUNCS[op], a[0], POS, a[2], this=WANTED) & 0xFF
                elif op in ('register', 'immediately'):
                    result = o.call(FUNCS[op], a[0], POS, a[1], a[2], this=WANTED) & 0xFF
                elif op in ('set', 'cheat'):
                    level = rng.randint(0, 6)
                    a[3] = level
                    result = o.call(FUNCS[op], level, this=WANTED) & 0xFF
                elif op == 'set_max':
                    level = rng.randint(0, 6)
                    a[3] = level
                    o.call(FUNCS[op], level)
                    result = 0
                elif op in ('helis',):
                    result = o.call(FUNCS[op], this=WANTED)
                elif op in ('swat', 'fbi', 'army'):
                    result = o.call(FUNCS[op], this=WANTED) & 0xFF
                else:
                    o.call(FUNCS[op], this=WANTED)
                    result = 0
                world = ' '.join(str(c[k]) for k in ('time', 'cheat', 'frenzy', 'gang', 'weather', 'area',
                                                     'vehicle', 'law', 'subclass', 'presence'))
                f.write('%s %s %s %x\n%s\n' % (op, ' '.join('%x' % (v & 0xFFFFFFFF) for v in a), world,
                                              result & 0xFFFFFFFF, o.snapshot()))
            f.write('end\n')


if __name__ == '__main__':
    main()
