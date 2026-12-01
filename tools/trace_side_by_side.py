"""Prints chosen fields of two step traces side by side (docs/notes/trace-recorder.ru.md).

Usage: python tools/trace_side_by_side.py <a> <b> --fields ped_heading,ped_vx [--steps A..B] [--every N]
       [--speed]
--speed adds the horizontal speed of the ped (|ped_vx, ped_vy|) of both traces.
Steps are aligned by the `step` field; only steps both traces have are printed.
"""
import argparse
import math
import sys


def read(path):
    fields, rows = [], {}
    with open(path, encoding="utf-8", errors="replace") as file:
        for line in file:
            if line.startswith("# fields"):
                fields = line.split()[2:]
            elif line.strip() and not line.startswith("#"):
                values = line.split()
                if len(values) == len(fields):
                    record = dict(zip(fields, values))
                    rows[int(record["step"])] = record
    return rows


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("first")
    parser.add_argument("second")
    parser.add_argument("--fields", default="ped_heading")
    parser.add_argument("--steps", default="")
    parser.add_argument("--every", type=int, default=1)
    parser.add_argument("--speed", action="store_true")
    arguments = parser.parse_args()
    a, b = read(arguments.first), read(arguments.second)
    low, _, high = arguments.steps.partition("..")
    low = int(low) if low else -math.inf
    high = int(high) if high else math.inf
    names = [name for name in arguments.fields.split(",") if name]
    steps = [step for step in sorted(a) if step in b and low <= step <= high][::arguments.every]
    header = ["step"] + [f"{name}:{side}" for name in names for side in ("a", "b")]
    if arguments.speed:
        header += ["speed:a", "speed:b"]
    print(" ".join(f"{text:>14}" for text in header))
    for step in steps:
        cells = [str(step)]
        for name in names:
            cells += [a[step].get(name, "-"), b[step].get(name, "-")]
        if arguments.speed:
            for record in (a[step], b[step]):
                cells.append(f"{math.hypot(float(record['ped_vx']), float(record['ped_vy'])):.4f}")
        print(" ".join(f"{cell[:14]:>14}" for cell in cells))
    return 0


if __name__ == "__main__":
    sys.exit(main())
