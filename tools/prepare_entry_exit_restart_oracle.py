"""Run ShutdownForRestart (0x440C40), including its burglary and visible-area callees."""
import argparse
from pathlib import Path
import random

from surfaces_handling_oracle import Oracle
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EIP, UC_X86_REG_ESP


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    oracle = Oracle(args.exe)
    pool, entries, slots, objects = 0x5000000, 0x5001000, 0x5008000, 0x5009000
    oracle.uc.mem_map(pool, 0x10000)
    removed = []

    def remove(uc, _address, _size, _user):
        stack = uc.reg_read(UC_X86_REG_ESP)
        ret, pointer = oracle.read(stack, "<II")
        if pointer < entries or (pointer - entries) % 0x3C:
            raise RuntimeError("invalid entry passed to spatial removal")
        removed.append((pointer - entries) // 0x3C)
        uc.reg_write(UC_X86_REG_ESP, stack + 8)
        uc.reg_write(UC_X86_REG_EIP, ret)

    oracle.uc.hook_add(UC_HOOK_CODE, remove, begin=0x552A40, end=0x552A40)
    rng = random.Random(44040)
    lines = []
    # States reached by 0..6 Update calls in the C++ fixture setup.
    states = [(0, False), (0, True), (2, True), (3, True),
              (3, False), (4, False), (0, False)]
    for case in range(512):
        steps = case % 7
        size = 400 if case % 31 == 0 else case % 17
        if steps:
            size = max(size, 1)
        state, active = states[steps]
        count, area, depth, burglary = case % 33, case % 256, case % 5, case % 2
        flags = [rng.randrange(65536) for _ in range(size)]
        free = [rng.randrange(2) for _ in range(size)]
        initial_areas = [rng.randrange(256) for _ in range(8)]
        oracle.write(pool, "<IIII", entries, slots, size, size)
        oracle.write(0x96A7D8, "<I", pool)
        for index in range(size):
            oracle.write(entries + index * 0x3C + 0x30, "<H", flags[index])
            oracle.write(slots + index, "<B", free[index] << 7)
        oracle.write(0x96A730, "<B", burglary)
        oracle.write(0x96A7CC, "<i", state)
        oracle.write(0x96A7D4, "<I", entries if active else 0)
        oracle.write(0x96A7C0, "<I", entries if steps else 0)
        oracle.write(0x96A7C4, "<i", depth)
        oracle.write(0x96A7C8, "<B", burglary)
        oracle.write(0x96A7B8, "<B", bool(steps))
        oracle.write(0x96A720, "<4I", *(entries + i * 0x3C for i in range(4)))
        oracle.write(0x96A7DC, "<i", count)
        oracle.write(0x96A734, "<B", area)
        for index, value in enumerate(initial_areas):
            oracle.write(objects + index * 0x100 + 0x2F, "<B", value)
        for index in range(32):
            oracle.write(0x96A738 + index * 4, "<I", objects + (index % 8) * 0x100)
        removed.clear()
        oracle.call(0x440C40)
        output = [oracle.read(address, fmt)[0] for address, fmt in (
            (0x96A7CC, "<i"), (0x96A7D4, "<I"), (0x96A7C4, "<i"),
            (0x96A7B8, "<B"), (0x96A7C8, "<B"), (0x96A730, "<B"), (0x96A7DC, "<i"))]
        if oracle.read(0x96A7C0, "<I")[0] != (entries if steps else 0):
            raise RuntimeError("spawn point unexpectedly changed")
        if oracle.read(0x96A720, "<4I") != tuple(entries + i * 0x3C for i in range(4)):
            raise RuntimeError("stack contents unexpectedly changed")
        result_flags = [oracle.read(entries + i * 0x3C + 0x30, "<H")[0] for i in range(size)]
        result_free = [oracle.read(slots + i, "<B")[0] >> 7 for i in range(size)]
        result_areas = [oracle.read(objects + i * 0x100 + 0x2F, "<B")[0] for i in range(8)]
        values = [steps, size, count, area, depth, burglary, *flags, *free, *initial_areas,
                  *output, *result_flags, *result_free, *result_areas, len(removed), *removed]
        lines.append(" ".join(map(str, values)))
    args.output.write_text("\n".join(lines) + "\n", encoding="ascii")


if __name__ == "__main__":
    main()
