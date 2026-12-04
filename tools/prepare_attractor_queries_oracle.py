"""Synthetic CPedAttractor placement, queue and task-flush comparisons using the shared runner."""
import argparse
from pathlib import Path
import random
from surfaces_handling_oracle import Oracle, bits, f32
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

ATTR, ATTRACTED, ARRIVED, PAIRS, TASKS, VTABLE = 0x5000000, 0x5001000, 0x5002000, 0x5003000, 0x5004000, 0x5005000
OUTPUT, DESTROY = 0x5006000, 0x3000200


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    args = parser.parse_args()
    o = Oracle(args.exe)
    o.uc.mem_map(ATTR, 0x10000)
    o.write(VTABLE, '<I', DESTROY)
    for i in range(8):
        o.write(TASKS+16*i, '<I', VTABLE)
    seed = 0
    mutate = False
    events, rows = [], []

    def pair_state(index):
        ped, task, slot, match = o.read(PAIRS+20*index, '<4I')
        return [ped, 0 if not task else (task-TASKS)//16+1, slot, match,
                o.read(PAIRS+20*index+16, '<B')[0]]

    def service(uc, address, size, user):
        nonlocal seed
        sp = uc.reg_read(UC_X86_REG_ESP)
        ret, = o.read(sp, '<I')
        pop, result = 0, 0
        if address == 0x821B1E:
            seed = (seed*214013+2531011)&0xFFFFFFFF
            result = (seed>>16)&0x7FFF
        else:
            task = (uc.reg_read(UC_X86_REG_ECX)-TASKS)//16+1
            assert o.read(sp+4, '<I')[0] == 1
            # The current pair is identifiable even after ped is cleared.
            index = next(i for i in range(pair_count) if pair_state(i)[1] == task)
            events.extend([index, task, *pair_state(index)])
            if mutate:
                match = o.read(PAIRS+20*index+12, '<I')[0]
                used = o.read(PAIRS+20*index+16, '<B')[0]
                o.write(PAIRS+20*index, '<4IB', 7, 0, 321, match^0x1234, int(not used))
            pop = 4
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp+4+pop)
        uc.reg_write(UC_X86_REG_EIP, ret)

    for address in [0x821B1E, DESTROY]:
        o.uc.hook_add(UC_HOOK_CODE, service, begin=address, end=address)
    rng = random.Random(238)
    for case in range(512):
        seed = rng.getrandbits(32)
        slot = [0, 1, -1, 16777217, 2147483647, -2147483648, 2, 4][case%8]
        has_effect, alias, mutate = case%5 != 0, case%3, case%2 == 0
        values = [f32(rng.uniform(-10, 10)) for _ in range(9)]
        if case < 64:
            values[3:9] = [1.0, 0.0, 0.0, 0.0, 1.0, 0.0]
        spacing, queue_time, shuffle_time, delta_pos, delta_heading = [f32(rng.uniform(-4, 4)) for _ in range(5)]
        attracted = [rng.randrange(7) for _ in range(case%7)]
        arrived = [rng.randrange(7) for _ in range((case//7)%7)]
        ped = rng.randrange(8)
        pairs = [[rng.randrange(7), i+1 if i%3 else 0, rng.getrandbits(32), rng.getrandbits(32), rng.randrange(2)]
                 for i in range(case%7)]
        pair_count = len(pairs)
        inputs = [seed, slot&0xFFFFFFFF, int(has_effect), alias, int(mutate), *[bits(v) for v in values],
                  *[bits(v) for v in [spacing, queue_time, shuffle_time, delta_pos, delta_heading]],
                  len(attracted), *attracted, len(arrived), *arrived, ped, pair_count,
                  *[v for pair in pairs for v in pair]]
        o.write(ATTR+4, '<I', int(has_effect))
        o.write(ATTR+0x40, '<3f', spacing, queue_time, shuffle_time)
        o.write(ATTR+0x54, '<2f', delta_pos, delta_heading)
        o.write(ATTR+0x5C, '<9f', *values)
        for offset, base, array in [(0x10, ATTRACTED, attracted), (0x20, ARRIVED, arrived)]:
            if array:
                o.write(base, '<'+'I'*len(array), *array)
            o.write(ATTR+offset, '<II', base if array else 0, base+4*len(array) if array else 0)
        for i, pair in enumerate(pairs):
            o.write(PAIRS+20*i, '<4IB', pair[0], TASKS+16*(pair[1]-1) if pair[1] else 0,
                    pair[2], pair[3], pair[4])
        o.write(ATTR+0x30, '<II', PAIRS if pairs else 0, PAIRS+20*len(pairs) if pairs else 0)
        events.clear()
        output = []
        for arrived_flag in [0, 1]:
            o.call(0x5E95E0, slot&0xFFFFFFFF, arrived_flag, OUTPUT, this=ATTR)
            output.extend(o.read(OUTPUT, '<I'))
        output.extend([o.floating(0x5E9600, this=ATTR), o.floating(0x5E9640, this=ATTR)])
        o.write(OUTPUT, '<3f', 11, 12, 13)
        position = [OUTPUT, ATTR+0x5C, ATTR+0x68][alias]
        o.call(0x5EA110, slot&0xFFFFFFFF, position, this=ATTR)
        output.extend(o.read(position, '<3I'))
        o.write(OUTPUT+16, '<f', 17)
        o.call(0x5EA1C0, slot&0xFFFFFFFF, OUTPUT+16, this=ATTR)
        output.extend([o.read(OUTPUT+16, '<I')[0], seed])
        output.extend([o.call(0x5EB4C0, ped, this=ATTR)&255,
                       (o.call(0x5EB530, ped, this=ATTR)&255) if arrived else 0,
                       o.call(0x5EB550, ped, this=ATTR), o.call(0x5EB590, this=ATTR)])
        o.call(0x5EAF60, this=ATTR)
        for i in range(pair_count):
            output.extend(pair_state(i))
        output.extend([len(events), *events])
        rows.append(' '.join('%x' % v for v in inputs)+' | '+' '.join('%x' % v for v in output))
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    args.fixture.write_text('\n'.join(rows)+'\n', encoding='ascii')
    print('attractor queries: 512 generated state/callback scenarios')


if __name__ == '__main__':
    main()
