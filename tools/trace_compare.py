#!/usr/bin/env python3
"""Compares two step traces (docs/notes/trace-recorder.ru.md).

The traces are aligned by their `step` field. For every compared field the report gives the
first step where the two differ by more than the tolerance and the largest difference. The
exit code is 0 when nothing differs, 1 on a difference (a field, or steps only one trace
has) and 2 when a file cannot be read as a trace.

    trace_compare.py original.txt port.txt
    trace_compare.py a.txt b.txt --tolerance 1e-4 --field-tolerance "cam_*=1e-3" --ignore "pad_*"
"""
import argparse
import fnmatch
import math
import struct
import sys

# Fields written as integers; every other field is a float32.
INTEGER_FIELDS = {"step", "frame", "time_ms", "step_ms", "ped", "ped_move_state", "ped_in_vehicle", "veh_model", "cam_mode",
                  # Version 2.
                  "weapon_type", "weapon_slot", "weapon_state", "weapon_clip", "weapon_ammo", "weapon_timer",
                  "ped_duck", "ped_free_aim", "ped_target", "ped_anim", "ped_anim_group", "cam_zoom", "cam_transition"}
# Angles in radians: 3.14 and -3.14 are next to each other.
ANGLE_FIELDS = {"ped_heading", "ped_aim_heading", "cam_beta"}
# The absolute clocks differ between two runs by where they started.
DEFAULT_IGNORED = "frame,time_ms"


class TraceError(Exception):
    pass


def is_integer(field):
    return field in INTEGER_FIELDS or field.startswith("pad_")


def parse_float(token):
    # MSVC prints a NaN as nan, -nan or -nan(ind).
    if "nan" in token.lower():
        return math.nan
    value = float(token)
    # The value as the float32 it was written from.
    try:
        return struct.unpack("<f", struct.pack("<f", value))[0]
    except OverflowError:
        return math.copysign(math.inf, value)


def read_trace(path):
    fields = None
    records = {}
    try:
        with open(path, "r", encoding="utf-8") as file:
            lines = file.read().splitlines()
    except OSError as error:
        raise TraceError(f"{path}: {error.strerror}")
    if not lines or lines[0].split()[:2] != ["#", "sa-trace"] or lines[0].split()[2:3] not in (["1"], ["2"]):
        raise TraceError(f"{path}: the first line is not '# sa-trace 1' or '# sa-trace 2'")
    for number, line in enumerate(lines, 1):
        if line.startswith("# fields "):
            fields = line.split()[2:]
            if "step" not in fields:
                raise TraceError(f"{path}: the fields have no 'step'")
            continue
        if not line.strip() or line.startswith("#"):
            continue
        if fields is None:
            raise TraceError(f"{path}:{number}: a record before the '# fields' line")
        tokens = line.split()
        if len(tokens) != len(fields):
            raise TraceError(f"{path}:{number}: {len(tokens)} values for {len(fields)} fields")
        try:
            record = {field: int(token) if is_integer(field) else parse_float(token)
                      for field, token in zip(fields, tokens)}
        except ValueError as error:
            raise TraceError(f"{path}:{number}: {error}")
        if record["step"] in records:
            raise TraceError(f"{path}:{number}: step {record['step']} is repeated")
        records[record["step"]] = record
    if fields is None:
        raise TraceError(f"{path}: no '# fields' line")
    return fields, records


def difference(field, a, b):
    if is_integer(field):
        return abs(a - b)
    if math.isnan(a) or math.isnan(b):
        return 0.0 if math.isnan(a) and math.isnan(b) else math.inf
    if a == b:
        return 0.0
    delta = abs(a - b)
    if field in ANGLE_FIELDS and math.isfinite(delta):
        delta = math.fmod(delta, 2.0 * math.pi)
        delta = min(delta, 2.0 * math.pi - delta)
    return delta


def matches(field, patterns):
    return any(fnmatch.fnmatchcase(field, pattern) for pattern in patterns)


def show(field, value):
    return str(value) if is_integer(field) else f"{value:.9g}"


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("first")
    parser.add_argument("second")
    parser.add_argument("--tolerance", type=float, default=0.0,
                        help="largest allowed absolute difference of a float field (default 0: the same float)")
    parser.add_argument("--field-tolerance", action="append", default=[], metavar="PATTERN=VALUE",
                        help="tolerance of the fields matching a pattern (ped_*=1e-4); the last match wins; "
                             "integer fields are exact unless a pattern names them")
    parser.add_argument("--ignore", default=DEFAULT_IGNORED, metavar="PATTERNS",
                        help=f"comma-separated field patterns not compared (default {DEFAULT_IGNORED})")
    parser.add_argument("--only", default="", metavar="PATTERNS", help="compare only the fields matching these patterns")
    parser.add_argument("--steps", default="", metavar="FIRST..LAST",
                        help="compare only the steps of the first trace in this range")
    parser.add_argument("--offset", type=int, default=0,
                        help="step N of the first trace is compared with step N + OFFSET of the second")
    arguments = parser.parse_args()

    try:
        fields_a, records_a = read_trace(arguments.first)
        fields_b, records_b = read_trace(arguments.second)
        field_tolerances = []
        for item in arguments.field_tolerance:
            pattern, separator, value = item.partition("=")
            if not separator:
                raise TraceError(f"--field-tolerance {item}: expected PATTERN=VALUE")
            field_tolerances.append((pattern, float(value)))
    except (TraceError, ValueError) as error:
        print(f"error: {error}", file=sys.stderr)
        return 2

    ignored = [pattern for pattern in arguments.ignore.split(",") if pattern]
    only = [pattern for pattern in arguments.only.split(",") if pattern]
    different = False

    missing = [field for field in fields_a if field not in fields_b] + [field for field in fields_b if field not in fields_a]
    if missing:
        different = True
        print(f"fields only one trace has: {' '.join(missing)}")
    compared = [field for field in fields_a
                if field in fields_b and field != "step" and not matches(field, ignored) and (not only or matches(field, only))]

    def tolerance(field):
        result = 0.0 if is_integer(field) else arguments.tolerance
        for pattern, value in field_tolerances:
            if fnmatch.fnmatchcase(field, pattern):
                result = value
        return result

    if arguments.steps:
        low, _, high = arguments.steps.partition("..")
        low = int(low) if low else -math.inf
        high = int(high) if high else math.inf
        records_a = {step: record for step, record in records_a.items() if low <= step <= high}
        records_b = {step: record for step, record in records_b.items()
                     if low <= step - arguments.offset <= high}
    steps = sorted(step for step in records_a if step + arguments.offset in records_b)
    only_a = sorted(step for step in records_a if step + arguments.offset not in records_b)
    only_b = sorted(step for step in records_b if step - arguments.offset not in records_a)
    print(f"{arguments.first}: {len(records_a)} steps; {arguments.second}: {len(records_b)} steps; "
          f"{len(steps)} compared, {len(compared)} fields")
    if not steps:
        print("the traces have no step in common")
        return 1
    for name, extra in ((arguments.first, only_a), (arguments.second, only_b)):
        if extra:
            different = True
            print(f"steps only in {name}: {len(extra)} ({extra[0]}..{extra[-1]})")

    rows = []
    for field in compared:
        allowed = tolerance(field)
        first = None
        worst = (0.0, None)
        count = 0
        for step in steps:
            a = records_a[step][field]
            b = records_b[step + arguments.offset][field]
            delta = difference(field, a, b)
            if delta > worst[0]:
                worst = (delta, step)
            if delta > allowed:
                count += 1
                if first is None:
                    first = (step, a, b)
        if first is not None:
            rows.append((field, allowed, first, worst, count))

    if rows:
        different = True
        print(f"{'field':<16}{'tolerance':>10}  {'first step':>10}  {'first':>16}  {'second':>16}  "
              f"{'largest':>14}  {'at step':>8}  {'steps':>6}")
        for field, allowed, (step, a, b), (delta, worst_step), count in rows:
            print(f"{field:<16}{allowed:>10.3g}  {step:>10}  {show(field, a):>16}  {show(field, b):>16}  "
                  f"{delta:>14.9g}  {worst_step:>8}  {count:>6}")
        print(f"{len(rows)} of {len(compared)} fields differ")
    else:
        print("no field differs" + ("" if not different else " in the steps both traces have"))
    return 1 if different else 0


if __name__ == "__main__":
    sys.exit(main())
