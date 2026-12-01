"""List the commands of streamed scripts (and optionally the MAIN block) that the port lacks.

Usage: python tools/scm_script_coverage.py <commands.tsv> <ported.txt> <names.h> SCRIPT.scm [...]
       [--main main.scm] [--per-script]

ported.txt is the output of `script_vm_layouts --list` (one hex opcode per line). Names come from
gta-reversed's eScriptCommands.h (a name map only). Streamed scripts are decoded linearly to the
zero padding of their last sector; --main adds the MAIN block of main.scm. Development aid: it
reads the player's own files and writes nothing.
"""
import argparse
from collections import Counter
from pathlib import Path
import struct

import scm_decode as d
from scm_mission_commands import command_names


def decode_counts(blob, start, end, layouts):
    counts = Counter()
    ip = start
    while ip < end:
        if not any(blob[ip:end]):
            break
        _, word, _, ip = d.decode(blob, layouts, ip)
        counts[word & 0x7FFF] += 1
    return counts


def main_block(data):
    ip = 0
    info = None
    while data[ip:ip + 3] == b'\x02\x00\x01':
        if data[ip + 7] == 1:
            info = struct.unpack_from('<IIHHI', data, ip + 8)
        ip = struct.unpack_from('<I', data, ip + 3)[0]
    return ip, info[0]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('commands', type=Path)
    parser.add_argument('ported', type=Path)
    parser.add_argument('names', type=Path)
    parser.add_argument('scripts', nargs='*', type=Path)
    parser.add_argument('--main', type=Path)
    parser.add_argument('--per-script', action='store_true')
    args = parser.parse_args()
    layouts = d.load_layouts(args.commands)
    ported = {int(line, 16) for line in args.ported.read_text().split() if line}
    names = command_names(args.names)
    ranges = []
    if args.main:
        data = args.main.read_bytes()
        start, end = main_block(data)
        ranges.append(('MAIN', data, start, end))
    for path in args.scripts:
        blob = path.read_bytes()
        ranges.append((path.stem, blob, 0, len(blob)))
    users = {}
    total = Counter()
    for name, blob, start, end in ranges:
        counts = decode_counts(blob, start, end, layouts)
        missing = {op: n for op, n in counts.items() if op not in ported}
        total.update(missing)
        for op in missing:
            users.setdefault(op, []).append(name)
        if args.per_script:
            print(f'== {name}: {len(counts)} commands, {len(missing)} not ported')
    for op, n in sorted(total.items()):
        print(f'{op:04X} {names.get(op, "?")} {n} {",".join(users[op])}')
    print(f'{len(total)} commands not ported')


if __name__ == '__main__':
    main()
