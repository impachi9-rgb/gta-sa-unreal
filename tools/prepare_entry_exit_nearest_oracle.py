"""Run FindNearestEntryExit (0x43F4B0) with an ordered synthetic spatial-query result."""
import argparse
from pathlib import Path
import random
import struct

from surfaces_handling_oracle import Oracle, bits, f32
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_ECX


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    oracle = Oracle(args.exe)
    oracle.uc.mem_map(0, 0x1000)  # fs:[0], used by the exception frame
    heap, entries, nodes, position = 0x5000000, 0x5001000, 0x5003000, 0x5004000
    oracle.uc.mem_map(heap, 0x5000)
    candidates = []
    bounds = []
    query_calls = clear_calls = 0

    def service(uc, address, _size, _user):
        nonlocal query_calls, clear_calls
        stack = uc.reg_read(UC_X86_REG_ESP)
        ret, = oracle.read(stack, "<I")
        if address == 0x5528C0:
            query_calls += 1
            rect, output = oracle.read(stack + 4, "<II")
            # CRect layout is left, top, right, bottom.
            left, top, right, bottom = oracle.read(rect, "<4I")
            bounds[:] = [left, bottom, right, top]
            for slot, index in enumerate(candidates):
                following = nodes + (slot + 1) * 8 if slot + 1 < len(candidates) else 0
                oracle.write(nodes + slot * 8, "<II", entries + index * 0x3C, following)
            oracle.write(output, "<I", nodes if candidates else 0)
            pop = 8
        else:
            clear_calls += 1
            oracle.write(uc.reg_read(UC_X86_REG_ECX), "<I", 0)
            pop = 0
        uc.reg_write(UC_X86_REG_ESP, stack + 4 + pop)
        uc.reg_write(UC_X86_REG_EIP, ret)

    for address in (0x5528C0, 0x552400):
        oracle.uc.hook_add(UC_HOOK_CODE, service, begin=address, end=address)
    oracle.write(heap, "<I", entries)
    oracle.write(0x96A7D8, "<I", heap)
    oracle.write(0x96A7D0, "<I", heap + 0x100)
    rng = random.Random(43450)
    lines = []
    for case in range(1024):
        size = 8 + case % 9
        point = [f32(rng.uniform(-10000, 10000)) for _ in range(2)]
        radius = f32(rng.uniform(0.01, 200))
        excluded = (case % 6) - 1
        markers = []
        for index in range(size):
            x, y = [f32(point[axis] + rng.uniform(-500, 500)) for axis in range(2)]
            width, height = rng.randrange(1, 200), rng.randrange(1, 200)
            markers.append([f32(x - width), f32(y - height), f32(x + width), f32(y + height),
                            rng.randrange(4), rng.randrange(size) if index % 3 == 0 else -1])
        candidates = rng.sample(range(size), rng.randrange(size + 1))
        if case < 16:
            point, radius, excluded = [0.0, 0.0], 10.0, -1
            # Wide entrance rectangles can intersect the query while their centres are farther out.
            centres = [15.0, 20.0, 21.0, 0.0]
            x = centres[case % 4]
            markers[0] = [x - 12.0, -1.0, x + 12.0, 1.0, 1, -1]
            markers[1] = markers[0].copy()
            candidates = [0, 1] if case < 8 else [1, 0]
            if case in (4, 12):
                markers[0][5], markers[2][4], excluded = 2, 2, 2
            if case in (5, 13):
                radius = 0.0
        elif case % 13 == 0:
            # A NaN or infinite candidate centre must not replace a finite match.
            markers[0][:4] = [float("nan"), 0.0, float("nan"), 0.0]
            markers[1][:4] = [float("inf"), 0.0, float("inf"), 0.0]
            candidates = [0, 1, *candidates]
        for index, (left, bottom, right, top, area, link) in enumerate(markers):
            marker = entries + index * 0x3C
            oracle.write(marker + 8, "<4f", left, bottom, right, top)
            oracle.write(marker + 0x32, "<B", area)
            oracle.write(marker + 0x38, "<I", entries + link * 0x3C if link != -1 else 0)
        oracle.write(position, "<2f", *point)
        bounds.clear()
        query_calls = clear_calls = 0
        result = oracle.call(0x43F4B0, position, bits(radius), excluded & 0xFFFFFFFF)
        result = struct.unpack("<i", struct.pack("<I", result))[0]
        if query_calls != 1 or clear_calls != 1:
            raise RuntimeError("unexpected query/list cleanup count")
        values = [size, len(candidates), *map(bits, point), bits(radius), excluded, result, *bounds]
        for left, bottom, right, top, area, link in markers:
            values.extend([bits(left), bits(bottom), bits(right), bits(top), area, link])
        values.extend(candidates)
        lines.append(" ".join(map(str, values)))
    args.output.write_text("\n".join(lines) + "\n", encoding="ascii")


if __name__ == "__main__":
    main()
