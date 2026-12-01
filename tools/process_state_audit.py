"""Lists the process-wide mutable state of the game's sources: what a level reopening keeps.

A scenario sequence (-SaScenarioSequence=, docs/notes/scenario-sequence.ru.md) runs several
scenarios in one process and reopens the level between them; everything the world and the game
mode own starts again, but function-local statics, namespace-scope variables and static class
members live on. Each of them must either return to a fresh launch's value at each scenario
(TSaPerRun, SaRunParam) or be process-wide on purpose, which a 'per-process:' comment on its
line or the line above says (a cache of loaded files, a material, a table built once).

    python tools/process_state_audit.py            unreviewed state; exit code 1 if any
    python tools/process_state_audit.py --all      every finding, reviewed ones too

The parser is a heuristic over brace depth, not a C++ front end: it finds variable definitions
at namespace scope, static members of classes and 'static' variables inside functions.
"""
import argparse
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SOURCES = [ROOT / 'Source' / 'SaUnreal', ROOT / 'Source' / 'SaGameCore']

REVIEWED = re.compile(r'per-process|TSaPerRun|SaRunParam')
IMMUTABLE = re.compile(r'\b(const|constexpr|consteval)\b|^(static_assert|using|typedef|template|friend|return|extern)\b')
NOT_VARIABLE = re.compile(r'^(class|struct|enum|union|namespace|#|DEFINE_|DECLARE_|IMPLEMENT_|UE_|GENERATED_|'
                          r'public:|private:|protected:|UPROPERTY|UFUNCTION|UCLASS|USTRUCT|check|ensure)')


def strip(text):
    """Comments, string and character literals blanked out, line structure kept."""
    out, i, n = [], 0, len(text)
    while i < n:
        c = text[i]
        if text.startswith('//', i):
            j = text.find('\n', i)
            j = n if j < 0 else j
            out.append(' ' * (j - i))
            i = j
        elif text.startswith('/*', i):
            j = text.find('*/', i + 2)
            j = n if j < 0 else j + 2
            out.append(re.sub(r'[^\n]', ' ', text[i:j]))
            i = j
        elif c in '"\'':
            if c == '"' and i > 0 and text[i - 1] == 'R':  # raw string R"(...)"
                j = text.find(')"', i)
                j = n if j < 0 else j + 1
            else:
                j = i + 1
                while j < n and text[j] != c and text[j] != '\n':
                    j += 2 if text[j] == '\\' else 1
            out.append(c + re.sub(r'[^\n]', ' ', text[i + 1:j]) + c)
            i = j + 1
        elif c == '#' and (i == 0 or text[i - 1] == '\n' or text[:i].split('\n')[-1].strip() == ''):
            j = i
            while True:  # a preprocessor line with its continuations
                k = text.find('\n', j)
                if k < 0:
                    k = n
                    break
                if text[k - 1] != '\\':
                    break
                j = k + 1
            out.append(re.sub(r'[^\n]', ' ', text[i:k]))
            i = k
        else:
            out.append(c)
            i += 1
    return ''.join(out)


def classify(statement, scope):
    """The variable definition a statement is, or None."""
    text = re.sub(r'\s+', ' ', statement).strip()
    if scope == 'code':
        if not re.match(r'static\b', text):
            return None
    elif scope == 'type':
        if not re.match(r'(inline )?static\b', text):
            return None
    if re.match(r'(inline )?static\b', text) and re.search(r'\bFCommandLine::|\bFParse::|\bSaCommandLine\(', text):
        return text  # a constant read once from the command line: a later scenario's never reaches it
    if not text or NOT_VARIABLE.match(text) or IMMUTABLE.search(text.split('=')[0].split('{')[0]):
        return None
    head = re.split(r'=|\{', text)[0]
    if '(' in head:
        return None  # a function declaration or a call
    if len(head.split()) < 2:
        return None  # a bare word: a macro use
    return text


def findings(path):
    raw = path.read_text(encoding='utf-8', errors='replace').splitlines()
    code = strip('\n'.join(raw))
    # Scope kinds: 'ns' (namespace), 'type' (class/struct), 'enum', 'code' (a function body),
    # 'init' (a braced initialiser inside a statement being collected).
    stack, statement, start, line = [], '', 1, 1
    for c in code:
        scope = stack[-1] if stack else 'ns'
        if c == '\n':
            line += 1
        if scope == 'init':
            statement += c
            if c == '{':
                stack.append('init')
            elif c == '}':
                stack.pop()
            continue
        if c == '{':
            head = statement.strip()
            if scope in ('ns', 'type') and re.search(r'\bnamespace\b|^extern\b', head):
                stack.append('ns')
            elif scope in ('ns', 'type') and re.search(r'\benum\b', head):
                stack.append('enum')
            elif scope in ('ns', 'type') and re.search(r'\b(class|struct|union)\b[^()=]*$', head):
                stack.append('type')
            elif head and (scope != 'code' or re.match(r'static\b', head)) and \
                    not re.match(r'(else|do|try)$', head) and (not head.endswith(']') or '=' in head) and \
                    (head.endswith('=') or '(' not in head.split('=')[0]):
                statement += c  # a braced initialiser of a variable
                stack.append('init')
                continue
            else:
                stack.append('code')
            statement = ''
        elif c == '}':
            if stack:
                stack.pop()
            statement = ''
        elif c == ';':
            if scope in ('ns', 'type', 'code'):
                if classify(statement, scope):
                    context = ' '.join(raw[max(start - 2, 0):line])
                    yield start, raw[start - 1].strip(), bool(REVIEWED.search(context))
            statement = ''
        elif scope != 'enum':
            if not statement.strip() and not c.isspace():
                start = line
            statement += c


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('--all', action='store_true', help='list reviewed state too')
    args = parser.parse_args()
    unreviewed = 0
    for root in SOURCES:
        for path in sorted(list(root.rglob('*.cpp')) + list(root.rglob('*.h'))):
            for number, line, reviewed in findings(path):
                if reviewed and not args.all:
                    continue
                unreviewed += not reviewed
                mark = '  ' if reviewed else '! '
                print(f'{mark}{path.relative_to(ROOT).as_posix()}:{number}: {line}')
    print(f'{unreviewed} unreviewed', file=sys.stderr)
    return 1 if unreviewed else 0


if __name__ == '__main__':
    sys.exit(main())
