"""Run ResetAreaCodeForVisibleObjects (0x43ED80) on synthetic entity area bytes."""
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
    objects = 0x5000000
    oracle.uc.mem_map(objects, 0x4000)
    rng = random.Random(43780)
    lines = []
    for case in range(1024):
        count, area = case % 41, case % 256
        initial = [rng.randrange(256) for _ in range(48)]
        indices = [rng.randrange(48) for _ in range(count)]
        for index, value in enumerate(initial):
            oracle.write(objects + index * 0x100 + 0x2F, "<B", value)
        for slot in range(40):
            pointer = objects + indices[slot] * 0x100 if slot < count else 0xDEADBEEF
            oracle.write(0x96A738 + slot * 4, "<I", pointer)
        oracle.write(0x96A7DC, "<i", count)
        oracle.write(0x96A734, "<B", area)
        oracle.call(0x43ED80)
        remaining, = oracle.read(0x96A7DC, "<i")
        result = [oracle.read(objects + index * 0x100 + 0x2F, "<B")[0]
                  for index in range(48)]
        lines.append(" ".join(map(str, [count, area, remaining, *initial, *indices, *result])))
    args.output.write_text("\n".join(lines) + "\n", encoding="ascii")


if __name__ == "__main__":
    main()
