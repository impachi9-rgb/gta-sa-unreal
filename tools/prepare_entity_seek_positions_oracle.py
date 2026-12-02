"""Compare four seek calculators; isolate their world-adjustment dependency."""
import argparse
from pathlib import Path
import random
from surfaces_handling_oracle import Oracle, bits
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EIP, UC_X86_REG_ESP

ADDRESSES = (0x694830, 0x46AF20, 0x6946A0, 0x6946F0)
EDGES = (0, 0x80000000, 0x358637BD, 0xB58637BD, 0x3F800000, 0xBF800000,
         0x3FC90FDB, 0xBFC90FDB, 0x40490FDA, 0x40490FDB, 0x40490FDC,
         0xC0490FDB, 0x40C90FDB, 0xC0C90FDB, 0x41C80000, 0xC1C80000,
         0x41C80001, 0xC1C80001, 0x3DCCCCCD, 0xBDCCCCCD)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    o = Oracle(args.exe)
    base = 0x5000000
    seeker, target, matrix, calculator, output_position = (base + n * 0x1000 for n in range(5))
    o.uc.mem_map(base, 0x10000)
    rng = random.Random(91)
    calls = []
    returned = (0, 0, 0)

    def adjust(uc, _address, _size, _user):
        stack = uc.reg_read(UC_X86_REG_ESP)
        ret, ped, candidate, destination = o.read(stack, "<IIII")
        assert ped == seeker and destination == output_position
        calls.append(o.read(candidate, "<III"))
        o.write(destination, "<III", *returned)
        # Host world service only. Angle helpers and all calculator instructions execute.
        uc.reg_write(UC_X86_REG_ESP, stack + 4)
        uc.reg_write(UC_X86_REG_EIP, ret)

    o.uc.hook_add(UC_HOOK_CODE, adjust, begin=0x5F5D80, end=0x5F5D80)

    def value(case, salt):
        return EDGES[(case // 2 + salt) % len(EDGES)] if case % 5 == 0 else bits(rng.uniform(-1000, 1000))

    with args.output.open("w", encoding="ascii") as output:
        for mode, address in enumerate(ADDRESSES):
            for case in range(4096):
                has_matrix = case % 2
                simple = tuple(value(case, axis) for axis in range(3))
                matrix_position = tuple(value(case, axis + 3) for axis in range(3))
                forward = tuple(value(case, axis + 6) for axis in range(3))
                heading = value(case, 9)
                parameter = tuple(value(case, axis + 10) for axis in range(3))
                radius, angle = value(case, 13), value(case, 14)
                returned = tuple(value(case, axis + 15) for axis in range(3))
                # Byte-copy paths also carry quiet NaNs, infinities and signed zero.
                if mode == 0 and case % 17 == 0:
                    parameter = (0x7FC12345, 0xFF800000, 0x80000000)
                if mode == 1 and case % 17 == 0:
                    simple = matrix_position = (0x7FC23456, 0x7F800000, 0x80000000)
                if case % 19 == 0:
                    returned = (0x7FC34567, 0xFF800000, 0x80000000)
                o.write(target + 4, "<III", *simple)
                o.write(target + 16, "<II", heading, matrix if has_matrix else 0)
                o.write(matrix + 16, "<III", *forward)
                o.write(matrix + 48, "<III", *matrix_position)
                o.write(calculator + 4, "<III", *parameter)
                if mode == 3:
                    o.write(calculator + 4, "<II", radius, angle)
                o.write(output_position, "<III", 0xDEADBEEF, 0xDEADBEEF, 0xDEADBEEF)
                before = [bytes(o.uc.mem_read(at, size)) for at, size in
                          ((target, 32), (matrix, 64), (calculator, 16))]
                calls.clear()
                o.call(address, seeker, target, output_position, this=calculator)
                assert len(calls) == (0 if mode == 1 else 1)
                after = [bytes(o.uc.mem_read(at, size)) for at, size in
                         ((target, 32), (matrix, 64), (calculator, 16))]
                assert before == after, "calculator modified input state"
                row = [mode, has_matrix, *simple, *matrix_position, *forward, heading, *parameter,
                       radius, angle, *returned, len(calls)]
                if calls:
                    row.extend(calls[0])
                row.extend(o.read(output_position, "<III"))
                output.write(" ".join(map(str, row)) + "\n")
    print("entity seek positions oracle: 4 functions, 16384 cases, 12288 world-service calls; "
          "calculator and angle instructions unchanged")


if __name__ == "__main__":
    main()
