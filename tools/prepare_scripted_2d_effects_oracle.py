"""Run the scripted effect pool against synthetic slot data and release services."""
import argparse
from pathlib import Path
import random
from surfaces_handling_oracle import Oracle
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

EFFECTS = 0xC3AB00
PAIRS = 0xC3BB00


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    o = Oracle(args.exe)
    rng = random.Random(257)
    returning = 0
    events = []
    manager = 0x12345678

    def service(uc, address, _size, _user):
        stack = uc.reg_read(UC_X86_REG_ESP)
        ret, = o.read(stack, "<I")
        active, = o.read(0xC3A1A0 + returning, "<B")
        if address == 0x5EE190:
            events.extend((1, active))
            uc.reg_write(UC_X86_REG_EAX, manager)
            cleanup = 4
        else:
            effect, = o.read(stack + 4, "<I")
            assert effect == EFFECTS + returning * 64
            events.extend((2, returning, uc.reg_read(UC_X86_REG_ECX), active))
            cleanup = 8
        uc.reg_write(UC_X86_REG_ESP, stack + cleanup)
        uc.reg_write(UC_X86_REG_EIP, ret)

    for address in (0x5EE190, 0x5EBA30):
        o.uc.hook_add(UC_HOOK_CODE, service, begin=address, end=address)

    def read_slot(index):
        row = [o.read(0xC3A1A0 + index, "<B")[0], o.read(0xC3A120 + index * 2, "<H")[0],
               o.read(0xC3A020 + index * 4, "<i")[0]]
        row.extend(o.read(0xC3A200 + index * 36, "<8iB"))
        base = PAIRS + index * 148
        row.extend(o.read(base, "<i"))
        for pair in range(4):
            row.extend(o.read(base + 4 + pair * 36, "<8iB"))
        row.extend((o.read(0xC39FE0 + index, "<B")[0], o.read(0xC39EE0 + index * 4, "<I")[0]))
        return row

    def read_all():
        return [read_slot(index) for index in range(64)]

    def check_others(before, after, changed):
        for index in range(64):
            if index != changed:
                assert before[index] == after[index], (index, changed)

    rows = []
    for case in range(128):
        for index in range(64):
            # Every possible first-free position, a full pool and an empty pool.
            active = (index < case if case < 64 else case == 64 or rng.randrange(4) != 0)
            if case == 65:
                active = False
            o.write(0xC3A1A0 + index, "<B", rng.randrange(1, 256) if active else 0)
            o.write(0xC3A120 + index * 2, "<H", rng.randrange(65536))
            o.write(0xC3A020 + index * 4, "<I", rng.getrandbits(32))
            o.write(0xC3A200 + index * 36, "<8IB", *(rng.getrandbits(32) for _ in range(8)), rng.randrange(256))
            base = PAIRS + index * 148
            o.write(base, "<I", rng.getrandbits(32))
            for pair in range(4):
                o.write(base + 4 + pair * 36, "<8IB", *(rng.getrandbits(32) for _ in range(8)), rng.randrange(256))
            o.write(0xC39FE0 + index, "<B", rng.randrange(256))
            o.write(0xC39EE0 + index * 4, "<I", rng.getrandbits(32))
        payload = rng.randbytes(64 * 64)
        o.uc.mem_write(EFFECTS, payload)
        initial = read_all()
        row = [value for slot in initial for value in slot]

        def allocate(radius):
            before = read_all()
            result = o.call(0x6FA7C0, radius)
            result = -1 if result == 0xFFFFFFFF else result
            after = read_all()
            check_others(before, after, result)
            row.extend((radius, result))
            if result != -1:
                row.extend(after[result])

        def release(index):
            nonlocal returning
            returning = index
            before = read_all()
            events.clear()
            o.call(0x6F9E80, index)
            after = read_all()
            check_others(before, after, index)
            row.extend((index, *after[index], *events))
            assert len(events) == 6

        patterns = (0, 0x80000000, 1, 0x7F7FFFFF, 0x7F800000, 0xFF800000,
                    0x7FC12345, 0x7F812345, 0xBF800000, 0x40490FDB)
        allocate(patterns[case % len(patterns)])
        # Index resolution ignores activation and requires exact element pointers.
        for index in range(69):
            pointer = (EFFECTS + index * 64 if index < 64 else
                       (0, EFFECTS - 64, EFFECTS + 64 * 64, EFFECTS + 1, EFFECTS + 4095)[index - 64])
            resolved = index if index < 64 else (64 if index == 66 else -1)
            found = o.call(0x6F9F60, pointer)
            found = -1 if found == 0xFFFFFFFF else found
            pair_index = (o.call(0x6FA840, pointer) - PAIRS) // 148
            row.extend((resolved, found, pair_index))
        release(case % 64)
        allocate(patterns[(case + 3) % len(patterns)])
        allocate(rng.getrandbits(32))
        release(case % 64)
        o.call(0x6FA6F0)
        row.extend(value for slot in read_all() for value in slot)
        allocate(patterns[(case + 7) % len(patterns)])
        assert bytes(o.uc.mem_read(EFFECTS, 4096)) == payload
        rows.append(" ".join(map(str, row)))
    args.output.write_text("\n".join(rows) + "\n", encoding="ascii")
    print("scripted 2D effects oracle: 128 scenarios, 512 allocations, 256 releases, 17664 lookups")


if __name__ == "__main__":
    main()
