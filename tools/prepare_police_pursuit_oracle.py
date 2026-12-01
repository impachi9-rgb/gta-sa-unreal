"""CWanted's cop pursuit list, WorkOutPolicePresence, parole and CCrime::ReportCrime of
gta_sa.exe 1.0 US, run unmodified in Unicorn over generated cases.

The peds are fake CPed blocks (+0x4 placement, +0x14 matrix, +0x530 state, +0x598 type) the
executable's own CPed::IsAlive reads; the ped and vehicle pools are fake CPool headers. Hooked
boundaries: those of prepare_wanted_oracle, CWorld::FindPlayerPed/FindPlayerWanted, the
"messed up" prints, and for ReportCrime the ped validity check (0x5E8A30), the criminal's wanted
level (0x41BE60), CLocalisation::GermanGame, CText::Get and CMessages::AddBigMessage.
The fixture is derived state only and belongs in the ignored build directory.
"""

import argparse
import random
import struct
from pathlib import Path

from prepare_wanted_oracle import WANTED, WantedOracle, f32
from unicorn import UC_HOOK_CODE

PEDS, MATRICES, PLAYER, PLAYER_DATA = 0x2040000, 0x2050000, 0x2060000, 0x2061000
POOL_PEDS, POOL_CARS, POOL_FLAGS, CARS = 0x2062000, 0x2062100, 0x2062200, 0x2070000
VICTIM = 0x2063000
TIME, MONEY, FOCUS = 0xB7CB84, 0xB7CE50, 0xB7CD74
NCOPS = 12
FUNCS = {
    'set': 0x563060, 'can': 0x562FB0, 'remove': 0x562C10, 'excess': 0x562C40, 'closest': 0x5627D0,
    'displace': 0x562B00, 'inpursuit': 0x562330, 'parole': 0x5625A0, 'presence': 0x5625F0,
    'report': 0x532010, 'update': 0x562C90,
}


def ped_address(i):
    return PEDS + i * 0x7C4 if i else 0


class PursuitOracle(WantedOracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.real_presence = False
        extra = {
            0x56E210: lambda uc: self.ret(uc, PLAYER, 0),
            0x56E230: lambda uc: self.ret(uc, WANTED, 0),
            0x821982: self.printf,
            0x5E8A30: lambda uc: self.ret(uc, int(self.case.get('valid', 0)), 0),
            0x41BE60: lambda uc: self.ret(uc, self.case.get('crim_level', 0), 0),
            0x56D200: lambda uc: self.ret(uc, int(self.case.get('german', 0)), 0),
            0x6A0050: lambda uc: self.ret(uc, 0x2064000, 4),
            0x69F2B0: self.big_message,
        }
        for address, hook in extra.items():
            if address not in self.hooks:
                self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=address, end=address)
            self.hooks[address] = hook
        self.hooks[0x5625F0] = self.presence_hook
        self.write(PLAYER + 0x480, '<I', PLAYER_DATA)
        self.write(PLAYER_DATA, '<I', WANTED)
        self.write(FOCUS, '<B', 0)

    def presence_hook(self, uc):
        if self.real_presence:
            return
        if self.case.get('record'):
            self.events['ranges'].append(self.arg(uc, 3, '<I'))
        self.ret(uc, self.case.get('presence', 0), 0)

    def printf(self, uc):
        text = self.cstring(self.arg(uc, 0))
        if 'total' in text:
            self.events['resets'] += 1
        elif 'pointer list' in text:
            self.events['resorts'] += 1
        self.ret(uc, 0, 0)

    def big_message(self, uc):
        self.events['big'] += 1
        self.ret(uc, 0, 0)

    def set_ped(self, address, matrix, pos, state, ptype):
        self.write(address + 0x14, '<I', matrix)
        target = matrix + 0x30 if matrix else address + 4
        if matrix:
            self.write(address + 4, '<3f', -999.0, -999.0, -999.0)
        self.write(target, '<3f', *pos)
        self.write(address + 0x530, '<i', state)
        self.write(address + 0x598, '<i', ptype)

    def cops(self):
        raw = self.read(WANTED + 0x1F4, '<10I')
        return [0 if a == 0 else (a - PEDS) // 0x7C4 for a in raw]

    def snapshot(self):
        w = lambda off, fmt: self.read(WANTED + off, fmt)[0]
        fields = [w(0, '<I'), w(4, '<I'), w(8, '<I'), w(0x10, '<I'), w(0x18, '<B'), w(0x19, '<B'),
                  w(0x2C, '<i'), w(0x30, '<i')] + self.cops()
        for i in range(16):
            b = WANTED + 0x34 + 0x1C * i
            fields += [self.read(b, '<I')[0], self.read(b + 4, '<I')[0], self.read(b + 8, '<I')[0],
                       self.read(b + 0x18, '<B')[0], self.read(b + 0x19, '<B')[0]]
        e = self.events
        fields += [e['evaded'], e['scanner'], e['resets'], e['resorts'], e['big'], self.read(MONEY, '<i')[0]]
        fields += [len(e['ranges'])] + e['ranges']
        return ' '.join('%x' % (v & 0xFFFFFFFF) for v in fields)


def random_pos(rng, near):
    def c(base):
        return f32(base + rng.choice([0.0, 0.5, 1.0, -1.0, rng.uniform(-3, 3), rng.uniform(-60, 60)]))
    return [c(near[0]), c(near[1]), c(near[2])]


def main():
    p = argparse.ArgumentParser()
    p.add_argument('exe', type=Path)
    p.add_argument('fixture', type=Path)
    args = p.parse_args()
    o = PursuitOracle(args.exe)
    rng = random.Random(0x563060)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    with args.fixture.open('w', encoding='ascii', newline='\n') as f:
        for sequence in range(150):
            o.uc.mem_write(WANTED, bytes(0x2A0))
            o.write(0x8CDEE4, '<i', 6)
            o.write(0x8CDEE8, '<i', 9200)
            o.write(MONEY, '<i', 0)
            o.events = dict(attained=0.0, evaded=0, scanner=0, last=0, forbidden=0, chase=0,
                            resets=0, resorts=0, big=0, ranges=[])
            time = rng.choice([1000, 50000, 0x7FFF0000])
            world = dict(time=time, cheat=0, frenzy=0, gang=0, weather=0, area=0, vehicle=0, law=0,
                         subclass=0, presence=0)
            o.apply_world(world)
            o.call(0x562390, this=WANTED)
            player = [f32(rng.uniform(-1500, 1500)), f32(rng.uniform(-1500, 1500)), f32(rng.uniform(0, 50))]
            o.set_ped(PLAYER, 0, player, 1, 0)
            f.write('begin %x %s\n' % (time, ' '.join('%x' % struct.unpack('<I', struct.pack('<f', v))[0]
                                                    for v in player)))
            for step in range(rng.randint(10, 50)):
                op = rng.choice(['peds', 'peds', 'list', 'set', 'set', 'set', 'can', 'can', 'remove', 'excess',
                                 'closest', 'closest', 'displace', 'inpursuit', 'parole', 'presence',
                                 'report', 'report', 'update', 'update', 'level'])
                a = [0, 0, 0, 0]
                result = 0
                time = (time + rng.choice([0, 16, 500, 1001, 3000])) & 0xFFFFFFFF
                world['time'] = time
                o.write(TIME, '<I', time)
                o.events['ranges'] = []
                if op == 'peds':
                    # Every cop gets a position and a state; the line carries them.
                    data = []
                    # Permutations of one offset give equal exact distances that round apart.
                    lo, hi = rng.choice([(50, 90), (0.3, 3)])
                    # Multiples of 1/4096 keep player + offset exact (|player| < 1500), so the
                    # permuted cops differ only by the rounding of the distance sum.
                    shared = [round(rng.uniform(lo, hi) * 4096) / 4096 for _ in range(3)]
                    cluster = rng.random() < 0.25
                    for i in range(1, NCOPS + 1):
                        pos = random_pos(rng, player)
                        if cluster:
                            pos = [f32(player[k] + rng.uniform(-0.7, 0.7)) for k in range(3)]
                        elif rng.random() < 0.7:
                            off = shared[:]
                            rng.shuffle(off)
                            pos = [f32(player[k] + rng.choice([1, -1]) * off[k]) for k in range(3)]
                        elif rng.random() < 0.2:
                            pos = [f32(player[k] + rng.uniform(-0.8, 0.8)) for k in range(3)]
                        if rng.random() < 0.02:
                            pos[rng.randint(0, 2)] = float('nan')
                        state = rng.choice([1, 1, 1, 1, 0x36, 0x37, 0x3F])
                        matrix = MATRICES + i * 0x40 if rng.random() < 0.5 else 0
                        ptype = rng.choice([6, 6, 6, 4])
                        o.set_ped(ped_address(i), matrix, pos, state, ptype)
                        data += [struct.unpack('<I', struct.pack('<f', v))[0] for v in pos] + [state, ptype]
                    f.write('peds %s\n' % ' '.join('%x' % v for v in data))
                    f.write('%s\n' % o.snapshot())
                    continue
                if op == 'list':
                    ids = [rng.choice([0, 0, rng.randint(1, NCOPS)]) for _ in range(10)]
                    o.write(WANTED + 0x1F4, '<10I', *[ped_address(i) for i in ids])
                    count = rng.choice([sum(1 for i in ids if i), rng.randint(0, 10)])
                    o.write(WANTED + 0x18, '<B', count)
                    o.write(WANTED + 0x19, '<B', rng.choice([0, 1, 2, 3, 4, 6, 8, 10]))
                    o.write(WANTED + 0x1E, '<B', rng.choice([0, 0, 0, 1, 2, 4]))
                    a = ids[:4]
                    f.write('list %s %x %x %x\n' % (' '.join('%x' % i for i in ids), count,
                                                    o.read(WANTED + 0x19, '<B')[0], o.read(WANTED + 0x1E, '<B')[0]))
                    f.write('%s\n' % o.snapshot())
                    continue
                if op == 'level':
                    level = rng.randint(0, 6)
                    o.call(0x562470, level, this=WANTED)
                    a[0] = level
                elif op in ('set', 'can', 'remove', 'inpursuit'):
                    cop = rng.randint(0, NCOPS)
                    a[0] = cop
                    result = o.call(FUNCS[op], ped_address(cop), this=WANTED) & 0xFF
                    if op == 'remove':
                        result = 0
                elif op == 'excess':
                    o.call(FUNCS[op], this=WANTED)
                elif op == 'closest':
                    listed = [c for c in o.cops() if c]
                    cop = rng.choice(listed) if listed and rng.random() < 0.7 else rng.randint(0, NCOPS)
                    count = rng.choice([1, 1, 2, 3, rng.randint(0, 10)])
                    a[:2] = [cop, count]
                    result = o.call(FUNCS[op], ped_address(cop), count, this=WANTED) & 0xFF
                elif op == 'displace':
                    cop = rng.randint(0, NCOPS)
                    a[0] = cop
                    r = o.call(FUNCS[op], ped_address(cop), WANTED + 0x1F4)
                    result = 0 if r == 0 else (r - PEDS) // 0x7C4
                elif op == 'parole':
                    o.call(FUNCS[op], this=WANTED)
                elif op == 'presence':
                    # Fake pools: the cops above are the ped pool, plus a few vehicles.
                    nveh = rng.randint(0, 6)
                    o.write(POOL_PEDS, '<3I', PEDS + 0x7C4, POOL_FLAGS, NCOPS)
                    flags = [rng.choice([0, 0, 0, 0x80]) for _ in range(NCOPS)]
                    o.uc.mem_write(POOL_FLAGS, bytes(flags))
                    o.write(POOL_CARS, '<3I', CARS, POOL_FLAGS + 0x40, nveh)
                    vflags = [rng.choice([0, 0, 0x80]) for _ in range(nveh)]
                    o.uc.mem_write(POOL_FLAGS + 0x40, bytes(vflags))
                    vehicles = []
                    for v in range(nveh):
                        base = CARS + v * 0xA18
                        law = rng.random() < 0.6
                        model = rng.choice([400, 497, 596])
                        status = rng.randint(0, 6)
                        pos = random_pos(rng, player)
                        o.write(base + 0x14, '<I', 0)
                        o.write(base + 4, '<3f', *pos)
                        o.write(base + 0x22, '<H', model)
                        o.write(base + 0x428, '<B', int(law))
                        o.write(base + 0x36, '<B', status << 3)
                        vehicles.append((vflags[v], int(law), model, status) + tuple(
                            struct.unpack('<I', struct.pack('<f', x))[0] for x in pos))
                    # The player's vehicle is the first one (when any), as FindPlayerVehicle says.
                    world['vehicle'] = 1 if nveh and rng.random() < 0.5 else 0
                    o.case['vehicle'] = world['vehicle']
                    o.hooks[0x56E0D0] = lambda uc: o.ret(uc, CARS if o.case['vehicle'] else 0, 0)
                    o.write(0xB74490, '<I', POOL_PEDS)
                    o.write(0xB74494, '<I', POOL_CARS)
                    radius = rng.choice([14.0, 18.0, 30.0, 60.0, 1.0])
                    o.real_presence = True
                    result = o.call(FUNCS[op], *[struct.unpack('<I', struct.pack('<f', v))[0] for v in player],
                                    struct.unpack('<I', struct.pack('<f', radius))[0])
                    o.real_presence = False
                    f.write('pools %x %x %s %s\n' % (world['vehicle'], nveh, ' '.join('%x' % x for x in flags),
                            ' '.join(' '.join('%x' % x for x in v) for v in vehicles)))
                    a[0] = struct.unpack('<I', struct.pack('<f', radius))[0]
                elif op == 'report':
                    ctype = rng.choice([0, 1, 2, 2, 2, 3, 4, 5, 6, 10, 12, 13, 14, 16, 17, 19, 20, 22])
                    crim = rng.choice([PLAYER, PLAYER, PLAYER, ped_address(1)])
                    o.write(PLAYER + 0x598, '<i', rng.choice([0, 0, 1]))
                    victim_kind = rng.choice([0, 1, 1, 1, 2])  # none, ped, vehicle
                    vtype = rng.choice([4, 6, 7, 16, 17, 20, 21])
                    vflags = rng.choice([0, 0x800000])
                    vstate = rng.choice([1, 1, 0x36, 0x37])
                    if victim_kind:
                        o.write(VICTIM + 0x36, '<B', 3 if victim_kind == 1 else 2)
                        o.write(VICTIM + 0x598, '<i', vtype)
                        o.write(VICTIM + 0x46C, '<I', vflags)
                        o.write(VICTIM + 0x530, '<i', vstate)
                    if ctype == 2 and victim_kind == 0:
                        victim_kind = 1  # the exe reads a null victim here
                        o.write(VICTIM + 0x36, '<B', 3)
                        o.write(VICTIM + 0x598, '<i', vtype)
                        o.write(VICTIM + 0x46C, '<I', vflags)
                        o.write(VICTIM + 0x530, '<i', vstate)
                    o.write(WANTED + 0x14, '<f', rng.choice([1.0, 1.0, 0.0, -1.0, float('nan')]))
                    o.case.update(valid=int(rng.random() < 0.7), crim_level=rng.choice([0, 0, 1, 3]),
                                  german=int(rng.random() < 0.3), presence=rng.choice([0, 0, 1, 2]), record=1)
                    o.call(FUNCS[op], ctype, VICTIM if victim_kind else 0, crim)
                    o.case['record'] = 0
                    a = [ctype, victim_kind, int(crim == PLAYER) | (o.read(PLAYER + 0x598, '<i')[0] << 4),
                         struct.unpack('<I', struct.pack('<f', o.read(WANTED + 0x14, '<f')[0]))[0]]
                    f.write('crime %x %x %x %x %x %x %x %x %x\n' % (vtype, vflags, vstate, o.case['valid'],
                            o.case['crim_level'], o.case['german'], o.case['presence'], VICTIM, 0))
                elif op == 'update':
                    world.update(weather=rng.choice([0, 1, 4]), presence=rng.choice([0, 0, 1]), vehicle=0, record=0)
                    o.apply_world(world)
                    o.call(FUNCS[op], this=WANTED)
                    a = [world['weather'], world['presence'], 0, 0]
                f.write('%s %s %x\n%s\n' % (op, ' '.join('%x' % (v & 0xFFFFFFFF) for v in a), time,
                                            o.snapshot()))
                f.write('result %x\n' % (result & 0xFFFFFFFF))
            f.write('end\n')


if __name__ == '__main__':
    main()
