"""Run WarpGangWithPlayer (0x43F1F0) with synthetic peds, offsets and placement answers."""
import argparse
from pathlib import Path
import random

from surfaces_handling_oracle import Oracle, bits, f32
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    o = Oracle(args.exe)
    base, matrices, player_data, vtable, teleport = 0x5000000, 0x5009000, 0x500B000, 0x500C000, 0x500D000
    o.uc.mem_map(base, 0x10000)
    o.uc.mem_write(teleport, b"\xc3")  # our synthetic virtual-call service
    o.write(vtable + 0x38, "<I", teleport)
    trace, answers, matrix_headings = [], [], {}
    checks = 0

    def ped_index(pointer):
        delta = pointer - base
        if delta < 0 or delta % 0x1000 or delta // 0x1000 >= 8:
            raise RuntimeError("unexpected ped pointer")
        return delta // 0x1000

    def position_address(pointer):
        matrix, = o.read(pointer + 0x14, "<I")
        return matrix + 0x30 if matrix else pointer + 4

    def service(uc, address, _size, _user):
        nonlocal checks
        stack = uc.reg_read(UC_X86_REG_ESP)
        ret, = o.read(stack, "<I")
        pop = 0
        if address == 0x43EA90:
            start, end = o.read(stack + 4, "<II")
            trace.append([0, *o.read(start, "<3I"), *o.read(end, "<3I")])
            if checks >= 8:
                raise RuntimeError("placement offset budget exceeded")
            uc.reg_write(UC_X86_REG_EAX, answers[checks])
            checks += 1
        elif address == teleport:
            ped = uc.reg_read(UC_X86_REG_ECX)
            x, y, z, reset = o.read(stack + 4, "<4I")
            if reset != 0:
                raise RuntimeError("unexpected teleport flag")
            trace.append([1, ped_index(ped), x, y, z, reset])
            o.write(position_address(ped), "<3I", x, y, z)
            pop = 16
        elif address == 0x601640:
            ped = uc.reg_read(UC_X86_REG_ECX) - 0x800
            flag, = o.read(stack + 4, "<I")
            trace.append([2, ped_index(ped), flag])
            pop = 4
        else:
            matrix = uc.reg_read(UC_X86_REG_ECX)
            heading, = o.read(stack + 4, "<I")
            matrix_headings[matrix] = heading
            pop = 4
        uc.reg_write(UC_X86_REG_ESP, stack + 4 + pop)
        uc.reg_write(UC_X86_REG_EIP, ret)

    for address in (0x43EA90, teleport, 0x601640, 0x59B020):
        o.uc.hook_add(UC_HOOK_CODE, service, begin=address, end=address)
    rng = random.Random(43190)
    lines = []
    for case in range(512):
        player = case % 8
        active, leader = int(case % 11 != 0), int(case % 13 != 0)
        members = [rng.randrange(-1, 8) for _ in range(7)]
        offsets = [f32(rng.uniform(-8, 8)) for _ in range(16)]
        answers = [int(bool((case >> index) & 1)) for index in range(8)]
        if case < 4:
            player, active, leader = 0, 1, 1
            members = [1, -1, -1, -1, -1, -1, -1]
            offsets = [float(index + 1) for index in range(16)]
            answers = [int(index == case) for index in range(8)]
        elif case == 4:
            player, active, leader = 0, 1, 1
            members, answers = [1, -1, -1, -1, -1, -1, -1], [0, 0, 1, 0, 0, 0, 0, 0]
        elif case == 5:
            player, active, leader = 0, 1, 1
            members, answers = [1, 1, 1, -1, -1, -1, -1], [1] * 8
        elif case in (8, 9):
            player, active, leader = 0, 1, 1
            members = list(range(1, 8))
            answers = [0, 1] * 4 if case == 8 else [1, 0, 0, 0, 1, 1, 1, 1]
        o.write(0xC098E0, "<B", active)
        o.write(0xC09928 + 0x20, "<I", base + player * 0x1000 if leader else 0)
        for slot, handle in enumerate(members):
            o.write(0xC09928 + 4 + slot * 4, "<I", base + handle * 0x1000 if handle != -1 else 0)
        for index in range(8):
            o.write(0xC196E8 + index * 8, "<2f", *offsets[index * 2:index * 2 + 2])
        initial = []
        matrix_headings.clear()
        for index in range(8):
            ped = base + index * 0x1000
            matrix = matrices + index * 0x100 if case >= 4 and (case + index) % 2 else 0
            values = [f32(rng.uniform(-100, 100)) for _ in range(6)]
            if case < 4:
                values[:3] = [100.0 - index * 5.0, 200.0 - index * 20.0, 30.0]
            elif case % 17 == 0:
                values[2] = -0.0
            if case == 2:
                values[2] = -0.0
            elif case == 4:
                values[:3] = [0.0, 0.0, 0.0]
            area, enex = rng.randrange(14), rng.randrange(10000)
            o.write(ped, "<I", vtable)
            o.write(ped + 0x14, "<I", matrix)
            o.write(ped + 4, "<3f", -999.0, -998.0, -997.0)
            o.write(position_address(ped), "<3f", *values[:3])
            o.write(ped + 0x558, "<2f", *values[3:5])
            o.write(ped + 0x10, "<f", values[5])
            if matrix:
                matrix_headings[matrix] = bits(values[5])
            o.write(ped + 0x2F, "<B", area)
            o.write(ped + 0x78C, "<I", enex)
            o.write(ped + 0x47C, "<I", ped + 0x800)
            o.write(ped + 0x480, "<I", player_data)
            initial.extend([int(bool(matrix)), *map(bits, values), area, enex])
        o.write(player_data + 0x38, "<I", 0)
        checks = 0
        trace.clear()
        before = bytes(o.uc.mem_read(base, 0x10000))
        o.call(0x43C600)
        if bytes(o.uc.mem_read(base, 0x10000)) != before or trace:
            raise RuntimeError("TestCurves changed synthetic state")
        o.call(0x43F1F0, base + player * 0x1000)
        final = []
        for index in range(8):
            ped = base + index * 0x1000
            matrix, = o.read(ped + 0x14, "<I")
            heading = matrix_headings[matrix] if matrix else o.read(ped + 0x10, "<I")[0]
            final.extend([*o.read(position_address(ped), "<3I"), *o.read(ped + 0x558, "<2I"),
                          heading, *o.read(ped + 0x2F, "<B"), *o.read(ped + 0x78C, "<I")])
        row = [player, active, leader, *members, *map(bits, offsets), *answers, *initial,
               len(trace), *(value for event in trace for value in event), *final]
        lines.append(" ".join(map(str, row)))
    args.output.write_text("\n".join(lines) + "\n", encoding="ascii")


if __name__ == "__main__":
    main()
