"""Run the executable's player-death functions on generated cases (docs/notes/player-death.ru.md):
CRestart::FindClosestHospitalRestartPoint (0x460850) and FindClosestPoliceRestartPoint (0x460A50),
CGameLogic::PassTime (0x4414C0), the big-message half of CMessages::Process (0x69EE60) and
CHud::DrawBustedWastedMessage (0x58CA50). The functions run unmodified; CTheZones'
GetLevelFromPosition, CStats::IncrementStat, CClock::SetGameClock, CPickups::PassTime and the
CFont / CHudColours calls are host services that record what they are given."""
import argparse
from pathlib import Path
import random
import struct

from surfaces_handling_oracle import Oracle, bits, f32, identity
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

OUT = 0x2080000
LEVEL, INCREMENT_STAT, SET_CLOCK, PICKUPS_PASS = 0x572300, 0x55C180, 0x52D150, 0x455200
FONT_NOOPS = [0x7195C0, 0x7195B0, 0x719600, 0x719610, 0x719490, 0x719590]
SET_SCALE, SET_DROP, SET_COLOR, PRINT_BOTTOM, GET_RGBA = 0x719380, 0x719510, 0x719430, 0x71A820, 0x58FEE0
HOSPITAL = dict(fn=0x460850, count=0xA4326C, when=0xA432C0, heading=0xA432E8, points=0xA43318,
                extra=0xA43414, radius=0xA43258, extra_heading=0xA43254)
POLICE = dict(fn=0x460A50, count=0xA43268, when=0xA43270, heading=0xA43298, points=0xA43390,
              extra=0xA43420, radius=0xA43250, extra_heading=0xA4324C)
BIG = 0xC1A970
TEXT_BASE = 0x2090000


def level_of(x):
    # The test's CTheZones::GetLevelFromPosition, shared with tests/player_death_comparison.cpp.
    return 0 if x < -1000.0 else 1 if x < 0.0 else 2 if x < 1000.0 else 3


class DeathOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.calls = []
        for address in [LEVEL, INCREMENT_STAT, SET_CLOCK, PICKUPS_PASS, SET_SCALE, SET_DROP, SET_COLOR,
                        PRINT_BOTTOM, GET_RGBA] + FONT_NOOPS:
            self.uc.hook_add(UC_HOOK_CODE, self.services, begin=address, end=address)

    def ret(self, uc, sp, result, pop):
        uc.reg_write(UC_X86_REG_EAX, result & 0xffffffff)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
        uc.reg_write(UC_X86_REG_EIP, self.read(sp, '<I')[0])

    def services(self, uc, address, size, user):
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda n: self.read(sp + 4 + 4 * n, '<I')[0]
        if address == LEVEL:
            x = self.read(arg(0), '<f')[0]
            return self.ret(uc, sp, level_of(x), 0)
        if address == INCREMENT_STAT:
            self.calls.append(('I', arg(0) & 0xffff, arg(1)))
            return self.ret(uc, sp, 0, 0)
        if address == SET_CLOCK:
            self.calls.append(('C', arg(0) & 0xff, arg(1) & 0xff, arg(2) & 0xff))
            return self.ret(uc, sp, 0, 0)
        if address == PICKUPS_PASS:
            self.calls.append(('P', arg(0)))
            return self.ret(uc, sp, 0, 0)
        if address == SET_SCALE:
            self.calls.append(('S', arg(0), arg(1)))
            return self.ret(uc, sp, 0, 0)
        if address == SET_DROP:
            self.calls.append(('D', arg(0)))
            return self.ret(uc, sp, 0, 0)
        if address == SET_COLOR:
            self.calls.append(('K', arg(0)))
            return self.ret(uc, sp, 0, 0)
        if address == PRINT_BOTTOM:
            self.calls.append(('T', arg(0), arg(1)))
            return self.ret(uc, sp, 0, 0)
        if address == GET_RGBA:
            # CHudColours::GetRGBA(out, colour, alpha), thiscall: the colour index and the alpha.
            out = arg(0)
            self.write(out, '<4B', arg(1) & 0xff, 0, 0, arg(2) & 0xff)
            return self.ret(uc, sp, out, 12)
        return self.ret(uc, sp, 0, 0)


def restart_cases(o, emit, rng):
    for case in range(4000):
        table = HOSPITAL if case % 2 == 0 else POLICE
        n = rng.randrange(0, 11)
        stat = rng.randrange(0, 5)
        o.write(0xB78E20 + 0xB5 * 4, '<i', stat)
        o.write(table['count'], '<H', n)
        rows = []
        for i in range(n):
            x, y, z = f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-3000, 3000)), f32(rng.uniform(0, 60))
            h, town = f32(rng.uniform(-360, 360)), rng.randrange(0, 5)
            o.write(table['points'] + 12 * i, '<3f', x, y, z)
            o.write(table['heading'] + 4 * i, '<f', h)
            o.write(table['when'] + 4 * i, '<i', town)
            rows.append((bits(x), bits(y), bits(z), bits(h), town))
        override = rng.random() < 0.1
        ov = [f32(rng.uniform(-3000, 3000)) for _ in range(4)]
        o.write(0xA43264, '<B', int(override))
        o.write(0xA43408, '<3f', *ov[:3])
        o.write(0xA43260, '<f', ov[3])
        base = rng.random() < 0.15
        bp = [f32(rng.uniform(-3000, 3000)) for _ in range(3)]
        o.write(0xA43248, '<B', int(base))
        o.write(0xA4342C, '<3f', *bp)
        p = [f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-3000, 3000)), f32(rng.uniform(0, 60))]
        if n and rng.random() < 0.3:
            # Near a point, in or out of a town that counts.
            r = rows[rng.randrange(n)]
            p = [f32(struct.unpack('<f', struct.pack('<I', r[0]))[0] + rng.uniform(-50, 50)),
                 f32(struct.unpack('<f', struct.pack('<I', r[1]))[0] + rng.uniform(-50, 50)), p[2]]
        radius = 0.0 if rng.random() < 0.6 else f32(rng.choice([0.0, rng.uniform(1, 800)]))
        ex = [f32(p[0] + rng.uniform(-600, 600)), f32(p[1] + rng.uniform(-600, 600)), f32(rng.uniform(0, 50))]
        eh = f32(rng.uniform(-180, 180))
        o.write(table['extra'], '<3f', *ex)
        o.write(table['radius'], '<f', radius)
        o.write(table['extra_heading'], '<f', eh)
        o.write(OUT, '<4I', 0x7FC00001, 0x7FC00002, 0x7FC00003, 0x7FC00004)
        o.call(table['fn'], bits(p[0]), bits(p[1]), bits(p[2]), OUT, OUT + 12)
        result = o.read(OUT, '<4I')
        emit('R', case % 2, stat, n, *[v for r in rows for v in r], int(override), *map(bits, ov), int(base),
             *map(bits, bp), bits(radius), *map(bits, ex), bits(eh), *map(bits, p), *result,
             o.read(0xA43264, '<B')[0], o.read(0xA43248, '<B')[0])


def pass_time_cases(o, emit, rng):
    for case in range(2000):
        minutes = rng.choice([720, rng.randrange(0, 5000), rng.randrange(0, 200000)])
        hours, mins, day = rng.randrange(0, 24), rng.randrange(0, 60), rng.randrange(1, 8)
        o.write(0xB70153, '<B', hours)
        o.write(0xB70152, '<B', mins)
        o.write(0xB7014E, '<B', day)
        o.calls = []
        o.call(0x4414C0, minutes)
        stats = [c for c in o.calls if c[0] == 'I']
        clock = [c for c in o.calls if c[0] == 'C']
        pickups = [c for c in o.calls if c[0] == 'P']
        assert all(c[1] == 0x86 and c[2] == 0x3F800000 for c in stats)
        emit('P', minutes, hours, mins, day, len(stats), *clock[0][1:], pickups[0][1])


def message_cases(o, emit, rng):
    for case in range(3000):
        now = rng.randrange(0, 1 << 32)
        o.write(0xB7CB84, '<I', now)
        o.write(0xC1A7F0, '<I', 0)  # no brief message
        rows = []
        for style in range(7):
            length = rng.randrange(0, 5)
            for i in range(4):
                entry = BIG + (style * 4 + i) * 0x30
                text = TEXT_BASE + style * 16 + i if i < length else 0
                time = rng.choice([0, rng.randrange(0, 10000), rng.randrange(0, 1 << 32)])
                created = rng.choice([now, (now - rng.randrange(0, 20000)) & 0xffffffff, rng.randrange(0, 1 << 32)])
                o.write(entry, '<IHxxII', text, 0, time, created)
                rows.append((text, time, created))
        o.call(0x69EE60)
        after = []
        for style in range(7):
            for i in range(4):
                entry = BIG + (style * 4 + i) * 0x30
                text, _, time, created = o.read(entry, '<IHxxII')
                after.append((text, time, created))
        emit('M', now, *[v for r in rows for v in r], *[v for r in after for v in r])


def wasted_cases(o, emit, rng):
    for case in range(600):
        width, height = rng.choice([(640, 480), (800, 600), (1280, 720), (1920, 1080), (2560, 1440), (2000, 1125)])
        o.write(0xC17044, '<2i', width, height)
        o.write(0xBAB224, '<I', rng.choice([0, 1]))
        o.write(0xBAB220, '<f', f32(rng.uniform(0, 500)))
        o.write(0xBAA3E4, '<f', rng.choice([0.0, 1.0]))
        o.write(0xBAA3AC, '<f', f32(rng.choice([0.0, rng.uniform(0, 300)])))
        o.write(0xBAA448, '<I', 0)
        o.write(0xBAA930, '<I', 0)
        o.write(0xBAACC0, '<B', 0)
        start = [o.read(0xBAB224, '<I')[0], *o.read(0xBAB220, '<I'), *o.read(0xBAA3E4, '<I'), *o.read(0xBAA3AC, '<I')]
        emit('W', case, width, height, *start)
        for frame in range(rng.randrange(1, 40)):
            present = rng.random() < 0.9
            o.write(0xBAADC0, '<B', ord('W') if present else 0)
            step = f32(rng.choice([1.0, 50.0 / 30.0, 50.0 / 60.0, rng.uniform(0.05, 3.0)]))
            o.write(0xB7CB5C, '<f', step)
            o.calls = []
            o.call(0x58CA50)
            drawn = [c for c in o.calls if c[0] in 'SDKT']
            emit('w', int(present), bits(step), *o.read(0xBAB220, '<I'), *o.read(0xBAA3E4, '<I'),
                 *o.read(0xBAA3AC, '<I'), len(drawn), *[v for c in drawn for v in c[1:]])


def main():
    p = argparse.ArgumentParser()
    p.add_argument('exe', type=Path)
    p.add_argument('output', type=Path)
    a = p.parse_args()
    o = DeathOracle(a.exe)
    a.output.parent.mkdir(parents=True, exist_ok=True)
    with a.output.open('w', encoding='ascii', newline='\n') as f:
        emit = lambda *v: f.write(' '.join(map(str, v)) + '\n')
        rng = random.Random(0xDEAD145)
        restart_cases(o, emit, rng)
        pass_time_cases(o, emit, rng)
        message_cases(o, emit, rng)
        wasted_cases(o, emit, rng)
    identity(a.exe, [], a.output, {}, None)


if __name__ == '__main__':
    main()
