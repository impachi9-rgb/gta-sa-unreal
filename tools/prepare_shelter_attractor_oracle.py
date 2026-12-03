"""Execute shelter heading, displacement, position and departure functions."""
import argparse
from pathlib import Path
import random
from surfaces_handling_oracle import Oracle, bits
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    o = Oracle(args.exe)
    o.uc.mem_map(0, 0x1000)
    base = 0x5000000
    o.uc.mem_map(base, 0x20000)
    shelter, vtable, points, attracted, arrived, pairs, out, tasks = (base + n * 0x1000 for n in range(8))
    state = draws = allocation = case_id = 0
    events = []
    rng = random.Random(249)
    generated_draws = []

    def task_id(pointer):
        return 0 if pointer == 0 else (pointer - tasks) // 0x100

    def hook(uc, address, _size, _user):
        nonlocal state, draws, allocation
        stack = uc.reg_read(UC_X86_REG_ESP)
        ret = o.read(stack, "<I")[0]
        pop = 0
        if address == 0x821B1E:
            state = (state * 214013 + 2531011) & 0xFFFFFFFF
            draws += 1
            uc.reg_write(UC_X86_REG_EAX, (state >> 16) & 32767)
        elif address == 0x61A5A0:
            assert o.read(stack + 4, "<I")[0] == 0x2C
            allocation += 1
            pointer = 0 if (case_id + allocation) % 4 == 0 else tasks + allocation * 0x100
            events.extend((0, task_id(pointer), state))
            uc.reg_write(UC_X86_REG_EAX, pointer)
        elif address == 0x66B640:
            owner, position, heading, time, slot, move = o.read(stack + 4, "<6I")
            pointer = uc.reg_read(UC_X86_REG_ECX)
            assert owner == shelter
            events.extend((1, task_id(pointer), *o.read(position, "<III"), heading, time, slot, move, state))
            uc.reg_write(UC_X86_REG_EAX, pointer)
            pop = 24
        else:
            assert uc.reg_read(UC_X86_REG_ECX) == shelter
            ped, pointer = o.read(stack + 4, "<II")
            events.extend((2, ped, task_id(pointer), state))
            pop = 8
        uc.reg_write(UC_X86_REG_ESP, stack + 4 + pop)
        uc.reg_write(UC_X86_REG_EIP, ret)

    for address in (0x821B1E, 0x61A5A0, 0x66B640, 0x5EECA0):
        o.uc.hook_add(UC_HOOK_CODE, hook, begin=address, end=address)

    def write_pool(values):
        o.write(0xC0986C, "<IIII", 0, points, points + len(values) * 12, points + 60)
        for index, value in enumerate(values):
            o.write(points + index * 12, "<III", *value)

    def read_pool():
        first, end = o.read(0xC09870, "<II")
        assert first == points and 0 <= end - first <= 60
        count = (end - first) // 12
        return [count, *o.read(first, "<" + "I" * (count * 3))]

    def vec(scale=2):
        return [bits(rng.uniform(-scale, scale)) for _ in range(3)]

    def list_header(offset, pointer, count, stride):
        o.write(shelter + offset, "<IIII", 0, pointer, pointer + count * stride, pointer + 8 * stride)

    with args.output.open("w", encoding="ascii") as output:
        for mode, count in enumerate((32768, 512, 512, 512)):
            for case_id in range(count):
                seed = ((case_id << 16) - 2531011) * pow(214013, -1, 2 ** 32) & 0xFFFFFFFF if mode == 0 else rng.getrandbits(32)
                state, draws, allocation = seed, 0, 0
                events.clear()
                initial = [] if case_id % 2 == 0 else [vec() for _ in range(5)]
                write_pool(initial)
                row = [mode, seed, len(initial), *(v for point in initial for v in point)]
                if mode == 0:
                    o.call(0x5E9690, case_id % 5, out, this=shelter)
                    row.extend(o.read(out, "<I"))
                elif mode == 1:
                    slot = case_id % 5
                    row.append(slot)
                    address = o.call(0x5EF420, slot)
                    assert address == points + slot * 12
                    row.extend(o.read(address, "<III"))
                    prior = draws
                    assert o.call(0x5EF420, slot) == address and draws == prior
                    if not initial:
                        generated_draws.append(draws)
                elif mode == 2:
                    has_effect = case_id % 3 != 0
                    position, old_output = vec(100), [rng.getrandbits(32) for _ in range(3)]
                    slot = case_id % 5
                    row.extend((int(has_effect), *position, *old_output, slot))
                    o.write(shelter + 4, "<I", int(has_effect))
                    o.write(shelter + 0x5C, "<III", *position)
                    o.write(out, "<III", *old_output)
                    o.call(0x5EFC40, slot, out, this=shelter)
                    row.extend(o.read(out, "<III"))
                else:
                    attracted_ids = [rng.randrange(1, 7) for _ in range(case_id // 6 % 6)]
                    arrived_ids = [rng.randrange(1, 7) for _ in range(case_id % 6)]
                    leaving = arrived_ids[case_id % len(arrived_ids)] if arrived_ids and case_id % 3 else 99
                    pair_values = [[rng.randrange(1, 7), rng.getrandbits(32), rng.getrandbits(32),
                                    rng.getrandbits(32), rng.getrandbits(32)] for _ in range(case_id % 8)]
                    position, time = vec(100), bits(rng.uniform(0, 10000))
                    row.extend((*position, time, leaving, len(attracted_ids), *attracted_ids,
                                len(arrived_ids), *arrived_ids, len(pair_values), *(v for pair in pair_values for v in pair)))
                    o.write(shelter, "<II", vtable, 1)
                    o.write(vtable + 12, "<II", 0x5EFC40, 0x5E9690)
                    o.write(shelter + 0x5C, "<III", *position)
                    o.write(shelter + 0x44, "<I", time)
                    for offset, pointer, values, stride in ((12, attracted, attracted_ids, 4), (28, arrived, arrived_ids, 4),
                                                             (44, pairs, pair_values, 20)):
                        list_header(offset, pointer, len(values), stride)
                        for index, value in enumerate(values):
                            o.write(pointer + index * stride, "<I" if stride == 4 else "<5I",
                                    *([value] if stride == 4 else value))
                    result = o.call(0x5EF570, leaving, this=shelter) & 255
                    arrived_end = o.read(shelter + 0x24, "<I")[0]
                    pair_end = o.read(shelter + 0x34, "<I")[0]
                    arrived_count, pair_count = (arrived_end - arrived) // 4, (pair_end - pairs) // 20
                    row.extend((result, arrived_count, *o.read(arrived, "<" + "I" * arrived_count), pair_count,
                                *o.read(pairs, "<" + "I" * (pair_count * 5)), len(events), *events))
                    assert list(o.read(attracted, "<" + "I" * len(attracted_ids))) == attracted_ids
                row.extend((state, draws, *read_pool()))
                output.write(" ".join(map(str, row)) + "\n")
    print("shelter attractor oracle: 4 functions, 34304 cases, all 32768 heading draws; "
          f"generated-pool draws min={min(generated_draws)}, max={max(generated_draws)}")


if __name__ == "__main__":
    main()
