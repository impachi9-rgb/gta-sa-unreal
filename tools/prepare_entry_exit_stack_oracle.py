"""Run CEntryExitManager::GetPositionRelativeToOutsideWorld (0x43F150) on nested interiors."""
import argparse
from pathlib import Path
import random

from surfaces_handling_oracle import Oracle

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    oracle = Oracle(args.exe)
    entry, position = 0x5000000, 0x5001000
    oracle.uc.mem_map(entry, 0x2000)
    rng = random.Random(43150)
    lines = []
    for case in range(512):
        depth = case % 5
        point = [rng.randint(-100000, 100000) / 32 for _ in range(3)]
        entries = []
        oracle.write(0x96A7C4, "<i", depth)
        for index in range(depth):
            # Powers of two make rounding and traversal order observable in long translations.
            values = [rng.randint(-100000, 100000) * (2.0 ** rng.randint(-10, 10)) for _ in range(8)]
            area = rng.randrange(4)
            marker = entry + index * 0x100
            oracle.write(marker + 8, "<5f", *values[:5])
            oracle.write(marker + 0x20, "<3f", *values[5:])
            oracle.write(marker + 0x32, "<B", area)
            oracle.write(marker + 0x38, "<I", 0)
            oracle.write(0x96A720 + 4 * index, "<I", marker)
            entries.extend((*values, area))
        oracle.write(position, "<3f", *point)
        oracle.call(0x43F150, position)
        bits = oracle.read(position, "<3I")
        lines.append(" ".join(map(str, (depth, *point, *bits, *entries))))
    args.output.write_text("\n".join(lines) + "\n", encoding="ascii")

if __name__ == "__main__":
    main()
