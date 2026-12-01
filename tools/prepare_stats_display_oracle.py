"""Run CStats::ConstructStatLine of the 1.0 US executable in Unicorn for tests/stats_display_comparison.cpp.

ConstructStatLine (0x55A780) runs as it is over generated stats, with the page tables
(0x8CD8A0..0x8CDE08) of the image, and so do the functions it calls: BuildStatLine (0x559230),
GetStatValue, ConvertToMins/Secs, GetPercentageProgress, PopulateFavoriteRadioStationList and
FindMost/LeastFavoriteRadioStation, CAERadioTrackManager::GetRadioStationNameKey,
CLocalisation::Metric and GermanGame, the GXT copies (0x718600, 0x718660, 0x719240, 0x69F7E0)
and _ftol. CText::Get, sprintf, FindPlayerPed, CPed::GetWeaponSkill and
CAudioEngine::GetRadioStationListenTimes are answered here; a call to anything else stops the run.
sprintf is formatted by Python, so the fixture checks the formats and arguments the executable
passes, not the digits of its C runtime.

Only generated oracle data is written.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random
import struct
import zlib

from prepare_collision_oracle import EXE_HASH, Oracle
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP

CONSTRUCT_STAT_LINE = 0x55A780
FLOATS, INTS, PEDS_KILLED = 0xB79380, 0xB79000, 0xB78E90
TIME_MS, PLAYER_PED = 0xB7CB84, 0xB7CD98
TAGS_TOTAL, TAGS_SPRAYED, STUNT_JUMPS = 0xA9AD70, 0xA9AD74, 0xA9A89C
GANG_STRENGTH, GANG_RATINGS, TERRITORY = 0x96AB2C, 0x96AB38, 0x96AB9C
METRIC, GERMAN = 0xBA67CC, 0xB9B7ED
LABEL, VALUE, BAR_STAT = 0xC1B100, 0xC1AED8, 0xB794CC

NATIVE = [
    (0x55A780, 0x55B6D4), (0x40211F, 0x402129), (0x401240, 0x401258), (0x401711, 0x401729),
    (0x558E40, 0x558E61), (0x558EC0, 0x558FA0), (0x558FA0, 0x559010), (0x559010, 0x559080),
    (0x5591E0, 0x559230), (0x559230, 0x55950F), (0x559540, 0x5595A0),
    (0x719240, 0x7192C0), (0x718600, 0x718626), (0x718660, 0x718683), (0x69F7E0, 0x69F8C0),
    (0x56D200, 0x56D20B), (0x56D220, 0x56D22B), (0x507010, 0x50701A), (0x4E8380, 0x4E83E0),
    (0x821B40, 0x821BB5), (0x4012BB, 0x4012C6),
]

PAGE_STATS = {}


def gxt_text(key):
    """The text the stub answers for a key: some with formatting tokens, some with GXT letters."""
    h = zlib.crc32(key.encode())
    if key == 'FEST_OO':
        return b'of\x85'
    if key == 'ST_MILE':
        return b'mi\xb0les'          # 0xB0 maps to 0 in 0x69F7E0: the %s ends there
    if h % 4 == 0:
        return b'~r~' + key.encode() + b'~w~ x'
    if h % 4 == 1:
        return key.encode() + b'\x8a'
    return key.encode()


class StatsOracle(Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.error = None
        self.texts = {}
        self.strings = {}
        self.ped = self.alloc(bytes(0x800))
        self.listen = self.alloc(bytes(14 * 4))
        self.skills = {}
        arg = lambda index: self.read(self.uc.reg_read(UC_X86_REG_ESP) + 4 + 4 * index, '<I')[0]
        self.arg = arg
        self.stubs = {
            0x821BB5: (0, self.sprintf),
            0x6A0050: (4, self.get_text),
            0x56E210: (0, lambda: self.ped),
            0x5E3B60: (4, lambda: self.skills.get(struct.unpack('<i', struct.pack('<I', arg(0)))[0], 0)),
            0x507020: (0, lambda: self.listen),
        }
        self.uc.hook_add(UC_HOOK_CODE, self.step)

    def cstring(self, address, limit=512):
        return bytes(self.uc.mem_read(address, limit)).split(b'\0')[0]

    def get_text(self):
        key = self.cstring(self.arg(0)).decode('latin-1')
        if key not in self.strings:
            text = gxt_text(key)
            self.texts[key] = text
            self.strings[key] = self.alloc(text + b'\0')
        return self.strings[key]

    def sprintf(self):
        out_address, fmt = self.arg(0), self.cstring(self.arg(1)).decode('latin-1')
        index, out, i = 2, '', 0
        while i < len(fmt):
            c = fmt[i]
            if c != '%':
                out += c
                i += 1
                continue
            j = i + 1
            while fmt[j] not in 'dsf%':
                j += 1
            spec = fmt[i:j + 1]
            if spec == '%%':
                out += '%'
            elif spec[-1] == 'd':
                value = struct.unpack('<i', struct.pack('<I', self.arg(index)))[0]
                out += spec % value
                index += 1
            elif spec[-1] == 's':
                out += self.cstring(self.arg(index)).decode('latin-1')
                index += 1
            else:
                low, high = self.arg(index), self.arg(index + 1)
                out += spec % struct.unpack('<d', struct.pack('<II', low, high))[0]
                index += 2
            i = j + 1
        self.uc.mem_write(out_address, out.encode('latin-1') + b'\0')
        return len(out)

    def write(self, address, fmt, *values):
        self.uc.mem_write(address, struct.pack(fmt, *values))

    def step(self, uc, address, _size, _data):
        if address >= 0x3000000 or any(begin <= address < end for begin, end in NATIVE):
            return
        stub = self.stubs.get(address)
        if stub is None:
            sp = uc.reg_read(UC_X86_REG_ESP)
            self.error = f'call to {address:#x} (from {self.read(sp, "<I")[0]:#x}) has no stub'
            uc.emu_stop()
            return
        try:
            result = stub[1]()
        except Exception as error:  # Unicorn does not pass a hook's exception on
            self.error = f'stub {address:#x}: {error!r}'
            uc.emu_stop()
            return
        sp = uc.reg_read(UC_X86_REG_ESP)
        if isinstance(result, int):
            uc.reg_write(UC_X86_REG_EAX, result & 0xFFFFFFFF)
        uc.reg_write(UC_X86_REG_EIP, self.read(sp, '<I')[0])
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + stub[0])

    def set_world(self, w):
        self.write(FLOATS, '<82I', *w['floats'])
        self.write(INTS, '<223i', *w['ints'])
        self.write(PEDS_KILLED, '<32i', *w['peds'])
        self.write(TIME_MS, '<I', w['time'])
        self.write(PLAYER_PED, '<I', self.ped)
        self.write(self.ped + 0x548, '<I', w['armour'])
        self.write(self.ped + 0x718, '<b', 3)
        self.write(self.ped + 0x5A0 + 3 * 0x1C, '<i', w['weapon'])
        self.write(TAGS_TOTAL, '<i', w['tags_total'])
        self.write(TAGS_SPRAYED, '<i', w['tags_sprayed'])
        self.write(STUNT_JUMPS, '<i', w['jumps'])
        self.write(GANG_STRENGTH, '<3i', *w['strength'])
        self.write(GANG_RATINGS, '<3i', *w['ratings'])
        self.write(TERRITORY, '<I', w['territory'])
        self.write(METRIC, '<B', w['metric'])
        self.write(GERMAN, '<B', w['german'])
        self.write(self.listen, '<14i', *w['listen'])
        self.skills = {22 + i: s for i, s in enumerate(w['skills'])}

    def line(self, line, page):
        self.uc.mem_write(LABEL, b'\0' * 8)
        self.uc.mem_write(VALUE, b'\0' * 8)
        self.write(BAR_STAT, '<H', 0)
        self.error = None
        try:
            result = self.call(CONSTRUCT_STAT_LINE, line & 0xFFFFFFFF, page)
        except Exception:
            if self.error:
                raise RuntimeError(self.error) from None
            raise
        result = struct.unpack('<i', struct.pack('<I', result))[0]
        return result, self.cstring(LABEL), self.cstring(VALUE), self.read(BAR_STAT, '<H')[0]


def f32(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def random_value(rng, is_float):
    r = rng.random()
    if r < 0.45:
        return 0
    if r < 0.55:
        return -rng.randrange(1, 2000)
    if r < 0.85:
        return rng.randrange(1, 1200) + (rng.random() if is_float else 0)
    if r < 0.92:
        return rng.randrange(1, 10_000_000)
    if r < 0.95:
        return rng.randrange(1 << 24, 0x7FFFFFFF) * rng.choice([1, -1])   # not exact as a float
    return rng.choice([1, 2, 5, 9, 10, 59, 60, 61, 299999, 300000, 3600000, 36000000, 360000000])


def random_world(rng):
    floats = []
    for _ in range(82):
        v = random_value(rng, True)
        if rng.random() < 0.01:
            floats.append(rng.choice([0x7FC00000, 0xFF800000, 0x7F800000]))
        else:
            floats.append(f32(float(v)))
    ints = [int(random_value(rng, False)) for _ in range(223)]
    # Stats 143 (driving school), 169/173 (milliseconds), 133 for the useful ranges.
    ints[143 - 120] = rng.randrange(-1, 11)
    for stat in (169, 173):
        if rng.random() < 0.6:
            ints[stat - 120] = rng.choice([0, 4 * 60000, 299999, 300000, 9 * 60000, 25 * 60000, 40 * 60000,
                                           rng.randrange(0, 200 * 3600000), -rng.randrange(1, 3600000),
                                           rng.randrange(0, 3 * 3600000)])
    peds = [rng.choice([0, 0, 0, rng.randrange(1, 300), 0xFFFFFFFF - rng.randrange(10)]) for _ in range(32)]
    peds = [p if p < 0x80000000 else p - (1 << 32) for p in peds]
    listen = [0] * 14 if rng.random() < 0.3 else [rng.choice([0, rng.randrange(1, 100000), -5]) for _ in range(14)]
    return {
        'floats': floats, 'ints': ints, 'peds': peds,
        'time': rng.choice([0, 59999, 60000, rng.randrange(0, 0xFFFFFFFF)]),
        'armour': f32(rng.choice([0.0, 50.5, 100.0, 150.0, rng.uniform(-10, 300)])),
        'weapon': rng.choice([0, 21, 22, 25, 28, 29, 31, 32, 33, 34, 0x10020, rng.randrange(0, 50)]),
        'tags_total': rng.randrange(0, 101), 'tags_sprayed': rng.randrange(0, 101), 'jumps': rng.randrange(0, 71),
        'strength': [rng.randrange(-5, 50) for _ in range(3)],
        'ratings': [rng.choice([-1, 0, 1, 2, rng.randrange(-3, 10)]) for _ in range(3)],
        'territory': f32(rng.choice([0.0, 0.25, 0.3333333, 1.0, rng.random()])),
        'metric': int(rng.random() < 0.4), 'german': int(rng.random() < 0.2),
        'listen': listen, 'skills': [rng.choice([0, 1, 2, -1, 3]) for _ in range(11)],
    }


def world_line(w):
    hexes = lambda values: ','.join(f'{v & 0xFFFFFFFF:x}' for v in values)
    return ' '.join([
        'world', str(w['metric']), str(w['german']), str(w['time']), f"{w['armour']:x}", str(w['weapon']),
        str(w['tags_sprayed']), str(w['tags_total']), str(w['jumps']), hexes(w['ratings']), hexes(w['strength']),
        f"{w['territory']:x}", hexes(w['listen']), hexes(w['skills']), hexes(w['floats']), hexes(w['ints']),
        hexes(w['peds'])])


def prepare(args):
    oracle = StatsOracle(args.exe)
    rng = random.Random(0x53544154)
    lines, counts = [], {'worlds': 0, 'lines': 0}
    for _ in range(args.worlds):
        w = random_world(rng)
        oracle.set_world(w)
        lines.append(world_line(w))
        counts['worlds'] += 1
        for page in list(range(9)) + [rng.randrange(9, 256)]:
            total, *_ = oracle.line(99999, page)
            for line in [99999, -1] + list(range(0, max(total, 0) + 2)):
                result, label, value, bar = oracle.line(line, page)
                if line == 99999 and result != total:
                    raise RuntimeError('ConstructStatLine counted differently twice')
                lines.append(f'line {page} {line} {result} {label.hex() or "-"} {value.hex() or "-"} {bar}')
                counts['lines'] += 1
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        for key, text in sorted(oracle.texts.items()):
            out.write(f'text {key} {text.hex()}\n')
        for line in lines:
            out.write(line + '\n')
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, **counts,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86; CStats::ConstructStatLine (0x55A780) with BuildStatLine and the image page '
                          'tables; CText::Get, sprintf (Python formatting), FindPlayerPed, CPed::GetWeaponSkill and '
                          'GetRadioStationListenTimes answered by stubs'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(', '.join(f'{count} {name}' for name, count in counts.items()))


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--worlds', type=int, default=400)
    prepare(parser.parse_args())
