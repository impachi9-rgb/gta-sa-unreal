"""Run six original input-state helpers without substituting any callees."""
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
    address = 0x5000000
    oracle.uc.mem_map(address, 0x1000)
    rng = random.Random(279)
    rows = []

    def run(kind, values):
        fmt = {0: "<24h", 1: "<312H", 2: "<7Bx3I"}[kind]
        oracle.write(address, fmt, *values)
        if kind == 0:
            active = oracle.call(0x53EFF0, this=address) & 255
            oracle.call(0x53EF80, this=address)
            result = list(oracle.read(address, fmt))
        elif kind == 1:
            active = 0
            oracle.call(0x53F090, this=address)
            result = list(oracle.read(address, fmt))
        else:
            active = oracle.call(0x53F270, this=address) & 255
            oracle.call(0x53F250, this=address)
            result = list(oracle.read(address, fmt))
            result.append(oracle.call(0x53F270, this=address) & 255)
            oracle.call(0x53F220, this=address)
            result.extend(oracle.read(address, fmt))
        rows.append(" ".join(map(str, [kind, *values, active, *result])))

    run(0, [0] * 24)
    for field in range(24):
        for value in (1, -1, -32768, 32767):
            values = [0] * 24
            values[field] = value
            run(0, values)
    for _ in range(128):
        run(0, [rng.randrange(-32768, 32768) for _ in range(24)])
    # Each key separately, then dense arbitrary states.
    for field in range(312):
        values = [0] * 312
        values[field] = 65535
        run(1, values)
    for _ in range(32):
        run(1, [rng.randrange(65536) for _ in range(312)])
    run(2, [0] * 10)
    for field in range(7):
        for value in (1, 128, 255):
            values = [0] * 10
            values[field] = value
            run(2, values)
    # IEEE bit patterns: +/-zero, +/-normal, +/-subnormal, +/-infinity,
    # quiet and signalling NaNs. Exercise both comparisons and wheel exclusion.
    patterns = (0, 0x80000000, 0x3f800000, 0xbf800000, 1, 0x80000001,
                0x7f800000, 0xff800000, 0x7fc00000, 0x7f800001)
    for wheel in patterns:
        for x in patterns:
            for y in patterns:
                run(2, [0] * 7 + [wheel, x, y])
    for _ in range(128):
        run(2, [rng.randrange(256) for _ in range(7)] + [rng.getrandbits(32) for _ in range(3)])
    args.output.write_text("\n".join(rows) + "\n", encoding="ascii")
    print(f"input device oracle: {len(rows)} cases")


if __name__ == "__main__":
    main()
