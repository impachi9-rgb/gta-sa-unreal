"""CPlaceable 1.0 US: original list/CRT/matrix callees; allocator and RW destruction hooks only."""
import argparse
from pathlib import Path
import random

from surfaces_handling_oracle import Oracle, bits
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

ADDRESSES = (0x54F3A0, 0x54EFD0, 0x54F010, 0x54F3B0, 0x54F4C0,
             0x54F560, 0x411990, 0x420B30, 0x420B80, 0x4241C0,
             0x54F200, 0x54F2B0, 0x54F610)
LIST, BLOCK, ENTITIES, SOURCE, INPUT, ATTACHED = 0xB74288, 0x5100000, 0x5000000, 0x5010000, 0x5011000, 0x5200000


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    o = Oracle(args.exe)
    o.uc.mem_map(0, 0x1000)  # Original CRT array iterators use FS:[0].
    o.uc.mem_map(ENTITIES, 0x20000)
    o.uc.mem_map(BLOCK, 0x20000)
    o.uc.mem_map(ATTACHED, 0x10000)
    capacity, events, calls = 0, [], 0
    rng = random.Random(223)
    roll_probes = ((1e-30, 1e-30, 1e-30), (1e30, 1e30, 1e30),
                   (1e30, 1e-30, 1e30), (1e-30, 1e30, -1e30),
                   (0.0, -0.0, 0.0), (-0.0, 0.0, -0.0),
                   (1e-38, 0.0, 1e-38), (3e38, 1.0, 3e38),
                   (3e38, 3e38, 3e38), (2**-149, 2**-149, 2**-149))

    def pointer(handle):
        return LIST + handle * 84 if handle < 6 else BLOCK + 4 + (handle - 6) * 84

    def handle(address):
        if not address:
            return -1
        if LIST <= address < LIST + 504 and (address - LIST) % 84 == 0:
            return (address - LIST) // 84
        assert BLOCK + 4 <= address < BLOCK + 4 + capacity * 84 and (address - BLOCK - 4) % 84 == 0
        return 6 + (address - BLOCK - 4) // 84

    def entity(address):
        if not address:
            return -1
        assert ENTITIES <= address < ENTITIES + 8 * 24 and (address - ENTITIES) % 24 == 0
        return (address - ENTITIES) // 24

    def resource(address):
        if not address:
            return 0
        assert ATTACHED <= address < ATTACHED + capacity * 64 and (address - ATTACHED) % 64 == 0
        return 1 + (address - ATTACHED) // 64

    def snapshot():
        row = [int(o.read(LIST + 504, '<I')[0] != 0)]
        for index in range(6):
            row.extend(handle(p) for p in o.read(pointer(index) + 76, '<II'))
        for index in range(8):
            row.extend(o.read(ENTITIES + index * 24 + 4, '<4I'))
            row.append(handle(o.read(ENTITIES + index * 24 + 20, '<I')[0]))
        for index in range(capacity):
            address = pointer(index + 6)
            row.extend(o.read(address, '<16I'))
            attachment, owner, placeable, previous, following = o.read(address + 64, '<5I')
            row.extend((resource(attachment), owner, entity(placeable), handle(previous), handle(following)))
            row.extend(o.read(ATTACHED + index * 64, '<16I'))
        return row

    def service(uc, address, _size, _user):
        stack = uc.reg_read(UC_X86_REG_ESP)
        ret, argument = o.read(stack, '<II')
        if address == 0x82119A:
            assert argument == capacity * 84 + 4
            events.extend((0, capacity))
            uc.reg_write(UC_X86_REG_EAX, BLOCK)
        elif address == 0x8214BD:
            assert argument == BLOCK
            events.extend((3, 1))
        else:
            events.extend((5, resource(argument)))
        uc.reg_write(UC_X86_REG_ESP, stack + 4)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def observe(uc, address, _size, _user):
        if address == 0x59AD70:
            resource_pointer = o.read(uc.reg_read(UC_X86_REG_ESP) + 4, '<I')[0]
            matrix = uc.reg_read(UC_X86_REG_ECX)
            events.extend((4, resource(resource_pointer), *o.read(matrix, '<16I')))
        else:
            events.extend((1 if address == 0x54F0C0 else 2, handle(uc.reg_read(UC_X86_REG_ECX))))

    for address in (0x82119A, 0x8214BD, 0x7F2A20):
        o.uc.hook_add(UC_HOOK_CODE, service, begin=address, end=address)
    for address in (0x54F0C0, 0x59ACD0, 0x59AD70):
        o.uc.hook_add(UC_HOOK_CODE, observe, begin=address, end=address)

    def payload(index):
        values = [bits(rng.uniform(-10, 10)) for _ in range(16)]
        for offset in (3, 7, 11, 15):
            values[offset] = rng.getrandbits(32)
        values[10] = bits((1.0, -1.0, 0.0, 0.75, 2.0)[index % 5])
        return values

    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open('w', encoding='ascii') as output:
        for history in range(49):
            capacity = 900 if history == 0 else 1 + history % 4
            o.uc.mem_write(LIST, bytes(508))
            o.uc.mem_write(BLOCK, bytes(capacity * 84 + 4))
            o.uc.mem_write(ENTITIES, bytes(8 * 24))
            if history:
                o.call(0x54F0D0, capacity, this=LIST)
            for index in range(8):
                heading = (0.0, -0.0, 3.141592653589793, -3.141592653589793,
                           1e-38, -1e-38)[history % 6] if index % 3 == 0 else rng.uniform(-3.14, 3.14)
                o.write(ENTITIES + index * 24 + 4, '<4I',
                        *(bits(rng.uniform(-100, 100)) for _ in range(3)), bits(heading))
            for index in range(capacity):
                o.write(pointer(index + 6), '<16I', *payload(index))
                if history:
                    o.write(pointer(index + 6) + 64, '<II', ATTACHED + index * 64 if index % 2 == 0 else 0,
                            (0, 2, 0xFFFFFFFF)[index % 3])
                o.write(ATTACHED + index * 64, '<16I', *payload(index + 1))
            if 1 <= history <= len(roll_probes) * 2:
                o.call(0x54F560, this=ENTITIES)
                o.write(pointer(6), '<3I', *(bits(value) for value in roll_probes[(history - 1) // 2]))
                o.write(pointer(6) + 40, '<I', bits(-1.0 if history % 2 else 1.0))
            row = [capacity, *snapshot()]
            steps = 18 if history == 0 else 128
            row.append(steps + 2)
            for step in range(steps + 2):
                operation = step % 13
                if history == 0 and step == 0:
                    operation = 0
                elif step >= steps:
                    operation = 1
                elif operation in (0, 1):
                    operation = 5
                present = [index for index in range(8) if o.read(ENTITIES + index * 24 + 20, '<I')[0]]
                who = rng.randrange(8)
                if 1 <= history <= len(roll_probes) * 2 and step == 0:
                    operation, who = 7, 0
                if operation in (2, 3) and not present:
                    operation = 5
                if operation in (2, 3):
                    who = rng.choice(present)
                free = o.read(LIST + 336 + 80, '<I')[0] != pointer(5)
                dynamic = o.read(LIST + 84 + 76, '<I')[0] != pointer(0)
                if (operation in (4, 5, 6, 12) and not free and not dynamic
                        and not o.read(ENTITIES + who * 24 + 20, '<I')[0]):
                    operation, who = 2, rng.choice(present)
                parameters = [bits(rng.uniform(-100, 100)) for _ in range(6)]
                if operation in (10, 11) and step % 3 == 0:
                    matrix = o.read(ENTITIES + who * 24 + 20, '<I')[0]
                    pos = matrix + 48 if matrix else ENTITIES + who * 24 + 4
                    parameters[:3] = o.read(pos, '<3I')
                    if operation == 10:
                        parameters[2:4] = parameters[:2]
                    else:
                        parameters[3:] = parameters[:3]
                if operation in (8, 9) and step % 4 == 0:
                    parameters[:3] = [0x80000000, 0x7FC12345, 0xFFC12345]
                if operation in (10, 11) and step % 4 == 1:
                    parameters[0] = 0x7FC12345  # Unordered bound, not only an unordered position.
                source_words = payload(step)
                o.write(SOURCE, '<16I', *source_words)
                alias = -1
                if operation == 12 and present and step % 2:
                    alias = handle(o.read(ENTITIES + rng.choice(present) * 24 + 20, '<I')[0])
                if operation == 9 and step % 2:
                    alias = -2  # Vector source aliases the destination's current position.
                o.write(INPUT, '<3I', *parameters[:3])
                events.clear()
                this = ENTITIES + who * 24
                if operation in (0, 1):
                    result = o.call(ADDRESSES[operation])
                elif operation == 7:
                    result = o.floating(ADDRESSES[operation], this=this)
                elif operation == 8:
                    result = o.call(ADDRESSES[operation], *parameters[:3], this=this)
                elif operation == 9:
                    matrix = o.read(this + 20, '<I')[0]
                    vector = matrix + 48 if matrix else this + 4
                    result = o.call(ADDRESSES[operation], vector if alias == -2 else INPUT, this=this)
                elif operation in (10, 11):
                    result = o.call(ADDRESSES[operation], *parameters[:4 if operation == 10 else 6], this=this) & 0xFF
                elif operation == 12:
                    result = o.call(ADDRESSES[operation], SOURCE if alias < 0 else pointer(alias), this=this)
                else:
                    result = o.call(ADDRESSES[operation], this=this)
                if operation == 6:
                    result = handle(result)
                elif operation not in (7, 10, 11):
                    result = 0
                row.extend((operation, who, alias, *parameters, *source_words, result, *snapshot(), len(events), *events))
                calls += 1
            output.write(' '.join(map(str, row)) + '\n')
    print(f'placeable oracle: 13 functions, 49 histories, {calls} operations; '
          'native matrix/list/CRT callees, x87 PC=24, allocator/RW destruction services')


if __name__ == '__main__':
    main()
