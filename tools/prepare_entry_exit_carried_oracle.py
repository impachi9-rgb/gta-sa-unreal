"""Run CEntryExit::ProcessStealableObjects, 0x43E990, with a synthetic held object."""
import argparse
from pathlib import Path
import random

from surfaces_handling_oracle import Oracle
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    o = Oracle(args.exe)
    obj, spawn = 0x5000000, 0x5001000
    o.uc.mem_map(obj, 0x2000)
    present = registered = 0
    calls = []

    def service(uc, address, size, user):
        stack = uc.reg_read(UC_X86_REG_ESP)
        ret, = o.read(stack, "<I")
        result, pop = 0, 0
        if address == 0x5E02E0:
            result = obj if present else 0
        elif address == 0x598360:
            result, pop = (0 if registered else 0xFFFFFFFF), 4
        else:
            pointer, mode = o.read(stack + 4, "<II")
            if pointer != obj or mode not in (0, 1):
                raise RuntimeError("unexpected carry-object service arguments")
            calls.append(mode)
            pop = 8
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, stack + 4 + pop)
        uc.reg_write(UC_X86_REG_EIP, ret)

    for address in (0x5E02E0, 0x598360, 0x598390):
        o.uc.hook_add(UC_HOOK_CODE, service, begin=address, end=address)
    o.write(0x96A7C0, "<I", spawn)
    rng = random.Random(43990)
    lines = []
    for case in range(512):
        present = int(case % 11 != 0)
        entity_type = 4 | (rng.randrange(32) << 3) if case % 3 else rng.randrange(256)
        flags = rng.getrandbits(32)
        object_type = case % 8
        area, destination = rng.randrange(256), (case // 8) % 4
        registered = (case // 32) % 2
        o.write(obj + 0x36, "<B", entity_type)
        o.write(obj + 0x140, "<I", flags)
        o.write(obj + 0x13C, "<B", object_type)
        o.write(obj + 0x2F, "<B", area)
        o.write(spawn + 0x32, "<B", destination)
        calls.clear()
        o.call(0x43E990, 0x5001800)
        if len(calls) > 1:
            raise RuntimeError("multiple carry-object service calls")
        expected_area, = o.read(obj + 0x2F, "<B")
        lines.append(" ".join(map(str, (present, entity_type, flags, object_type, area,
            destination, registered, expected_area, calls[0] if calls else -1))))
    args.output.write_text("\n".join(lines) + "\n", encoding="ascii")

if __name__ == "__main__":
    main()
