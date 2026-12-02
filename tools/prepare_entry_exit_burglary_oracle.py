"""Compare EnableBurglaryHouses, 0x43F180 -> 0x156C6D0, on synthetic pool entries."""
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
    pool, entries, slots = 0x5000000, 0x5001000, 0x5002000
    oracle.uc.mem_map(pool, 0x3000)
    oracle.write(0x96A7D8, "<I", pool)
    oracle.write(pool, "<III", entries, slots, 1)
    rng = random.Random(15180)
    lines = []
    for case in range(512):
        enable = case % 2
        deleted = (case // 2) % 2
        flags = rng.randrange(65536)
        oracle.write(entries + 0x30, "<H", flags)
        oracle.write(slots, "<B", 0x80 if deleted else 0)
        oracle.call(0x43F180, enable)
        expected, = oracle.read(entries + 0x30, "<H")
        if oracle.read(0x96A730, "<B")[0] != enable:
            raise RuntimeError("executable did not store the burglary setting")
        lines.append(f"{enable} {flags} {deleted} {expected}")
    args.output.write_text("\n".join(lines) + "\n", encoding="ascii")

if __name__ == "__main__":
    main()
