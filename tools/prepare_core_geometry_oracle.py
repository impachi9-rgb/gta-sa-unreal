"""Compare portable geometry with eleven original functions on synthetic input."""
import argparse
from pathlib import Path
import random

from surfaces_handling_oracle import Oracle, bits, f32


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    oracle = Oracle(args.exe)
    rect, clip, point, a, b, result = range(0x5000000, 0x5000060, 0x10)
    oracle.uc.mem_map(rect, 0x1000)
    rng = random.Random(60)
    rows = []
    for case in range(1024):
        bounds = [f32(rng.uniform(-150, 150)) for _ in range(4)]
        if case % 3:
            bounds[0], bounds[2] = sorted((bounds[0], bounds[2]))
            bounds[1], bounds[3] = sorted((bounds[1], bounds[3]))
        clipping = [f32(rng.uniform(-180, 180)) for _ in range(4)]
        clipping[0], clipping[2] = sorted((clipping[0], clipping[2]))
        clipping[1], clipping[3] = sorted((clipping[1], clipping[3]))
        margins = [f32(rng.uniform(-30, 30)) for _ in range(2)]
        xy = [f32(rng.uniform(-170, 170)) for _ in range(2)]
        if case % 5 == 0:
            xy = [bounds[0], bounds[3]]
        elif case % 5 == 1:
            xy = [f32(bounds[0] - margins[0]), f32(bounds[3] + margins[0])]
        elif case % 5 == 2:
            xy = [bounds[2], bounds[1]]
        va = [f32(rng.uniform(-150, 150)) for _ in range(3)]
        vb = [f32(rng.uniform(-150, 150)) for _ in range(3)]
        if case % 17 == 0:
            va = [-0.0, 0.0, 1.0]
            vb = [0.0, -0.0, -1.0]
        elif case % 17 == 1:
            vb = va.copy()

        # Original rectangle storage is left, top, right, bottom.
        def write_rect(address, values):
            left, bottom, right, top = values
            oracle.write(address, "<4f", left, top, right, bottom)

        def read_rect():
            left, top, right, bottom = oracle.read(rect, "<4I")
            return left, bottom, right, top

        write_rect(rect, bounds)
        write_rect(clip, clipping)
        oracle.write(point, "<2f", *xy)
        oracle.write(a, "<3f", *va)
        oracle.write(b, "<3f", *vb)
        expected = [oracle.call(0x404190, this=rect) & 0xFF]
        expected.append(oracle.call(0x404290, point, this=rect) & 0xFF)
        expected.append(oracle.call(0x4042D0, point, bits(margins[0]), this=rect) & 0xFF)
        oracle.call(0x43E050, result, result + 4, this=rect)
        expected.extend(oracle.read(result, "<2I"))
        if oracle.call(0x404200, clip, this=rect) != rect:
            raise RuntimeError("Restrict did not return this")
        expected.extend(read_rect())
        write_rect(rect, bounds)
        oracle.call(0x404260, *map(bits, margins), this=rect)
        expected.extend(read_rect())
        oracle.call(0x43E020, *map(bits, [*xy, margins[1]]), this=rect)
        expected.extend(read_rect())
        expected.append(oracle.floating(0x406D50, this=a))
        for operation in (0x40FDD0, 0x40FE00, 0x70F890):
            oracle.call(operation, a, b, this=result)
            expected.extend(oracle.read(result, "<3I"))
        row = [*map(bits, [*bounds, *clipping, *xy, *margins, *va, *vb]), *expected]
        rows.append(" ".join(map(str, row)))
    args.output.write_text("\n".join(rows) + "\n", encoding="ascii")


if __name__ == "__main__":
    main()
