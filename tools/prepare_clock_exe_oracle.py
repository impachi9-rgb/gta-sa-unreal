"""Run the 1.0 US CClock functions in Unicorn over random clock states.

CClock::Initialise (0x52CD90), Update (0x52CF10), NormaliseGameClock (0x52CDE0),
OffsetClockByADay (0x52D0B0), SetGameClock (0x52D150), GetGameClockMinutesUntil (0x52CEB0),
GetIsTimeInRange (0x52CEE0), StoreClock (0x52D020) and RestoreClock (0x52D070) run unmodified on
the clock globals; CStats::IncrementStat (0x55C180), which Update calls once per day, is
recorded instead of run. Each fixture line is

    <op> <arguments> | <clock before> | <clock after> <result> <days-passed stat calls>

where a clock is: seconds minutes hours day month weekday lastTick msPerMinute stored and the
stored seconds minutes hours day month, all decimal. Months stay in 1..12 (the executable reads
the day table at month - 1 without a check); msPerMinute is never 0 (Update divides by it).
Only generated fixture data is written.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random
import struct

from prepare_collision_oracle import Oracle
from prepare_ped_physics_oracle import EXE_HASH
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EIP, UC_X86_REG_ESP

INITIALISE = 0x52CD90
UPDATE = 0x52CF10
NORMALISE = 0x52CDE0
OFFSET_BY_A_DAY = 0x52D0B0
SET_GAME_CLOCK = 0x52D150
MINUTES_UNTIL = 0x52CEB0
IS_TIME_IN_RANGE = 0x52CEE0
STORE = 0x52D020
RESTORE = 0x52D070
INCREMENT_STAT = 0x55C180

TIME_MS = 0xB7CB84
CHEAT_FASTER_CLOCK = 0x96913B
CHEAT_ALWAYS_MIDNIGHT = 0x969167
CHEAT_ORANGE_SKY = 0x969168

# name, address, struct format
CLOCK = (('seconds', 0xB70150, '<H'), ('minutes', 0xB70152, '<B'), ('hours', 0xB70153, '<B'),
         ('day', 0xB70154, '<B'), ('month', 0xB70155, '<B'), ('weekday', 0xB7014E, '<B'),
         ('lastTick', 0xB70158, '<I'), ('msPerMinute', 0xB7015C, '<I'), ('stored', 0xB70144, '<B'),
         ('storedSeconds', 0xB70148, '<H'), ('storedMinutes', 0xB7014A, '<B'), ('storedHours', 0xB7014B, '<B'),
         ('storedDay', 0xB7014C, '<B'), ('storedMonth', 0xB7014D, '<B'))


class ClockOracle(Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.stat_calls = 0

        def increment_stat(uc, address, size, _):
            sp = uc.reg_read(UC_X86_REG_ESP)
            stat, amount = struct.unpack('<If', uc.mem_read(sp + 4, 8))
            if stat != 0x86 or amount != 1.0:
                raise RuntimeError(f'unexpected IncrementStat({stat:#x}, {amount})')
            self.stat_calls += 1
            uc.reg_write(UC_X86_REG_ESP, sp + 4)
            uc.reg_write(UC_X86_REG_EIP, struct.unpack('<I', uc.mem_read(sp, 4))[0])
        self.uc.hook_add(UC_HOOK_CODE, increment_stat, begin=INCREMENT_STAT, end=INCREMENT_STAT)

    def put(self, address, fmt, value):
        self.uc.mem_write(address, struct.pack(fmt, value))

    def state(self):
        return [self.read(address, fmt)[0] for _, address, fmt in CLOCK]

    def set_state(self, values):
        for (_, address, fmt), value in zip(CLOCK, values):
            self.put(address, fmt, value)


def random_state(rng):
    def byte(low, high, wide=0.1):
        return rng.randrange(256) if rng.random() < wide else rng.randint(low, high)
    seconds = rng.choice([rng.randrange(60), rng.randrange(60), rng.randrange(65536), 59, 60, 0])
    return [seconds, byte(0, 59), byte(0, 23), rng.choice([byte(1, 31, 0.05), 28, 29, 30, 31, 32]),
            rng.randint(1, 12), rng.choice([rng.randint(1, 7), 7, 1, rng.randrange(256)]),
            rng.getrandbits(32), rng.choice([1000, 1000, 1, 2, 60000, rng.randint(1, 5000), 0x80000000, 0xFFFFFFFF]),
            rng.randrange(2), rng.randrange(65536), rng.randrange(256), rng.randrange(256),
            rng.randrange(256), rng.randint(1, 12)]


def prepare(args):
    o = ClockOracle(args.exe)
    rng = random.Random(0x52CF10)
    counts = {}
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        for case in range(args.cases):
            before = random_state(rng)
            o.set_state(before)
            o.stat_calls = 0
            op = rng.choice(['update'] * 6 + ['init', 'normalise', 'offset', 'set', 'minutes', 'range', 'store',
                                              'restore'])
            result = 0
            if op == 'init':
                now = rng.getrandbits(32)
                per_minute = rng.choice([1000, 1, rng.randint(1, 100000)])
                o.put(TIME_MS, '<I', now)
                o.call(INITIALISE, per_minute)
                arguments = [per_minute, now]
            elif op == 'update':
                last = before[6]
                now = rng.choice([last + before[7] + rng.randint(-3, 3), last + rng.randint(0, 5000),
                                  last - rng.randint(1, 5000), rng.getrandbits(32), last ^ 0x80000000])
                now &= 0xFFFFFFFF
                cheats = [int(rng.random() < 0.1), int(rng.random() < 0.05), int(rng.random() < 0.05)]
                o.put(TIME_MS, '<I', now)
                for address, value in zip((CHEAT_FASTER_CLOCK, CHEAT_ALWAYS_MIDNIGHT, CHEAT_ORANGE_SKY), cheats):
                    o.put(address, '<B', value)
                o.call(UPDATE)
                arguments = [now, *cheats]
            elif op == 'normalise':
                o.call(NORMALISE)
                arguments = []
            elif op == 'offset':
                forward = rng.randrange(2)
                o.call(OFFSET_BY_A_DAY, forward)
                arguments = [forward]
            elif op == 'set':
                now = rng.getrandbits(32)
                hours, minutes = rng.choice([(rng.randrange(24), rng.randrange(60)), (rng.randrange(256), rng.randrange(256))])
                weekday = rng.choice([0, 0, rng.randint(1, 7), rng.randrange(256)])
                o.put(TIME_MS, '<I', now)
                o.call(SET_GAME_CLOCK, hours, minutes, weekday)
                arguments = [hours, minutes, weekday, now]
            elif op == 'minutes':
                hours, minutes = rng.choice([(rng.randrange(24), rng.randrange(60)), (before[2], before[1]),
                                             (rng.randrange(256), rng.randrange(256))])
                result = o.call(MINUTES_UNTIL, hours, minutes)
                arguments = [hours, minutes]
            elif op == 'range':
                start, end = rng.randrange(25), rng.randrange(25)
                result = o.call(IS_TIME_IN_RANGE, start, end) & 0xFF
                arguments = [start, end]
            elif op == 'store':
                o.call(STORE)
                arguments = []
            else:
                o.call(RESTORE)
                arguments = []
            counts[op] = counts.get(op, 0) + 1
            after = o.state()
            out.write(f"{op} {' '.join(map(str, arguments))} | {' '.join(map(str, before))} | "
                      f"{' '.join(map(str, after))} {result} {o.stat_calls}\n")
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'cases': counts,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86; original CClock functions, CStats::IncrementStat recorded'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'clock cases {counts}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--cases', type=int, default=60000)
    prepare(parser.parse_args())
