"""Direct CStats queries of hash-pinned 1.0 US, including native FILD and _ftol.

No content required. Only sprintf for GetStatID is substituted; its native format
string and arguments are checked. All arithmetic and localisation code is original.
"""
import argparse
from pathlib import Path
import random
import struct

from surfaces_handling_oracle import Oracle, bits
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP

FLOATS, INTS, MISSIONS, RADIO = 0xB79380, 0xB79000, 0xB78CC8, 0xB78E58
STORED = 0x2050000


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    o = Oracle(args.exe)
    rng = random.Random(192)

    def sprintf(uc, _address, _size, _user):
        stack = uc.reg_read(UC_X86_REG_ESP)
        ret, target, fmt, index = o.read(stack, '<4I')
        format_text = o.cstring(fmt)
        assert format_text in ('stat_f_%d', 'stat_i_%d')
        text = (format_text % index).encode('ascii')
        uc.mem_write(target, text + b'\0')
        uc.reg_write(UC_X86_REG_EAX, len(text))
        uc.reg_write(UC_X86_REG_ESP, stack + 4)
        uc.reg_write(UC_X86_REG_EIP, ret)

    o.uc.hook_add(UC_HOOK_CODE, sprintf, begin=0x821BB5, end=0x821BB5)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    rows = 0
    with args.output.open('w', encoding='ascii') as output:
        def emit(*values):
            nonlocal rows
            output.write(' '.join(map(str, values)) + '\n')
            rows += 1

        for index in range(65536):
            name = o.cstring(o.call(0x558DE0, index))
            emit('id', index, o.call(0x558E30, index) & 255,
                 o.call(0x559630, index) & 255, name)

        edges = [0, 1, 59, 60, 61, 119, 120, 0x7FFFFFFF, 0x80000000,
                 0x80000001, 0xFFFFFFFF, 0xFFFFFFC4]
        for value in edges + [rng.getrandbits(32) for _ in range(2048)]:
            emit('time', value, o.call(0x559540, value), o.call(0x559560, value))

        for german in (0, 1, 2, 255):
            o.write(0xB9B7ED, '<B', german)
            for index in range(256):
                emit('visible', index, german, o.call(0x559590, index) & 255)

        counters = [0, 1, 127, 128, 255, 256, 0xFFFFFFFE, 0xFFFFFFFF,
                    0x7FFFFFFF, 0x80000000]
        for index in range(100):
            for value in counters:
                initial = [rng.getrandbits(32) for _ in range(100)]
                initial[index] = value
                o.write(MISSIONS, '<100I', *initial)
                before = o.call(0x558E70, index) & 255
                o.call(0x558E80, index)
                attempted = o.read(MISSIONS, '<100I')
                after = o.call(0x558E70, index) & 255
                o.call(0x558EA0, index)
                o.call(0x558E80, index)  # Passed sentinel remains terminal.
                passed = o.read(MISSIONS, '<100I')
                emit('mission', index, *initial, before, *attempted, after,
                     *passed, o.call(0x558E70, index) & 255)

        for index in range(14):
            initial = [rng.getrandbits(32) for _ in range(14)]
            o.write(RADIO, '<14I', *initial)
            pointer = o.call(0x558F90)
            assert pointer == RADIO
            value = rng.getrandbits(32)
            o.write(pointer + index * 4, '<I', value)
            emit('radio', index, *initial, value, *o.read(RADIO, '<14I'))

        float_edges = [bits(x) for x in (0., -0., 1., -1., 40., -40., 80., -80.,
                                         1e-30, -1e-30, 1e30, -1e30)]
        float_edges += [0x421FFFFF, 0x42200001, 0xC21FFFFF, 0xC2200001,
                        1, 0x80000001, 0x7F7FFFFF, 0xFF7FFFFF,
                        0x7F800000, 0xFF800000, 0x7FC12345]
        pairs = [(a, b) for a in float_edges for b in float_edges]
        pairs += [(bits(rng.uniform(-1e8, 1e8)), bits(rng.uniform(-1e8, 1e8)))
                  for _ in range(2048)]
        for stored, value in pairs:
            o.write(STORED, '<I', stored)
            changed = o.call(0x5595F0, STORED, value) & 255
            emit('threshold', stored, value, changed, o.read(STORED, '<I')[0])
            o.write(FLOATS, '<II', stored, value)
            emit('progress', stored, value, o.floating(0x5591E0))

        # Native FILD inputs remain exact until arithmetic; cover the float mantissa boundary.
        rating_ids = (177, 133, 135, 159, 158, 124, 153, 152, 151, 137, 126, 128)
        rating_edges = [0, 1, -1, 100, 101, 16777215, 16777216, 16777217,
                        2147483647, -2147483648]
        rating_cases = []
        for lane in range(len(rating_ids)):
            for value in rating_edges:
                stats = [0] * len(rating_ids)
                stats[lane] = value
                rating_cases.append((stats, 0, 0, bits(0.), bits(0.)))
        for made in float_edges:
            for total in float_edges:
                rating_cases.append(([0] * len(rating_ids), 0, 0, made, total))
        for money in (-2147483648, -5001, -5000, -4999, 4999, 5000, 5001, 2147483647):
            rating_cases.append(([0] * len(rating_ids), money, 0, bits(0.), bits(0.)))
        for _ in range(2048):
            stats = [rng.choice(rating_edges) if rng.randrange(3) == 0
                     else rng.randint(-20000000, 20000000) for _ in rating_ids]
            rating_cases.append((stats, rng.randint(-2147483648, 2147483647),
                                 rng.randrange(2), bits(rng.uniform(-1000, 1000)),
                                 rng.choice([bits(0.), bits(100.), bits(-100.), 0x7FC12345])))
        for stats, money, cheated, made, total in rating_cases:
            for stat_id, value in zip(rating_ids, stats):
                o.write(INTS + 4 * (stat_id - 120), '<i', value)
            o.write(FLOATS, '<II', made, total)
            o.write(0xB7CD74, '<B', 0)
            o.write(0xB7CE50, '<i', money)
            o.write(0x96918C, '<B', cheated)
            emit('rating', *(value & 0xFFFFFFFF for value in stats), money & 0xFFFFFFFF, cheated, made, total,
                 o.call(0x559080))
    print(f'stats queries oracle: {rows} rows, 13 functions, x87 0x7F; '
          '65536 IDs, 100 mission slots, native rating FILD/_ftol; sprintf only substituted')


if __name__ == '__main__':
    main()
