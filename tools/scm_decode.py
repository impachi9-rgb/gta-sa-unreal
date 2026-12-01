"""Decode main.scm with the parameter layout read from the executable (scm_exe_commands.py).

Usage: python tools/scm_decode.py <main.scm> <commands.tsv> [--from HEX] [--to HEX] [--summary]
       python tools/scm_decode.py <main.scm> <commands.tsv> --mission N [--from HEX] [--to HEX]
       python tools/scm_decode.py <scripts/ammu.scm> <commands.tsv> --streamed [--from HEX] [--to HEX]

Linear decoding of the MAIN block (or a range): each instruction with its typed parameters.
--summary lists the opcodes the range uses with their counts instead. --mission N decodes mission N
from its start, with addresses as the VM reports them for a running mission (mission-local offset
plus 0x30D40, the start of the mission space; the host logs "Scripts: mission <name> at <address>")
and --from/--to in the same addresses. Development aid; it reads
the player's own file and writes nothing into the project.
"""
import argparse
from collections import Counter
from pathlib import Path
import struct

TYPE_SIZES = {1: 4, 2: 2, 3: 2, 4: 1, 5: 2, 6: 4, 7: 6, 8: 6, 9: 8, 10: 2, 11: 2, 12: 6, 13: 6,
              15: 16, 16: 2, 17: 2, 18: 6, 19: 6}


# CTheScripts::ScriptSpace: missions are loaded after the 200000 bytes of MAIN space.
MISSION_SPACE = 0x30D40


# Counts the static walk cannot resolve, read by hand from the disassembly.
OVERRIDES = {
    0x0871: ['C4', 'C14'],   # SWITCH_START 0x47176C: 4 values, then 7 (value, label) pairs
    0x0872: ['C18'],         # SWITCH_CONTINUE: 9 pairs
    0x08DB: ['C2'] + ['T'] * 13,  # SET_MENU_COLUMN 0x4756B4: a title and 12 rows read in a loop
    0x088A: ['C1', 'T', 'T', 'C8'],  # PlayAnimScriptCommand 0x1569460: 8 = [0x1560540] - [0x659622]
    0x05B6: ['I128'],        # 0x48FAEC copies 128 raw bytes (a debug text) past the opcode
}


def expand(text):
    """All event sequences a row describes: '|' separates alternatives, braces nest them."""
    def parse(tokens, i):
        options, current = [], [[]]
        while i < len(tokens):
            t = tokens[i]
            if t == '{':
                inner, i = parse(tokens, i + 1)
                current = [c + o for c in current for o in inner]
            elif t == '}':
                return options + current, i + 1
            elif t == '|':
                options += current
                current = [[]]
                i += 1
                continue
            else:
                current = [c + [t] for c in current]
            if t != '{':
                i += 1
        return options + current, i
    tokens = text.replace('{', ' { ').replace('}', ' } ').replace('|', ' | ').split()
    return parse(tokens, 0)[0]


def load_layouts(path):
    layouts = dict(OVERRIDES)
    for line in Path(path).read_text().splitlines():
        opcode, _, text = line.split('	')
        opcode = int(opcode, 16)
        if text == 'default' or opcode in OVERRIDES:
            continue
        if text == '-':
            layouts[opcode] = []
            continue
        options = [o for o in expand(text) if not any(e in ('loop', 'indirect', 'recursive') or 'None' in e for e in o)]
        layouts[opcode] = max(options, key=len) if options else []
    return layouts


def params_of(events):
    """Typed parameter count, raw byte skips after them, and whether a vararg list follows."""
    count = raw = 0
    for e in events:
        if e[0] in 'CS':
            count += int(e[1:])
        elif e[0] in 'TVG':
            count += 1
        elif e[0] == 'I':
            raw += int(e[1:])
        elif e[0] == 'A':
            return count, raw, True
    return count, raw, False


def read_param(data, ip):
    kind = data[ip]
    ip += 1
    if kind == 14:
        n = data[ip]
        return kind, data[ip + 1:ip + 1 + n], ip + 1 + n
    if kind in (9, 15):
        size = TYPE_SIZES[kind]
        return kind, data[ip:ip + size], ip + size
    if kind not in TYPE_SIZES:
        raise ValueError(f'bad parameter type {kind} at {ip - 1:x}')
    size = TYPE_SIZES[kind]
    raw = data[ip:ip + size]
    value = {1: '<i', 2: '<H', 3: '<H', 4: '<b', 5: '<h', 6: '<f', 10: '<H', 11: '<H', 16: '<H', 17: '<H'}.get(kind)
    return kind, (struct.unpack(value, raw)[0] if value else raw.hex()), ip + size


def decode(data, layouts, ip):
    start = ip
    word = struct.unpack_from('<H', data, ip)[0]
    opcode = word & 0x7FFF
    ip += 2
    if opcode not in layouts:
        raise ValueError(f'{start:x}: opcode {opcode:04X} unknown to the exe')
    count, raw, varargs = params_of(layouts[opcode])
    params = []
    if raw:
        params.append(('raw', data[ip:ip + raw].hex()))
        ip += raw
    for _ in range(count):
        kind, value, ip = read_param(data, ip)
        params.append((kind, value))
    if varargs:
        while data[ip] != 0:
            kind, value, ip = read_param(data, ip)
            params.append((kind, value))
        ip += 1
    return start, word, params, ip


def check_all(data, layouts, main_start, info, scripts):
    count = info[2]
    offsets = struct.unpack_from(f'<{count}I', data, find_chunk(data, 1) + 24)
    bounds = list(offsets) + [len(data)]
    ranges = [('MAIN', data, main_start, info[0])]
    ranges += [(f'mission {k}', data, bounds[k], bounds[k + 1]) for k in range(count)]
    for path in sorted(scripts.glob('*.scm')):
        blob = path.read_bytes()
        ranges.append((path.name, blob, 0, len(blob)))
    failures = 0
    instructions = 0
    for name, blob, start, end in ranges:
        ip = start
        try:
            while ip < end:
                # Streamed scripts are padded to 2 KB sectors with zeros after the last instruction.
                if blob is not data and not any(blob[ip:end]):
                    break
                _, _, _, ip = decode(blob, layouts, ip)
                instructions += 1
        except (ValueError, IndexError, struct.error) as error:
            failures += 1
            print(f'{name}: {error}')
    print(f'{len(ranges)} ranges, {instructions} instructions, {failures} failed')


def find_chunk(data, index):
    ip = 0
    while data[ip:ip + 3] == b'\x02\x00\x01':
        if data[ip + 7] == index:
            return ip
        ip = struct.unpack_from('<I', data, ip + 3)[0]
    raise ValueError(f'no chunk {index}')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('scm', type=Path)
    parser.add_argument('commands', type=Path)
    parser.add_argument('--from', dest='start', type=lambda s: int(s, 16))
    parser.add_argument('--to', type=lambda s: int(s, 16))
    parser.add_argument('--summary', action='store_true')
    parser.add_argument('--mission', type=int, help='decode this mission (VM addresses, 0x30D40 + offset)')
    parser.add_argument('--check-all', type=Path, metavar='SCRIPTS_DIR',
                        help='decode every mission and every streamed script in SCRIPTS_DIR; report failures')
    parser.add_argument('--streamed', action='store_true',
                        help='the file is a streamed script (scripts/*.scm: no header, offsets from 0)')
    parser.add_argument('--names', type=Path, metavar='eScriptCommands.h',
                        help="gta-reversed's command enum: print names next to opcodes (a name map only)")
    args = parser.parse_args()
    names = {}
    if args.names:
        import re
        for match in re.finditer(r'COMMAND_(\w+)\s*=\s*(0x[0-9A-Fa-f]+)', args.names.read_text()):
            names[int(match.group(2), 16)] = match.group(1)
    data = args.scm.read_bytes()
    layouts = load_layouts(args.commands)
    if args.streamed:
        # A streamed script: code from offset 0, padded to 2 KB sectors with zeros.
        ip = args.start or 0
        end = args.to if args.to is not None else len(data)
        while ip < end and any(data[ip:end]):
            at, word, params, ip = decode(data, layouts, ip)
            text = ' '.join(f'{k}:{v}' for k, v in params)
            name = names.get(word & 0x7FFF, '')
            print(f'{at:06x} {"!" if word & 0x8000 else " "}{word & 0x7FFF:04X} {name + " " if name else ""}{text}')
        return
    # Chunks: GOTO next; index byte. Walk to the main code.
    ip = 0
    info = None
    while data[ip:ip + 3] == b'\x02\x00\x01':
        nxt = struct.unpack_from('<I', data, ip + 3)[0]
        if data[ip + 7] == 1:
            info = struct.unpack_from('<IIHHI', data, ip + 8)
        ip = nxt
    main_size = info[0]
    if args.check_all:
        check_all(data, layouts, ip, info, args.check_all)
        return
    if args.mission is not None:
        count = info[2]
        offsets = struct.unpack_from(f'<{count}I', data, find_chunk(data, 1) + 24)
        base = offsets[args.mission]
        end = offsets[args.mission + 1] if args.mission + 1 < count else len(data)
        ip = base
        while ip < end:
            at, word, params, ip = decode(data, layouts, ip)
            vm = at - base + MISSION_SPACE
            if (args.start is None or vm >= args.start) and (args.to is None or vm < args.to):
                text = ' '.join(f'{k}:{v}' for k, v in params)
                name = names.get(word & 0x7FFF, '')
                print(f'{vm:06x} {"!" if word & 0x8000 else " "}{word & 0x7FFF:04X} {name + " " if name else ""}{text}')
        return
    start = args.start if args.start is not None else ip
    end = args.to if args.to is not None else main_size
    counts = Counter()
    ip = start
    while ip < end:
        at, word, params, ip = decode(data, layouts, ip)
        counts[word & 0x7FFF] += 1
        if not args.summary:
            text = ' '.join(f'{k}:{v}' for k, v in params)
            name = names.get(word & 0x7FFF, '')
            print(f'{at:06x} {"!" if word & 0x8000 else " "}{word & 0x7FFF:04X} {name + " " if name else ""}{text}')
    if args.summary:
        print(f'main code {start:x}..{end:x}, info {info}')
        for opcode, n in sorted(counts.items()):
            print(f'{opcode:04X} {n}')


if __name__ == '__main__':
    main()
