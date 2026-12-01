"""Story coverage map: per mission of main.scm, the commands it uses and how far the port runs them.

Usage: python tools/story_coverage.py [--content DIR] [--commands TSV] [--names H] [--ported EXE]
       [--out docs/notes/story-coverage.ru.md] [--detail N] [--mission NAME]

For each mission (story order first, then the rest in mission-array order) the tool decodes its
block linearly with the executable's parameter layouts (scm_decode.py) and classifies every
distinct command:

  vm       the interpreter runs it and it asks nothing of the game world;
  host     the interpreter runs it and every ScriptWorld method it calls is overridden by the
           Unreal host (Source/SaUnreal) without a NotPorted error;
  partial  some of its world methods are host-overridden, others are neutral defaults or stubs;
  default  it runs in the interpreter, but the world methods it calls are only the neutral
           defaults of Source/SaGameCore (the host logs them as missing) or host stubs that log
           "not ported";
  missing  the interpreter has no handler (the script stops on it).

The ported list comes from `script_vm_layouts --list` (the VM's own registration); the world
calls of each handler and the host overrides are read statically from the sources, so a host
override that is only partly faithful still counts as "host" (the notes per system say what is
missing inside it). Mission titles are the label of its REGISTER_MISSION_PASSED, read from
american.gxt. With --mission NAME the tool prints that mission's commands instead of writing the
note. Development aid; it reads the player's own files and writes only the note.
"""
import argparse
from collections import Counter
from pathlib import Path
import re
import struct
import subprocess
import zlib

import scm_decode as d
import scm_mission_commands as smc
from sa_paths import lookup as sa_lookup, sa_path_or  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
CORE = ROOT / 'Source' / 'SaGameCore'
HOST = ROOT / 'Source' / 'SaUnreal'

# Story order of the strands as the game opens them (Los Santos first). Missions not named here
# follow in mission-array order: the array groups missions by strand, which is close to the
# story order but not the same.
STORY = [
    'INTRO', 'INTRO1', 'INTRO2', 'SWEET1', 'SWEET1B', 'SWEET3', 'SWEET2', 'SWEET4', 'HOODS5',
    'SWEET6', 'SWEET7', 'TWAR7', 'SMOKE2', 'SMOKE3', 'DRUGS1', 'GUNS1', 'RYDER3', 'RYDER2',
    'MUSIC1', 'MUSIC2', 'MUSIC3', 'MUSIC5', 'CPRACE', 'CRASH1', 'DRUGS3', 'CRASH4', 'CESAR1',
    'DRUGS4', 'LA1FIN2',
]
# Not story missions: the startup scripts and the empty slot.
NOT_MISSIONS = {'INITIAL', 'INITIL2', 'NONE'}


def ported_commands(exe):
    out = subprocess.run([str(exe), '--list'], capture_output=True, text=True, check=True).stdout
    return {int(line, 16) for line in out.split()}


# --- The interpreter's handlers and the world methods they call -------------------------------

def strip_comments(text):
    text = re.sub(r'/\*.*?\*/', '', text, flags=re.S)
    return re.sub(r'//[^\n]*', '', text)


def function_bodies(text):
    """Top-level functions of a command file: name -> body text (brace-matched)."""
    bodies = {}
    commands = re.compile(r'\b(?:CMD|SCM_COMMAND)\((\w+)\)\s*\{')
    plain = re.compile(r'\n(?:static\s+)?[\w:<>,\*&]+(?:\s+[\w:<>,\*&]+)*?\s+[\*&]?(\w+)\s*\([^;{)]*\)[^;{]*\{')
    matches = list(commands.finditer(text))
    matches += [m for m in plain.finditer(text) if not re.match(r'\n(?:CMD|SCM_COMMAND)\b', m.group(0))]
    for match in matches:
        name = match.group(1)
        if name in ('if', 'for', 'while', 'switch', 'namespace', 'CMD', 'SCM_COMMAND'):
            continue
        depth = 0
        i = match.end() - 1
        start = i
        while i < len(text):
            if text[i] == '{':
                depth += 1
            elif text[i] == '}':
                depth -= 1
                if depth == 0:
                    break
            i += 1
        bodies.setdefault(name, text[start:i + 1])
    return bodies


def registrations(text):
    pairs = re.findall(r'\{\s*0x([0-9A-Fa-f]{4})\s*,\s*(\w+)\s*\}', text)
    pairs += re.findall(r'Register\(\s*0x([0-9A-Fa-f]{4})\s*,\s*(\w+)\s*\)', text)
    return [(int(code, 16), name) for code, name in pairs]


WORLD_CALL = re.compile(r'world\.(\w+)->(\w+)\s*\(')
CALL = re.compile(r'\b(\w+)\s*\(')


def match_brace(text, i):
    depth = 0
    while i < len(text):
        depth += text[i] == '{'
        depth -= text[i] == '}'
        if depth == 0:
            return i
        i += 1
    return len(text) - 1


IF_COMMAND = re.compile(r'if \(((?:\s*(?:\|\|)?\s*command == 0x[0-9A-Fa-f]+)+)\s*\)\s*\{')


def segment_if_chain(body, opcode):
    """`if (command == A) {..} else if (command == B) {..} else {..}`: the branch for opcode."""
    match = IF_COMMAND.search(body)
    if not match:
        return None
    head = body[:match.start()]
    branches = []
    at = match
    while at:
        codes = {int(c, 16) for c in re.findall(r'0x([0-9A-Fa-f]+)', at.group(1))}
        end = match_brace(body, at.end() - 1)
        branches.append((codes, body[at.end():end]))
        tail = body[end + 1:]
        following = re.match(r'\s*else\s*', tail)
        if not following:
            return head + next((b for c, b in branches if opcode in c), '') + tail
        rest = tail[following.end():]
        nxt = IF_COMMAND.match(rest)
        if nxt:
            body, at = rest, nxt
            continue
        if rest.startswith('{'):
            close = match_brace(rest, 0)
            chosen = next((b for c, b in branches if opcode in c), rest[1:close])
            return head + chosen + rest[close + 1:]
        return None
    return None


def segment_for(body, opcode):
    """The part of a handler that runs for one opcode when it branches on `command`."""
    if 'switch (command)' not in body:
        chained = segment_if_chain(body, opcode) if 'command ==' in body else None
        return chained if chained is not None else body
    head, _, rest = body.partition('switch (command)')
    cases = re.split(r'\n\s*(case 0x[0-9A-Fa-f]+:|default:)', rest)
    chosen, default = None, None
    current = []
    for part in cases:
        if part.startswith('case ') or part == 'default:':
            current.append(part)
            continue
        labels = current
        current = []
        if not labels:
            continue
        if any(int(label[5:-1], 16) == opcode for label in labels if label.startswith('case ')):
            chosen = part
        if 'default:' in labels:
            default = part
    return head + (chosen if chosen is not None else (default or rest))


def world_calls(bodies, name, opcode, seen=None):
    seen = seen if seen is not None else set()
    if name in seen or name not in bodies:
        return set()
    seen.add(name)
    body = segment_for(bodies[name], opcode)
    calls = set(WORLD_CALL.findall(body))
    for callee in CALL.findall(body):
        if callee in bodies and callee != name:
            calls |= world_calls(bodies, callee, opcode, seen)
    return calls


def core_handlers():
    """Opcode -> the world methods its handler calls. Handlers live in anonymous namespaces, so
    names repeat across files: each file's registrations resolve against that file's bodies."""
    helpers = function_bodies(strip_comments((CORE / 'Private' / 'ScriptCommandHelpers.h').read_text(encoding='utf-8')))
    result = {}
    for path in sorted((CORE / 'Private').glob('ScriptCommands*.cpp')):
        text = strip_comments(path.read_text(encoding='utf-8'))
        bodies = dict(helpers)
        bodies.update(function_bodies(text))
        for opcode, handler in registrations(text):
            result[opcode] = world_calls(bodies, handler, opcode)
    return result


# --- The ScriptWorld interfaces and the host's overrides --------------------------------------

def interface_members():
    text = (CORE / 'Public' / 'ScriptWorld.h').read_text(encoding='utf-8')
    return {member: cls for cls, member in re.findall(r'(Script\w+)\*\s*(\w+)\{\}', text)}


def host_overrides():
    """Interface class -> {method: 'host' | 'stub'} for the Unreal host's classes."""
    result = {}
    for path in list((HOST / 'Private').glob('SaScript*.cpp')) + list((HOST / 'Private').glob('SaBootstrapScripts*.cpp')):
        text = strip_comments(path.read_text(encoding='utf-8'))
        for match in re.finditer(r'class\s+[\w:]+\s*(?:final\s*)?:\s*public\s+sa::scm::(Script\w+)\s*\{', text):
            cls = match.group(1)
            depth, i = 0, match.end() - 1
            while i < len(text):
                depth += text[i] == '{'
                depth -= text[i] == '}'
                if depth == 0:
                    break
                i += 1
            body = text[match.end():i]
            for method in re.finditer(r'(\w+)\s*\([^;{]*\)\s*(?:const\s*)?override\s*\{', body):
                depth, j = 0, method.end() - 1
                while j < len(body):
                    depth += body[j] == '{'
                    depth -= body[j] == '}'
                    if depth == 0:
                        break
                    j += 1
                code = body[method.end():j]
                # A stub: it only logs "not ported", or does nothing / answers a constant.
                trivial = re.fullmatch(r'\s*(?:return\s+(?:true|false|nullptr|-?[0-9][\w\.]*|\{\})\s*;)?\s*', code) is not None
                logs = re.search(r'NotPorted|LogOnce', code) is not None and code.count(';') <= 3
                state = 'stub' if logs else 'noop' if trivial else 'host'
                previous = result.setdefault(cls, {}).get(method.group(1))
                if previous != 'host':
                    result[cls][method.group(1)] = state
    return result


def classify(opcode, ported, calls, members, overrides):
    if opcode not in ported:
        return 'missing', []
    if not calls:
        return 'vm', []
    gaps = []
    hits = noops = 0
    for member, method in sorted(calls):
        state = overrides.get(members.get(member, ''), {}).get(method)
        if state == 'host':
            hits += 1
        elif state == 'noop':
            noops += 1
            gaps.append(f'{member}.{method} (пусто)')
        else:
            gaps.append(f'{member}.{method}' + (' (заглушка)' if state == 'stub' else ''))
    if not gaps:
        return 'host', []
    if hits + noops == len(calls) and noops:
        return 'noop', gaps
    return ('partial' if hits or noops else 'default'), gaps


# --- GXT titles ---------------------------------------------------------------------------------

def gxt_texts(path):
    data = Path(path).read_bytes()
    texts = {}
    assert data[4:8] == b'TABL'
    size = struct.unpack_from('<I', data, 8)[0]
    for e in range(size // 12):
        name = data[12 + e * 12:20 + e * 12].split(b'\0')[0].decode()
        offset = struct.unpack_from('<I', data, 20 + e * 12)[0]
        if name != 'MAIN':
            offset += 8
        assert data[offset:offset + 4] == b'TKEY'
        keys = struct.unpack_from('<I', data, offset + 4)[0]
        tdat = offset + 8 + keys
        assert data[tdat:tdat + 4] == b'TDAT'
        for k in range(keys // 8):
            at, crc = struct.unpack_from('<II', data, offset + 8 + k * 8)
            start = tdat + 8 + at
            end = data.index(b'\0', start)
            texts.setdefault(crc, data[start:end].decode('latin-1'))
    return texts


def gxt_key(key):
    return zlib.crc32(key.upper().encode()) ^ 0xFFFFFFFF


# --- Missions ---------------------------------------------------------------------------------

def decode_missions(data, layouts):
    bounds = smc.missions(data)
    result = []
    for k in range(len(bounds) - 1):
        ip = bounds[k]
        counts = Counter()
        title = big = None
        while ip < bounds[k + 1]:
            _, word, params, ip = d.decode(data, layouts, ip)
            opcode = word & 0x7FFF
            if opcode == 0x03A4 and title is None:
                title = bytes(params[0][1]).split(b'\0')[0].decode()
            if opcode == 0x0318 and big is None and params and params[0][0] in (9, 14, 15):
                big = bytes(params[0][1]).split(b'\0')[0].decode(errors='replace')
            counts[opcode] += 1
        result.append({'index': k, 'name': title or f'#{k}', 'title_key': big, 'counts': counts})
    return result


def story_order(missions):
    by_name = {m['name']: m for m in missions}
    ordered = [by_name[name] for name in STORY if name in by_name]
    ordered += [m for m in missions if m['name'] not in STORY and m['name'] not in NOT_MISSIONS]
    return ordered


STATE_RU = {'vm': 'VM', 'host': 'хост', 'noop': 'пусто', 'partial': 'частично', 'default': 'умолчание', 'missing': 'нет'}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--content', type=Path, default=sa_lookup("SA_CONTENT_ROOT"))
    parser.add_argument('--commands', type=Path, default=ROOT / 'build' / 'headless' / 'script_vm_oracle' / 'commands.tsv')
    parser.add_argument('--names', type=Path, default=sa_path_or("SA_GTA_REVERSED", Path("SA_GTA_REVERSED-not-set")) / "source/game_sa/Enums/eScriptCommands.h")
    parser.add_argument('--ported', type=Path, default=ROOT / 'build' / 'headless' / 'Release' / 'script_vm_layouts.exe')
    parser.add_argument('--out', type=Path, default=ROOT / 'docs' / 'notes' / 'story-coverage.ru.md')
    parser.add_argument('--detail', type=int, default=12, help='missions in story order that get a full command list')
    parser.add_argument('--mission', help='print one mission and write nothing')
    args = parser.parse_args()

    data = (args.content / 'data' / 'script' / 'main.scm').read_bytes()
    layouts = d.load_layouts(args.commands)
    names = smc.command_names(args.names)
    ported = ported_commands(args.ported)
    handlers = core_handlers()
    members = interface_members()
    overrides = host_overrides()
    texts = gxt_texts(args.content / 'text' / 'american.gxt')
    missions = story_order(decode_missions(data, layouts))

    def title(m):
        key = m['title_key']
        return texts.get(gxt_key(key), '') if key else ''

    def rows(m):
        out = []
        for opcode, n in sorted(m['counts'].items()):
            state, gaps = classify(opcode, ported, handlers.get(opcode, set()), members, overrides)
            out.append((opcode, names.get(opcode, '?'), n, state, gaps))
        return out

    if args.mission:
        for m in missions:
            if m['name'] == args.mission:
                for opcode, name, n, state, gaps in rows(m):
                    print(f'{opcode:04X} {name:40} {n:5} {state:8} {", ".join(gaps)}')
        return

    lines = [
        '# Покрытие сюжетных миссий командами SCM',
        '',
        'Сгенерировано `python tools/story_coverage.py` (не править руками; перегенерировать после',
        'переноса команд). Миссии — блоки `main.scm` пользователя, разобранные линейно по раскладкам',
        'параметров exe; streamed scripts, которые миссия запускает, не учитываются. Порядок —',
        'сюжетный для Лос-Сантоса (список `STORY` в инструменте), дальше — порядок массива миссий.',
        '',
        'Состояние команды: **VM** — интерпретатор, миру ничего не нужно; **хост** — все методы',
        'ScriptWorld, которые она зовёт, переопределены в `Source/SaUnreal` (полнота самого метода — в',
        'заметке системы); **пусто** — хост переопределил методы пустым телом или константой (верно,',
        'если системы нет и не нужно, например стриминг при загруженном уровне; иначе — тихая',
        'заглушка, см. список ниже); **частично** — часть методов только нейтральные умолчания;',
        '**умолчание** — в интерпретаторе есть, но мир отвечает умолчанием ядра (в логе хоста — «not',
        'implemented by the host») или заглушкой NotPorted; **нет** — в интерпретаторе нет (скрипт',
        'останавливается на ней).',
        '',
        '«Готово» — доля различных команд миссии в состоянии VM или хост; «в VM» — доля, которую',
        'интерпретатор хотя бы исполняет. Названия — текст ключа REGISTER_MISSION_PASSED в american.gxt.',
        '',
        '| # | Миссия | Название | Команд | Готово | В VM | Нет в VM | Умолч./частично | Пусто |',
        '|---|---|---|---|---|---|---|---|---|',
    ]
    total_states = Counter()
    for pos, m in enumerate(missions, 1):
        states = Counter(state for *_, state, _ in rows(m))
        total = sum(states.values())
        done = states['vm'] + states['host']
        in_vm = total - states['missing']
        lines.append(f'| {pos} | {m["name"]} ({m["index"]}) | {title(m)} | {total} | {100 * done / total:.0f} % | '
                     f'{100 * in_vm / total:.0f} % | {states["missing"]} | {states["default"] + states["partial"]} | {states["noop"]} |')
        total_states.update(states)
    lines += ['', f'Всего различных пар «миссия — команда»: {sum(total_states.values())}; '
              + ', '.join(f'{STATE_RU[k]} {v}' for k, v in sorted(total_states.items())), '']
    lines += ['## Недостающее в первых миссиях', '',
              'Команды не в состоянии VM/хост, с числом использований в миссии и методами мира без хоста.', '']
    for m in missions[:args.detail]:
        lines.append(f'### {m["name"]} — {title(m)}')
        lines.append('')
        gaps = [r for r in rows(m) if r[3] not in ('vm', 'host')]
        if not gaps:
            lines += ['Все команды исполняются.', '']
            continue
        for opcode, name, n, state, missing in gaps:
            extra = f' — {", ".join(missing)}' if missing else ''
            lines.append(f'- `{opcode:04X}` {name} ×{n}: {STATE_RU[state]}{extra}')
        lines.append('')
    args.out.write_text('\n'.join(lines) + '\n', encoding='utf-8')
    print(f'wrote {args.out}')


if __name__ == '__main__':
    main()
