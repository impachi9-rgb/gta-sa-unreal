"""CPedType's original instructions on synthetic PED.DAT input; no game data files.

Primary source: gtasa-pc-matching 56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
src/Game/Peds/PedType.cpp. Only file/CRT services are substituted; CFileLoader's
line normalization, name lookup, relationships and initialization run unmodified.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random

from zones_pedstats_oracle import ZonesPedOracle
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP


class PedTypeOracle(ZonesPedOracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.uc.hook_add(UC_HOOK_CODE, self.service, begin=0x5389b0, end=0x5389b0)

    def service(self, uc, address, size, user):
        if address == 0x536f80:
            # Keep the actual CFileLoader::LoadLine, including embedded NUL handling.
            return
        if address != 0x5389b0:
            return super().service(uc, address, size, user)
        sp = uc.reg_read(UC_X86_REG_ESP)
        ret, _, buffer, capacity = self.read(sp, '<4I')
        line = next(self.lines, None)
        if line is not None:
            if len(line) >= capacity:
                raise ValueError('ReadLine chunk exceeds fgets capacity')
            uc.mem_write(buffer, line.encode('ascii')+b'\0')
        uc.reg_write(UC_X86_REG_EAX, int(line is not None))
        uc.reg_write(UC_X86_REG_ESP, sp+4)
        uc.reg_write(UC_X86_REG_EIP, ret)


def load(o, address, text):
    # Windows text-mode fgets: CRLF translation, DOS EOF, 511-byte chunks.
    # CFileLoader's service then replaces commas/control bytes and trims spaces.
    text = text.replace('\r\n', '\n').split('\x1a', 1)[0]
    chunks = []
    lines = text.split('\n')
    for index, line in enumerate(lines):
        line += '\n' if index < len(lines)-1 else ''
        chunks.extend(line[i:i+511] for i in range(0, len(line), 511))
    o.lines = iter(chunks)
    o.call(address)


def prepare(args):
    o = PedTypeOracle(args.exe)
    rng = random.Random(0x208608)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    count = 0
    with args.fixture.open('w', encoding='ascii', newline='\n') as output:
        def emit(*values):
            nonlocal count
            output.write(' '.join(map(str, values))+'\n')
            count += 1

        def snapshot():
            base, = o.read(0xc0bbe8, '<I')
            emit('A', *o.read(base, '<160I'))
            for ped in range(32):
                # Row getter must return the actual row, not a copy or an index.
                pointer = o.call(0x6089b0, ped)
                if pointer != base+20*ped:
                    raise ValueError('Unexpected row pointer')
                for kind in range(5):
                    actual = o.call(0x6089d0, kind, ped)
                    if actual != o.read(pointer+kind*4, '<I')[0]:
                        raise ValueError('Unexpected mask getter')

        def text_case(text, initialise=False):
            emit('I' if initialise else 'L', text.encode('ascii').hex() or '-')
            load(o, 0x608e40 if initialise else 0x608b30, text)
            snapshot()

        text_case('', True)
        names = [o.cstring(o.read(0x8d23b8+4*i, '<I')[0]) for i in range(32)]
        for name in ['', *names, *(n.lower() for n in names), *(n+'_X' for n in names),
                     'PLAYER_NETWORK\0ignored', 'MISSION8\0COP', 'UNKNOWN']:
            o.uc.mem_write(0x3030000, name.encode('ascii')+b'\0')
            emit('F', name.encode('ascii').hex() or '-', o.call(0x608790, 0x3030000))
        for value in [-2147483648, -1025, *range(-65, 66), 2147483647]:
            emit('G', value, o.call(0x608830, value & 0xffffffff))

        # Every type, category and bit, including any-overlap early return, zero masks,
        # duplicates and cleanup of all other categories. Compare all 32 rows each time.
        for case in range(2048):
            ped, kind = (case//4) % 32, (case//128) % 5
            mask = [0, 1 << ((case//4) % 32), 0xffffffff, rng.getrandbits(32)][(case//4) % 4]
            operation = 'STCX'[case % 4]
            address = {'S': 0x608960, 'T': 0x608e20, 'C': 0x608a20, 'X': 0x6089f0}[operation]
            if operation == 'S':
                base, = o.read(0xc0bbe8, '<I')
                o.call(address, kind, mask, this=base+20*ped)
            elif operation == 'C':
                o.call(address, kind, ped)
            else:
                o.call(address, kind, ped, mask)
            emit(operation, ped, kind, mask)
            snapshot()
        # Explicit partial overlap: the missing bit must NOT be added.
        for kind in range(5):
            text_case('CIVMALE\nRespect COP\nLike COP\nDislike COP\nHate COP\n')
            base, = o.read(0xc0bbe8, '<I')
            o.call(0x608960, kind, 1 << 6, this=base+20*4)
            emit('S', 4, kind, 1 << 6)
            snapshot()
            o.call(0x608e20, kind, 4, 1 << 31)
            emit('T', 4, kind, 1 << 31)
            snapshot()
            mask = (1 << 6) | (1 << 31) | (1 << 5)
            o.call(0x608e20, kind, 4, mask)
            emit('T', 4, kind, mask)
            snapshot()
        # Clear an actually populated row, independently of the random operation sequence.
        for operation, address in [('C', 0x608a20), ('X', 0x6089f0)]:
            for ped in range(32):
                for kind in range(5):
                    base, = o.read(0xc0bbe8, '<I')
                    o.call(0x608960, kind, 0x80000055, this=base+20*ped)
                    emit('S', ped, kind, 0x80000055)
                    o.call(address, kind, ped, *([0x15] if operation == 'X' else []))
                    emit(operation, ped, kind, 0x15)
                    snapshot()
        categories = ['Respect', 'Like', 'Dislike', 'Hate']
        for case in range(256):
            ped = names[case % 32]
            category = categories[(case//32) % 4]
            targets = [names[rng.randrange(32)] for _ in range(6)]
            separator = [' ', ',', '\t', ', \t'][case % 4]
            text = ('  # synthetic relationships\r\n\n'+ped+'\r\n'+category+separator+
                    separator.join([*targets, targets[0], 'UNKNOWN', 'cop'])+'\r\n')
            if case % 7 == 0:
                text += category+'\n'  # empty category clears, no implicit Ignore category
            text_case(text, case % 11 == 0)
        text_case('COP\nHate MISSION8\nLike PLAYER1\x1a\nHate CIVMALE\n')
        text_case('COP\nRespect GANG1\0 GANG2\n')
        # fgets boundary: a long comment breaks into two safe comment chunks.
        text_case('#'+'x'*510+'#'+'y'*30+'\nCOP\nHate PLAYER1')
        text_case('', True)  # initialization clears dirty rows, unlike a reload

    manifest = {
        'exe_sha256': hashlib.sha256(args.exe.read_bytes()).hexdigest(),
        'fixture_sha256': hashlib.sha256(args.fixture.read_bytes()).hexdigest(),
        'records': count,
        'primary_source': 'Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8:src/Game/Peds/PedType.cpp',
        'method': 'Original CPedType instructions, x87 PC=24; synthetic file and CRT services',
    }
    args.fixture.with_suffix('.identity.json').write_text(json.dumps(manifest, indent=2)+'\n')
    print(f'{count} CPedType fixture records; all 32 rows and 160 getters checked per state')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    prepare(parser.parse_args())
