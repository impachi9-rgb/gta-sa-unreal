"""Run Shutdown (0x440B90), substituting spatial removal and memory/resource release."""
import argparse
from pathlib import Path
import random

from surfaces_handling_oracle import Oracle
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    oracle = Oracle(args.exe)
    pool, entries, slots, tree = 0x5000000, 0x5001000, 0x5008000, 0x5009000
    oracle.uc.mem_map(pool, 0x10000)
    events = []
    depth = 0

    def service(uc, address, _size, _user):
        stack = uc.reg_read(UC_X86_REG_ESP)
        ret, = oracle.read(stack, "<I")
        pop = 0
        if address == 0x552A40:
            pointer, = oracle.read(stack + 4, "<I")
            if not entries <= pointer < entries + size * 0x3C or (pointer - entries) % 0x3C:
                raise RuntimeError("invalid entry passed to spatial removal")
            if uc.reg_read(UC_X86_REG_ECX) != tree:
                raise RuntimeError("unexpected spatial index")
            events.append((pointer - entries) // 0x3C)
            pop = 4
        elif address == 0x8213AE:
            pointer, = oracle.read(stack + 4, "<I")
            if pointer not in (entries, slots):
                raise RuntimeError("unexpected pool buffer release")
            events.append(-2 if pointer == entries else -3)
        elif address == 0x8214BD:
            if oracle.read(stack + 4, "<I")[0] != pool:
                raise RuntimeError("unexpected pool deletion")
            events.append(-4)
        else:
            pointer = uc.reg_read(UC_X86_REG_ECX) if address == 0x552520 else oracle.read(stack + 4, "<I")[0]
            if pointer != tree or oracle.read(0x96A7D8, "<I")[0] != 0:
                raise RuntimeError("spatial release must follow pool release")
            if oracle.read(0x96A7C4, "<i")[0] != depth:
                raise RuntimeError("stack depth reset before spatial release")
            events.append(-5 if address == 0x552520 else -1)
        uc.reg_write(UC_X86_REG_ESP, stack + 4 + pop)
        uc.reg_write(UC_X86_REG_EIP, ret)

    for address in (0x552A40, 0x8213AE, 0x8214BD, 0x552520, 0x552C90):
        oracle.uc.hook_add(UC_HOOK_CODE, service, begin=address, end=address)
    rng = random.Random(44090)
    states = [(0, False), (0, True), (2, True), (3, True),
              (3, False), (4, False), (0, False)]
    lines = []
    for case in range(512):
        steps, depth, has_tree = case % 7, case % 5, case % 2
        size = 400 if case % 31 == 0 else case % 17
        state, active = states[steps]
        flags = [rng.randrange(65536) for _ in range(size)]
        free = [rng.randrange(2) if has_tree else 1 for _ in range(size)]
        burglary, disabled = (case // 2) % 2, (case // 4) % 2
        oracle.write(pool, "<4I", entries, slots, size, size)
        oracle.write(pool + 0x10, "<B", 1)
        for index in range(size):
            oracle.write(entries + index * 0x3C + 0x30, "<H", flags[index])
            oracle.write(slots + index, "<B", free[index] << 7)
        oracle.write(0x96A7D8, "<I", pool)
        oracle.write(0x96A7D0, "<I", tree if has_tree else 0)
        oracle.write(0x96A7CC, "<i", state)
        oracle.write(0x96A7D4, "<I", entries if active else 0)
        oracle.write(0x96A7C0, "<I", entries if steps else 0)
        oracle.write(0x96A7C4, "<i", depth)
        oracle.write(0x96A7B8, "<B", bool(steps))
        oracle.write(0x96A7C8, "<B", disabled)
        oracle.write(0x96A730, "<B", burglary)
        oracle.write(0x96A720, "<4I", *(entries + i * 0x3C for i in range(4)))
        oracle.write(0x96A7DC, "<i", case % 33)
        events.clear()
        oracle.call(0x440B90)
        resources = [event for event in events if event < 0]
        expected_resources = ([-2, -3] if size else []) + [-4] + ([-5, -1] if has_tree else [])
        if resources != expected_resources:
            raise RuntimeError("unexpected resource release sequence")
        if oracle.read(0x96A7D8, "<I")[0] or oracle.read(0x96A7D0, "<I")[0]:
            raise RuntimeError("resource globals not cleared")
        if oracle.read(0x96A720, "<4I") != tuple(entries + i * 0x3C for i in range(4)):
            raise RuntimeError("stack contents changed")
        if oracle.read(0x96A7DC, "<i")[0] != case % 33:
            raise RuntimeError("visible list count changed")
        output = [oracle.read(address, fmt)[0] for address, fmt in (
            (0x96A7C4, "<i"), (0x96A7CC, "<i"), (0x96A7D4, "<I"),
            (0x96A7C0, "<I"), (0x96A7B8, "<B"), (0x96A7C8, "<B"), (0x96A730, "<B"))]
        output[2:4] = [(value - entries) // 0x3C if value else -1 for value in output[2:4]]
        projected = [event for event in events if event >= 0 or event == -1]
        row = [steps, size, depth, has_tree, burglary, disabled, *flags, *free,
               *output, len(projected), *projected]
        lines.append(" ".join(map(str, row)))
    args.output.write_text("\n".join(lines) + "\n", encoding="ascii")


if __name__ == "__main__":
    main()
