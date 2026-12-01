"""Lists UE_LOG / UE_CLOG calls whose arguments may change state.

A Shipping build (NO_LOGGING) compiles every UE_LOG below Fatal to nothing, arguments included:
a call such as UE_LOG(..., *Recorder.Finish(...)) then never runs Finish. This scans the host's
sources and prints the calls whose arguments contain an assignment, ++/--, or a call to a function
whose name reads like an action (Finish, Save, Write, Pop, Add, ...). Each hit is to be read by
hand: the scan is a heuristic, not a proof.

    python tools/shipping_log_audit.py            Source/SaUnreal
    python tools/shipping_log_audit.py --all      every call with a function call in its arguments
Exit code 1 when something is flagged.
"""
import argparse
import pathlib
import re
import sys

ACTION = re.compile(
    r"\b(Finish\w*|Save\w*|Write\w*|Flush\w*|Pop\w*|Take\w*|Consume\w*|Reset\w*|Clear\w*|Add\w*|Remove\w*|"
    r"Update\w*|Step\w*|Tick\w*|Start\w*|Stop\w*|Load\w*|Run\w*|Apply\w*|Set[A-Z]\w*|Create\w*|Make\w*|"
    r"Build\w*|Next\w*|Advance\w*|Emplace\w*|Dequeue\w*|Enqueue\w*|Spawn\w*|Open\w*|Close\w*|Register\w*|"
    r"Request\w*|Init\w*|Finalize\w*|Exec\w*|Pump\w*|Process\w*|Drain\w*|Swap\w*|Move\w*)\s*\(")
ASSIGN = re.compile(r"(?<![=!<>+\-*/%&|^])=(?!=)|\+\+|--|\+=|-=|\*=|/=|\|=|&=")
CALL = re.compile(r"\b[A-Za-z_]\w*\s*\(")
START = re.compile(r"\bUE_C?LOG\s*\(")


def strip_strings(text):
    """Replaces string and character literals with empty ones (their contents are not code)."""
    return re.sub(r'"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'', '""', text)


def calls(source):
    """Yields (offset, full call text) for every UE_LOG / UE_CLOG in source."""
    for match in START.finditer(source):
        depth, i = 0, match.end() - 1
        while i < len(source):
            ch = source[i]
            if ch == '"':
                i += 1
                while i < len(source) and source[i] != '"':
                    i += 2 if source[i] == '\\' else 1
            elif ch == '(':
                depth += 1
            elif ch == ')':
                depth -= 1
                if depth == 0:
                    break
            i += 1
        yield match.start(), source[match.start():i + 1]


def split_args(inner):
    args, depth, current = [], 0, ''
    for ch in inner:
        if ch in '([{':
            depth += 1
        elif ch in ')]}':
            depth -= 1
        if ch == ',' and depth == 0:
            args.append(current)
            current = ''
        else:
            current += ch
    args.append(current)
    return args


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('root', nargs='?', default='Source/SaUnreal')
    parser.add_argument('--all', action='store_true')
    options = parser.parse_args()
    flagged = 0
    for path in sorted(pathlib.Path(options.root).rglob('*')):
        if path.suffix not in ('.cpp', '.h', '.inl'):
            continue
        source = path.read_text(encoding='utf-8', errors='replace')
        for offset, call in calls(source):
            clean = strip_strings(call)
            inner = clean[clean.index('(') + 1:-1]
            args = split_args(inner)
            is_clog = call.lstrip().startswith('UE_CLOG')
            # UE_LOG(Category, Verbosity, Format, args...); UE_CLOG(Condition, Category, Verbosity, Format, args...)
            first = 4 if is_clog else 3
            if len(args) > 1 and args[1 if not is_clog else 2].strip() == 'Fatal':
                continue  # Fatal is compiled in Shipping too
            tail = ','.join(args[first:])
            if is_clog:
                tail = args[0] + ',' + tail  # the condition is not evaluated either
            hit = ACTION.search(tail) or ASSIGN.search(tail)
            if hit or (options.all and CALL.search(tail)):
                line = source.count('\n', 0, offset) + 1
                print(f"{path.as_posix()}:{line}: {' '.join(call.split())[:200]}")
                flagged += 1
    print(f"{flagged} call(s) flagged", file=sys.stderr)
    return 1 if flagged else 0


if __name__ == '__main__':
    sys.exit(main())
