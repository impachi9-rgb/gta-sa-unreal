"""Execute five pool New functions on synthetic slot flags and allocation sequences."""
import argparse
from pathlib import Path
import random

from surfaces_handling_oracle import Oracle


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    o = Oracle(args.exe)
    pool, slots, objects = 0x5000000, 0x5001000, 0x5010000
    o.uc.mem_map(pool, 0x20000)
    functions = dict(double_link=(0x5522E0, 12), single_link=(0x552240, 8),
                     task_allocator=(0x69D8E0, 32), task=(0x61A500, 128),
                     vehicle=(0x6E2A50, 0xA18))
    rng = random.Random(256)
    rows = []
    for address, stride in functions.values():
        for case in range(512):
            size = 1 + case % 32
            cursor = case % (size + 1) - 1
            flags = [rng.randrange(256) for _ in range(size)]
            if case % 4 == 0:
                flags = [value & 0x7F for value in flags]
            elif case % 4 == 1:
                flags = [value | 0x80 for value in flags]
            elif case % 4 == 2:
                flags = [0xFF] * size
            o.write(pool, "<4I", objects, slots, size, cursor & 0xFFFFFFFF)
            o.uc.mem_write(slots, bytes(flags))
            for step in range(size + 3):
                # Release a synthetic slot between calls, including a full-pool retry.
                release = step % size if step % 3 == 2 else -1
                if release >= 0:
                    old, = o.read(slots + release, "<B")
                    o.write(slots + release, "<B", old | 0x80)
                initial_cursor, = o.read(pool + 12, "<i")
                initial = list(o.uc.mem_read(slots, size))
                result = o.call(address, this=pool)
                if result and (result < objects or (result - objects) % stride):
                    raise RuntimeError("allocation returned a misaligned pointer")
                index = (result - objects) // stride if result else -1
                final_cursor, = o.read(pool + 12, "<i")
                final = list(o.uc.mem_read(slots, size))
                rows.append(" ".join(map(str, [size, initial_cursor, *initial, index, final_cursor, *final])))
    args.output.write_text(str(len(rows)) + "\n" + "\n".join(rows) + "\n", encoding="ascii")


if __name__ == "__main__":
    main()
