"""List the commands a set of missions in main.scm uses, by name, with counts.

Usage: python tools/scm_mission_commands.py <main.scm> <commands.tsv> <names.h> MISSION [MISSION...]
       [--filter REGEX] [--per-mission]

MISSION is a mission's SCRIPT_NAME (INTRO, SWEET1) or its index. The commands come from a linear
decode of each mission's block (scm_decode.py with the executable's parameter layouts); names
come from gta-reversed's eScriptCommands.h (a name map only). --filter keeps names matching the
regular expression (for example 'CHAR|TASK|CAR_RECORDING|TRAIN|MISSION_AUDIO|BEAT').
Development aid: it reads the player's own file and writes nothing.
"""
import argparse
from collections import Counter
from pathlib import Path
import re
import struct

import scm_decode as d


def command_names(path):
    names = {}
    for match in re.finditer(r'COMMAND_(\w+)\s*=\s*(0x[0-9A-Fa-f]+)', Path(path).read_text()):
        names[int(match.group(2), 16)] = match.group(1)
    return names


def missions(data):
    ip = 0
    info = None
    while data[ip:ip + 3] == b'\x02\x00\x01':
        if data[ip + 7] == 1:
            info = struct.unpack_from('<IIHHI', data, ip + 8)
        ip = struct.unpack_from('<I', data, ip + 3)[0]
    count = info[2]
    offsets = struct.unpack_from(f'<{count}I', data, d.find_chunk(data, 1) + 24)
    return list(offsets) + [len(data)]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('scm', type=Path)
    parser.add_argument('commands', type=Path)
    parser.add_argument('names', type=Path)
    parser.add_argument('missions', nargs='+')
    parser.add_argument('--filter')
    parser.add_argument('--per-mission', action='store_true')
    args = parser.parse_args()
    data = args.scm.read_bytes()
    layouts = d.load_layouts(args.commands)
    names = command_names(args.names)
    bounds = missions(data)
    total = Counter()
    for wanted in args.missions:
        found = None
        for k in range(len(bounds) - 1):
            ip = bounds[k]
            counts = Counter()
            title = None
            while ip < bounds[k + 1]:
                _, word, params, ip = d.decode(data, layouts, ip)
                opcode = word & 0x7FFF
                if opcode == 0x03A4 and title is None:
                    title = bytes(params[0][1]).split(b'\0')[0].decode()
                counts[opcode] += 1
            if wanted == title or wanted == str(k):
                found = (k, title, counts)
                break
        if not found:
            print(f'{wanted}: no such mission')
            continue
        k, title, counts = found
        total.update(counts)
        if args.per_mission:
            print(f'== {k} {title}')
            show(counts, names, args.filter)
    if not args.per_mission:
        show(total, names, args.filter)


def show(counts, names, pattern):
    for opcode, n in sorted(counts.items()):
        name = names.get(opcode, '?')
        if pattern and not re.search(pattern, name):
            continue
        print(f'{opcode:04X} {name} {n}')


if __name__ == '__main__':
    main()
