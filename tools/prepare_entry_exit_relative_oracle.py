"""Run CEntryExit::GetPositionRelativeToOutsideWorld (0x43EA00) on synthetic markers."""
import argparse
from pathlib import Path
import random
import struct
from surfaces_handling_oracle import Oracle

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    oracle = Oracle(args.exe)
    entry, partner, position = 0x5000000, 0x5000100, 0x5000200
    oracle.uc.mem_map(entry, 0x1000)
    rng = random.Random(43)
    lines = []
    for case in range(512):
        linked, area = case % 2, (case // 2) % 4
        values = [rng.randint(-100000, 100000) / 32 for _ in range(11)]
        oracle.write(entry + 8, "<5f", *values[:5])
        oracle.write(entry + 0x20, "<3f", *([-v for v in values[5:8]] if linked else values[5:8]))
        oracle.write(partner + 0x20, "<3f", *values[5:8])
        oracle.write(entry + 0x32, "<B", (area + 1) % 4 if linked else area)
        oracle.write(partner + 0x32, "<B", area)
        oracle.write(entry + 0x38, "<I", partner if linked else 0)
        oracle.write(position, "<3f", *values[8:])
        oracle.call(0x43EA00, position, this=entry)
        bits = oracle.read(position, "<3I")
        lines.append(" ".join(map(str, (linked, area, *values, *bits))))
    args.output.write_text("\n".join(lines) + "\n", encoding="ascii")

if __name__ == "__main__":
    main()
