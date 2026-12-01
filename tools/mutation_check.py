"""Break a port on purpose, one place at a time, and report which breaks its oracle notices.

A mutation list is a JSON file:
    {"file": "Source/SaGameCore/Private/Feature.cpp",
     "mutations": [{"name": "what is broken", "old": "exact text", "new": "replacement"}]}
For each mutation the text is replaced (it must occur exactly once), the target is built and
the test command is run; a non-zero exit of the test means the oracle caught the break. The
file is restored after every mutation and rebuilt at the end. Builds run at below-normal
priority.

Usage: python tools/mutation_check.py <mutations.json> --build-dir build/headless
           --target feature_comparison -- <test command and arguments>
"""
import argparse
import json
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parent.parent
PRIORITY = getattr(subprocess, 'NORMAL_PRIORITY_CLASS', 0)  # builds run at Normal priority (AGENTS.md)


def build(build_dir, target, config):
    return subprocess.run(['cmake', '--build', str(build_dir), '--config', config, '--target', target],
                          cwd=ROOT, capture_output=True, text=True, creationflags=PRIORITY)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('mutations', type=Path)
    parser.add_argument('--build-dir', type=Path, required=True)
    parser.add_argument('--target', required=True)
    parser.add_argument('--config', default='Release')
    argv = sys.argv[1:]
    if '--' not in argv or not argv[argv.index('--') + 1:]:
        parser.error('a test command is required after --')
    command = argv[argv.index('--') + 1:]
    args = parser.parse_args(argv[:argv.index('--')])
    if (ROOT / command[0]).is_file():
        command[0] = str(ROOT / command[0])  # CreateProcess does not resolve it against cwd
    spec = json.loads(args.mutations.read_text(encoding='utf-8'))
    source = ROOT / spec['file']
    original = source.read_bytes()
    text = original.decode('utf-8')
    newline = '\r\n' if '\r\n' in text else '\n'
    baseline = subprocess.run(command, cwd=ROOT, capture_output=True, text=True)
    if baseline.returncode != 0:
        sys.exit(f'the unmodified port already fails the test:\n{baseline.stdout[-2000:]}{baseline.stderr[-2000:]}')
    caught, missed, broken = [], [], []
    try:
        for mutation in spec['mutations']:
            old = mutation['old'].replace('\n', newline)
            new = mutation['new'].replace('\n', newline)
            if text.count(old) != 1:
                broken.append(f"{mutation['name']}: the text occurs {text.count(old)} times")
                continue
            source.write_bytes(text.replace(old, new).encode('utf-8'))
            built = build(args.build_dir, args.target, args.config)
            if built.returncode != 0:
                broken.append(f"{mutation['name']}: does not compile")
                continue
            result = subprocess.run(command, cwd=ROOT, capture_output=True, text=True)
            (caught if result.returncode != 0 else missed).append(mutation['name'])
            summary = (result.stdout.strip().splitlines() or [''])[-1]
            print(f"{'caught' if result.returncode != 0 else 'MISSED'}: {mutation['name']}  [{summary}]", flush=True)
    finally:
        source.write_bytes(original)
        restored = build(args.build_dir, args.target, args.config)
    print(f'{len(caught)} of {len(caught) + len(missed)} mutations caught')
    for name in missed:
        print(f'  missed: {name}')
    for problem in broken:
        print(f'  not run: {problem}')
    if restored.returncode != 0:
        sys.exit('the restored source did not build')
    sys.exit(1 if broken else 0)


if __name__ == '__main__':
    main()
