"""One line per run of tools/perf_routes.ps1: p50, p99, p99.9, max and the frames over 16.7 and 33.3 ms
of the warm part, then the mean of each route over its runs. Bug 335: the before/after table.

    python tools/perf_routes_table.py build/perf-routes/<label> [build/perf-routes/<label2> ...]
"""
import json
import pathlib
import re
import sys
from collections import defaultdict


def main(folders):
    rows = defaultdict(list)
    for folder in folders:
        folder = pathlib.Path(folder)
        for path in sorted(folder.glob('*.json')):
            if path.name.endswith('-hitchstacks.json'):
                continue
            match = re.match(r'(.+)-(\d+)$', path.stem)
            if not match:
                continue
            warm = json.loads(path.read_text(encoding='utf-8')).get('warm')
            if not warm:
                continue
            f = warm['frame_ms']
            row = (f['p50'], f['p99'], f['p999'], f['max'], warm['frames_over_16_7ms'], warm['frames_over_33_3ms'],
                   warm['frames'])
            rows[match.group(1)].append(row)
            print(f"{path.stem:45} p50 {row[0]:5.2f}  p99 {row[1]:5.2f}  p99.9 {row[2]:6.2f}  max {row[3]:6.1f}  "
                  f">16.7 {row[4]:3}  >33.3 {row[5]:3}  frames {row[6]}")
    print()
    for name, runs in rows.items():
        n = len(runs)
        mean = [sum(r[i] for r in runs) / n for i in range(6)]
        print(f"{name:43} x{n} p50 {mean[0]:5.2f}  p99 {mean[1]:5.2f}  p99.9 {mean[2]:6.2f}  max {mean[3]:6.1f}  "
              f">16.7 {mean[4]:5.1f}  >33.3 {mean[5]:4.1f}")


if __name__ == '__main__':
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    main(sys.argv[1:])
