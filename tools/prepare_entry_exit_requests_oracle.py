"""Record object, ped-model and population requests made by entry-exit helpers."""
import argparse
from pathlib import Path
import random

from surfaces_handling_oracle import Oracle, bits, f32
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    oracle = Oracle(args.exe)
    entry, spawn, partner, position, thread, locale = (
        0x5000000, 0x5001000, 0x5002000, 0x5003000, 0x5004000, 0x5004100)
    oracle.uc.mem_map(entry, 0x5000)
    object_calls, ped_calls = [], []
    model_calls = []

    def service(uc, address, _size, _user):
        stack = uc.reg_read(UC_X86_REG_ESP)
        ret, = oracle.read(stack, "<I")
        if address == 0x827B3D:
            # Only replace thread-local CRT lookup; original C-locale case comparison executes.
            uc.reg_write(UC_X86_REG_EAX, thread)
        elif address == 0x555CB0:
            pointer, heading, flags = oracle.read(stack + 4, "<3I")
            object_calls.append([*oracle.read(pointer, "<3I"), heading, flags])
        elif address == 0x6133F0:
            x, y, z, heading = oracle.read(stack + 4, "<4I")
            ped_calls.append([0, x, y, z, heading, 0])
        elif address == 0x40BE60:
            model_calls.append([0, *([0] * 8)])
        elif address == 0x40BDA0:
            pointer, = oracle.read(stack + 4, "<I")
            model_calls.append([1, *oracle.read(pointer, "<8i")])
        else:
            budget, = oracle.read(stack + 4, "<i")
            ped_calls.append([1, *oracle.read(stack + 8, "<3I"), 0, budget])
        uc.reg_write(UC_X86_REG_ESP, stack + 4)
        uc.reg_write(UC_X86_REG_EIP, ret)

    for address in (0x827B3D, 0x555CB0, 0x6133F0, 0x616470, 0x40BE60, 0x40BDA0):
        oracle.uc.hook_add(UC_HOOK_CODE, service, begin=address, end=address)
    oracle.write(thread + 0x64, "<I", locale)
    oracle.write(0x8E2F14, "<I", locale)
    oracle.write(locale + 0x14, "<I", 0)
    oracle.write(0x96A7C0, "<I", spawn)
    names = ("POLICE1", "POLICE2", "POLICE3", "POLICE4", "police1", "PoLiCe4",
             "POLICE", "POLICE5", "HOUSE", "", "POLICE10", "bar1", "BAR1", "strip2",
             "STRIP2", "LAstrip", "lastrip", "MAFCAS", "mafcas", "TRICAS", "tricas",
             "bar10", "strip", "TRICAS1", "MAFCAS ")
    rng = random.Random(43690)
    lines = []
    for case in range(1024):
        name = names[case % len(names)].encode("ascii")
        area = (0, 1, 3, 13, -1)[(case // len(names)) % 5]
        linked = (case // 55) % 2
        own_count, linked_count = case % 256, (case * 37 + 17) % 256
        values = [f32(rng.uniform(-10000, 10000)) for _ in range(11)]
        if case % 17 == 0:
            values = [0.0, -0.0, -1.0, 90.0, 1.0, 2.0, 3.0, -180.0, 4.0, 5.0, 6.0]
        own_pos, own_angle, spawn_pos, spawn_angle, supplied = (
            values[:3], values[3], values[4:7], values[7], values[8:11])
        oracle.uc.mem_write(entry, name + b"\0")
        oracle.write(entry + 0x20, "<3f", *own_pos)
        oracle.write(entry + 0x2C, "<f", own_angle)
        oracle.write(entry + 0x36, "<B", own_count)
        oracle.write(entry + 0x38, "<I", partner if linked else 0)
        oracle.write(partner + 0x36, "<B", linked_count)
        oracle.write(spawn + 0x20, "<3f", *spawn_pos)
        oracle.write(spawn + 0x2C, "<f", spawn_angle)
        oracle.write(position, "<3f", *supplied)
        object_calls.clear()
        oracle.call(0x43E690, this=entry)
        if len(object_calls) != 1:
            raise RuntimeError("expected one object request")
        oracle.write(0xB72914, "<i", area)
        oracle.write(0xC0FCB6, "<B", 77)
        oracle.write(0x8D253C, "<i", 999)
        ped_calls.clear()
        oracle.call(0x43E8B0, position, this=entry)
        if len(ped_calls) != 1:
            raise RuntimeError("expected one population request")
        station, = oracle.read(0xC0FCB6, "<B")
        budget, = oracle.read(0x8D253C, "<i")
        row = [area, linked, len(name), *name, *map(bits, values), own_count, linked_count,
               *object_calls[0], station, budget, *ped_calls[0]]
        model_calls.clear()
        oracle.call(0x43E6D0, this=entry)
        if len(model_calls) > 1:
            raise RuntimeError("multiple ambient model requests")
        row.extend(model_calls[0] if model_calls else [-1, *([0] * 8)])
        lines.append(" ".join(map(str, row)))
    args.output.write_text("\n".join(lines) + "\n", encoding="ascii")


if __name__ == "__main__":
    main()
