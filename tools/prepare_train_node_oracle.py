"""Run ten original train-node helpers, including the original CRT float conversion."""
import argparse
from pathlib import Path
import random
from surfaces_handling_oracle import Oracle, bits


def signed_word(value):
    value &= 0xFFFF
    return value if value < 0x8000 else value - 0x10000


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    o = Oracle(args.exe)
    node, output = 0x5000000, 0x5000100
    o.uc.mem_map(node, 0x1000)
    rng = random.Random(240)

    def state():
        return list(o.read(node, "<3hH2B"))

    def getters():
        result = [o.floating(address, this=node)
                  for address in (0x6F53E0, 0x6F5400, 0x6F5420, 0x6F54B0)]
        o.call(0x6F5440, output, this=node)
        return result + list(o.read(output, "<3I"))

    def run(mode, initial, inputs):
        o.write(node, "<3hH2B", *initial)
        o.call(0x6F5370, this=node)
        result = state() + getters()
        if mode == 1:
            for address, value in zip((0x6F5380, 0x6F53A0, 0x6F53C0, 0x6F5490), inputs):
                o.call(address, value, this=node)
                result.extend(state())
            result.extend(getters())
        return " ".join(map(str, [mode, *initial, *inputs, *result])) + "\n"

    with args.output.open("w", encoding="ascii") as stream:
        # Every 16-bit representation is visited once for each packed component.
        for value in range(65536):
            initial = [signed_word(value), signed_word(value * 17 + 3),
                       signed_word(value ^ 0x8000), (value * 7) & 0xFFFF,
                       value & 255, (value >> 8) & 1]
            stream.write(run(0, initial, []))
        special = [0, 0x80000000, 1, 0x80000001, 0x007FFFFF, 0x00800000,
                   0x7F7FFFFF, 0xFF7FFFFF, 0x7F800000, 0xFF800000,
                   0x7FC00000, 0x7F800001, 0xFFC12345]
        # Adjacent binary32 values around quantization, signed/unsigned wrapping,
        # 32-bit conversion and the CRT's signed 64-bit conversion boundary.
        for value in (-4096, -0.125, 0.125, 4095.875, 4096, 8192,
                      -1 / 3, 1 / 3, 21845, 21845.333984375,
                      268435456, 2**60, 2**63):
            center = bits(value)
            special.extend((center - 1, center, center + 1))
        for case in range(4096):
            initial = [rng.randrange(-32768, 32768) for _ in range(3)]
            initial += [rng.randrange(65536), rng.randrange(256), case % 2]
            inputs = ([special[(case + axis * 13) % len(special)] for axis in range(4)]
                      if case < 512 else [rng.getrandbits(32) for _ in range(4)])
            stream.write(run(1, initial, inputs))
    print("train node oracle: 65536 exhaustive packed states, 4096 setter scenarios")


if __name__ == "__main__":
    main()
