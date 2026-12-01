"""Run the 1.0 US weapon.dat and melee.dat loaders in Unicorn.

Usage: python tools/prepare_weapon_info_oracle.py <gta_sa.exe> <weapon.dat> <melee.dat> <output dir>
           [--cases N] [--upstream DIR]

CWeaponInfo::Initialise (0x5BF750, which ends in LoadWeaponData 0x5BE670) and
CTaskSimpleFight::LoadMeleeData (0x5BEDC0) run unmodified, together with FindWeaponType,
FindWeaponFireType, GetComboType, the hit level and hit animation lookups and the CRT's
strncmp, _stricmp and floor. Substituted: _stricmp (C locale; the CRT's reads the
thread locale through TLS imports), CFileMgr::OpenFile/CloseFile and
CFileLoader::LoadLine (the lines of the given file), sscanf (a character-level %s/%d/%x/%f
reader), the CAnimManager group count (the 118 stock definitions, which are static data at
0x8AA5A8) and CModelInfo::ms_modelInfoPtrs (one record per model id; the +0x24 weapon type
writes are read back).

Case 0 is the user's own files; the other cases are seeded mutations of them (dropped,
repeated and swapped tokens, other skills, groups and names, cut lines, stray lines), which
reach the loaders' quirks: fields that keep the previous line's values, the persistent table
index of a skill row, the hit level taken from one character. Each case writes its two input
files and the loaded tables as hex to the output directory, which is derived data in the build
directory.
"""
import argparse
from pathlib import Path
import random
import re
import struct

from surfaces_handling_oracle import Oracle, identity
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP

SOURCES = {
    'WeaponInfo.cpp': None,
}

INFO, INFO_COUNT, INFO_SIZE = 0xC8AAB8, 80, 0x70
AIM, AIM_COUNT, AIM_SIZE = 0xC8A8A8, 21, 0x18
COMBO, COMBO_COUNT, COMBO_SIZE = 0xC170D0, 13, 0x88
LEVEL, LEVEL_COUNT, LEVEL_SIZE = 0xC177D0, 7, 12
GROUP_COUNT, STOCK_GROUPS = 0xB4EA28, 118
MODEL_PTRS, MODEL_BASE, MODEL_COUNT, MODEL_STRIDE = 0xA9B0C8, 0x7000000, 20000, 0x40
SPACE = ' \t\n\v\f\r'


class LoaderOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.uc.mem_map(MODEL_BASE, 0x200000)
        # _stricmp reads the thread's locale through _getptd (TLS imports): C-locale compare.
        self.uc.hook_add(UC_HOOK_CODE, self.service, begin=0x8229b6, end=0x8229b6)

    def cstring(self, address):
        return bytes(self.uc.mem_read(address, 4096)).split(b'\0')[0].decode('latin-1')

    def scan(self, source, fmt, targets):
        position = count = 0
        patterns = {'s': r'[^ \t\n\v\f\r]+', 'd': r'[+-]?[0-9]+', 'x': r'(?:0[xX](?=[0-9a-fA-F]))?[0-9a-fA-F]+',
                    'f': r'[+-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?'}
        for spec in re.finditer(r'%([*]?)([sdfx])', fmt):
            skip, kind = spec.groups()
            tail = source[position:].lstrip(SPACE)
            position = len(source) - len(tail)
            match = re.match(patterns[kind], tail)
            if not match:
                break
            token = match[0]
            position += len(token)
            if skip:
                continue
            target = targets(count)
            if kind == 's':
                self.uc.mem_write(target, token.encode('latin-1') + b'\0')
            elif kind == 'f':
                self.write(target, '<f', float(token))
            else:
                digits = token[2:] if kind == 'x' and token[:2].lower() == '0x' else token
                value = int(digits, 16 if kind == 'x' else 10)
                value = max(-(1 << 63), min((1 << 63) - 1, value))  # strtoll saturates
                self.write(target, '<I', value & 0xffffffff)
            count += 1
        return count

    def service(self, uc, address, size, user):
        if address == 0x8229b6:
            sp = uc.reg_read(UC_X86_REG_ESP)
            a = self.cstring(self.read(sp + 4, '<I')[0]).lower().encode('latin-1')
            b = self.cstring(self.read(sp + 8, '<I')[0]).lower().encode('latin-1')
            ret, = self.read(sp, '<I')
            uc.reg_write(UC_X86_REG_EAX, 0 if a == b else (0xffffffff if a < b else 1))
            uc.reg_write(UC_X86_REG_ESP, sp + 4)
            uc.reg_write(UC_X86_REG_EIP, ret)
            return
        if address == 0x536f80:
            sp = uc.reg_read(UC_X86_REG_ESP)
            line = next(self.lines, None)
            result = 0
            if line is not None:
                line = ''.join(' ' if c == ',' or ord(c) < 32 else c for c in line).lstrip(' ')
                uc.mem_write(0x3010000, line.encode('latin-1') + b'\0')
                result = 0x3010000
            ret, = self.read(sp, '<I')
            uc.reg_write(UC_X86_REG_EAX, result)
            uc.reg_write(UC_X86_REG_ESP, sp + 4)
            uc.reg_write(UC_X86_REG_EIP, ret)
            return
        super().service(uc, address, size, user)

    def feed(self, data):
        text = data.decode('latin-1')
        chunks = []
        for line in text.splitlines(keepends=True):
            chunks.extend(line[i:i + 511] for i in range(0, len(line), 511))
        self.lines = iter(chunks)

    def reset(self):
        # Zero the stack frames the loaders keep locals in (the port starts from zeros), the
        # tables and the model records.
        self.uc.mem_write(0x20e0000, bytes(0x10000))
        self.uc.mem_write(MODEL_BASE, bytes(MODEL_COUNT * MODEL_STRIDE))
        self.write(GROUP_COUNT, '<I', STOCK_GROUPS)
        self.write(MODEL_PTRS, '<%dI' % MODEL_COUNT, *[MODEL_BASE + i * MODEL_STRIDE for i in range(MODEL_COUNT)])
        self.uc.mem_write(COMBO, bytes(COMBO_COUNT * COMBO_SIZE))

    def run(self, weapon, melee):
        self.reset()
        self.write(MODEL_BASE + 0x24, '<I', 0)
        for i in range(MODEL_COUNT):
            self.write(MODEL_BASE + i * MODEL_STRIDE + 0x24, '<i', -1)
        self.feed(weapon)
        self.call(0x5BF750)
        self.feed(melee)
        # Each loader's locals start from zero in the port; the weapon loader leaves its strings
        # on the stack the melee loader's uninitialised slots would otherwise read.
        self.uc.mem_write(0x20e0000, bytes(0x10000))
        self.call(0x5BEDC0)
        out = []
        for i in range(INFO_COUNT):
            out.append('info %d %s' % (i, bytes(self.uc.mem_read(INFO + i * INFO_SIZE, INFO_SIZE)).hex()))
        for i in range(AIM_COUNT):
            out.append('aim %d %s' % (i, bytes(self.uc.mem_read(AIM + i * AIM_SIZE, AIM_SIZE)).hex()))
        for i in range(MODEL_COUNT):
            value, = self.read(MODEL_BASE + i * MODEL_STRIDE + 0x24, '<i')
            if value != -1:
                out.append('model %d %d' % (i, value))
        for i in range(COMBO_COUNT):
            out.append('combo %d %s' % (i, bytes(self.uc.mem_read(COMBO + i * COMBO_SIZE, COMBO_SIZE)).hex()))
        for i in range(LEVEL_COUNT):
            out.append('level %d %s' % (i, bytes(self.uc.mem_read(LEVEL + i * LEVEL_SIZE, LEVEL_SIZE)).hex()))
        return out


GROUPS = ['python', 'pythonbad', 'colt45', 'colt_cop', 'colt45pro', 'sawnoff', 'silenced', 'shotgun', 'buddy',
          'uzi', 'rifle', 'riflebad', 'sniper', 'grenade', 'flame', 'rocket', 'spraycan', 'null', 'nullx',
          'melee_1', 'melee_2', 'knife', 'unknowngroup', 'default', 'Colt45']
WEAPONS = ['PISTOL', 'TEC9', 'MICRO_UZI', 'M4', 'AK47', 'SHOTGUN', 'KNIFE', 'UNARMED', 'pistol', 'BOGUS',
           'DETONATOR', 'CAMERA', 'GRENADE']


def mutate_line(rng, line):
    tokens = line.split()
    if not tokens:
        return line
    choice = rng.randrange(9)
    if choice == 0 and len(tokens) > 2:
        del tokens[rng.randrange(1, len(tokens))]
    elif choice == 1:
        tokens = tokens[:rng.randrange(1, len(tokens) + 1)]
    elif choice == 2 and len(tokens) > 3:
        i, j = rng.randrange(1, len(tokens)), rng.randrange(1, len(tokens))
        tokens[i], tokens[j] = tokens[j], tokens[i]
    elif choice == 3:
        i = rng.randrange(len(tokens))
        tokens[i] = rng.choice(GROUPS)
    elif choice == 4 and len(tokens) > 1:
        tokens[1] = rng.choice(WEAPONS)
    elif choice == 5 and len(tokens) > 14 and tokens[0] == '$':
        tokens[14] = rng.choice(['0', '1', '2', '3', '4', '-1', '7'])
    elif choice == 6:
        i = rng.randrange(len(tokens))
        tokens[i] = rng.choice(['1.5', '-2', '0x1f', '7e2', '.5', '3.', 'H', 'L', 'HL', 'GL', 'B', 'N', '0',
                                '65537', str(rng.randrange(-5, 400)), '%.3f' % rng.uniform(-10, 100)])
    elif choice == 7 and len(tokens) > 2:
        i = rng.randrange(1, len(tokens))
        tokens[i] = tokens[i] + rng.choice(['x', '.5', ',3', 'e', '9'])
    else:
        tokens.insert(rng.randrange(1, len(tokens) + 1), rng.choice(['0', '1.0', 'x', '12']))
    return rng.choice([' ', '\t', '  ']).join(tokens)


def mutate(rng, data):
    lines = data.decode('latin-1').split('\n')
    for _ in range(rng.randrange(1, 12)):
        k = rng.randrange(len(lines))
        op = rng.randrange(10)
        if op < 6:
            lines[k] = mutate_line(rng, lines[k])
        elif op == 6:
            lines.insert(k, lines[rng.randrange(len(lines))])
        elif op == 7:
            del lines[k]
        elif op == 8:
            lines.insert(k, rng.choice(['', '#x', '   ', 'END', 'ENDWEAPONDATAX', 'END_COMBO', 'START_COMBO X',
                                        '% rifle 1 2 3 4 5 6 7 8', '\xa3 KNIFE MELEE 1 2 335 -1 1 KNIFE 1 1 null']))
        else:
            k2 = rng.randrange(len(lines))
            lines[k], lines[k2] = lines[k2], lines[k]
    return '\n'.join(lines).encode('latin-1')


def aim_rows_in_table(oracle, data):
    """A '%' row whose group is not one of the stock groups python..spraycan makes the exe write
    the offsets outside ms_WeaponAimOffsets (into CWeaponInfo rows); the port refuses such rows."""
    names = [oracle.cstring(0x8AA5A8 + 0x30 * i) for i in range(STOCK_GROUPS)]
    for line in data.decode('latin-1').splitlines():
        line = ''.join(' ' if c == ',' or ord(c) < 32 else c for c in line).lstrip(' ')
        if line.startswith('#') or not line.startswith('%'):
            continue
        tokens = line.split()
        if len(tokens) < 2 or tokens[1] not in names or not 11 <= names.index(tokens[1]) <= 31:
            return False
    return True


def combo_count(data):
    """START_COMBO lines (an upper bound of the combos LoadMeleeData opens): a 14th combo is
    written past m_aComboData into m_aHitOffset; the port refuses it."""
    count = 0
    for line in data.decode('latin-1').splitlines():
        line = ''.join(' ' if c == ',' or ord(c) < 32 else c for c in line).lstrip(' ')
        count += line.startswith('START_COMBO')
    return count


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('weapon', type=Path)
    parser.add_argument('melee', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--cases', type=int, default=300)
    parser.add_argument('--upstream', type=Path)
    args = parser.parse_args()
    oracle = LoaderOracle(args.exe)
    weapon, melee = args.weapon.read_bytes(), args.melee.read_bytes()
    rng = random.Random(0x5BE670)
    args.output.mkdir(parents=True, exist_ok=True)
    index = []
    for case in range(args.cases):
        # A mutation the executable cannot load (a model id past ms_modelInfoPtrs makes it write
        # through an unmapped pointer) is drawn again.
        while True:
            w = weapon if case == 0 else mutate(rng, weapon)
            m = melee if case == 0 else mutate(rng, melee)
            if case and (not aim_rows_in_table(oracle, w) or combo_count(m) > COMBO_COUNT):
                continue
            try:
                expected = oracle.run(w, m)
                break
            except RuntimeError:
                if case == 0:
                    raise
        (args.output / f'case{case}.weapon.dat').write_bytes(w)
        (args.output / f'case{case}.melee.dat').write_bytes(m)
        (args.output / f'case{case}.expected').write_text('\n'.join(expected) + '\n', encoding='ascii')
        index.append(f'case{case}')
    fixture = args.output / 'cases.txt'
    fixture.write_text('\n'.join(index) + '\n', encoding='ascii')
    identity(args.exe, [args.weapon, args.melee], fixture, {}, None)


if __name__ == '__main__':
    main()
