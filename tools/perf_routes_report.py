"""Compares tools/perf_routes.ps1 runs of several game binaries, route by route.

Every folder is one binary (its label); the runs of a route (<label>-<route>-<n>.csv, the game's
-SaPerfFrames samples) are pooled after each run's warm-up. Per route and binary: frame time
p50 / p95 / p99 / p99.9 / max, frames over 8 ms and 16.7 ms (count and per mille), the render
thread's end-of-frame interval (<label>-<route>-<n>-present.csv: the cadence at which frames reach
the RHI, the closest to presented frames off screen) p99 / p99.9 / over 8 ms, game and render thread
p50 / p95 (the engine's latest completed values, a frame behind; GGameThreadTime, GRenderThreadTime),
and the mean frame time against the first folder.

    python tools/perf_routes_report.py build/perf-routes/dev build/perf-routes/ship [--markdown out.md]

--regression: the last folder is the new run, the one before it the previous; a route whose frame
p99 grew by more than --threshold (10 %) and by more than --floor-ms (0.25 ms; below that it is the
run-to-run noise of a 2-4 ms frame) is listed as a regression and the exit code is 2
(tools/nightly_regression.ps1).
"""
import argparse
import csv
import glob
import json
import os
import re
import sys


def percentile(sorted_values, fraction):
    """Nearest rank, as FSaFrameRecorder."""
    if not sorted_values:
        return 0.0
    rank = min(max(int(-(-fraction * len(sorted_values) // 1)), 1), len(sorted_values))
    return sorted_values[rank - 1]


def load(folder):
    """{route: {'frame': [...], 'game': [...], 'render': [...], 'present': [...], 'runs': n, 'seconds': s}}"""
    label = os.path.basename(os.path.normpath(folder))
    routes = {}
    for path in sorted(glob.glob(os.path.join(folder, '*.csv'))):
        match = re.match(re.escape(label) + r'-(.+)-(\d+)\.csv$', os.path.basename(path))
        if not match:
            continue
        route = match.group(1)
        meta = path[:-4] + '.json'
        warmup = json.load(open(meta, encoding='utf-8')).get('warmup_seconds', 0) if os.path.exists(meta) else 0
        entry = routes.setdefault(route, {'frame': [], 'game': [], 'render': [], 'gpu': [], 'present': [], 'runs': 0, 'seconds': 0.0})
        entry['runs'] += 1
        with open(path, newline='', encoding='utf-8') as handle:
            for row in csv.DictReader(handle):
                if float(row['elapsed_s']) < warmup:
                    continue
                frame = float(row['frame_ms'])
                entry['frame'].append(frame)
                entry['game'].append(float(row['game_ms']))
                entry['render'].append(float(row['render_ms']))
                entry['gpu'].append(float(row['gpu_ms']))
                entry['seconds'] += frame / 1000.0
        present = path[:-4] + '-present.csv'
        if os.path.exists(present):
            with open(present, newline='', encoding='utf-8') as handle:
                entry['present'] += [float(row['present_ms']) for row in csv.DictReader(handle)
                                     if float(row['elapsed_s']) >= warmup]
    return label, routes


def summarise(entry):
    frame = sorted(entry['frame'])
    present = sorted(entry['present'])
    return {
        'frames': len(frame), 'mean': sum(frame) / len(frame),
        'p50': percentile(frame, .5), 'p95': percentile(frame, .95), 'p99': percentile(frame, .99),
        'p999': percentile(frame, .999), 'max': frame[-1],
        'over8': sum(1 for f in frame if f > 8.0), 'over16': sum(1 for f in frame if f > 1000.0 / 60.0),
        'present_frames': len(present), 'present_p99': percentile(present, .99),
        'present_p999': percentile(present, .999), 'present_over8': sum(1 for f in present if f > 8.0),
        'game': sorted(entry['game']), 'render': sorted(entry['render']), 'gpu': sorted(entry['gpu']),
    }


def hitch_lines(folders):
    """Per route: the -SaHitchLog frames (<label>-<route>-<n>-hitches.csv, after its own warm-up) by
    what held them: the render thread when it is longer than the game thread, else the game thread's
    largest part (a system of the port, 'other_game_thread' outside them); GC, component creation and
    async loading counted beside."""
    lines = ['', '| route | build | hitch frames | held by (count) | with GC | creating components | async packages |',
             '|---|---|---|---|---|---|---|']
    for folder in folders:
        label = os.path.basename(os.path.normpath(folder))
        routes = {}
        for path in sorted(glob.glob(os.path.join(folder, '*-hitches.csv'))):
            match = re.match(re.escape(label) + r'-(.+)-(\d+)-hitches\.csv$', os.path.basename(path))
            if not match:
                continue
            entry = routes.setdefault(match.group(1), {'n': 0, 'by': {}, 'gc': 0, 'cc': 0, 'async': 0})
            with open(path, newline='', encoding='utf-8') as handle:
                for row in csv.DictReader(handle):
                    entry['n'] += 1
                    game, render = float(row['game_thread_ms']), float(row['render_thread_ms'])
                    parts = {k[:-3]: float(v) for k, v in row.items()
                             if k.endswith('_ms') and k not in ('frame_ms', 'game_thread_ms', 'render_thread_ms', 'gpu_ms', 'gc_ms')}
                    if render > game:
                        cause = 'render thread'
                    else:
                        cause = max(parts, key=parts.get) if parts else 'game thread'
                    entry['by'][cause] = entry['by'].get(cause, 0) + 1
                    entry['gc'] += int(row['gc']) > 0
                    entry['cc'] += int(row['components_created']) > 0
                    entry['async'] += int(row['async_packages']) > 0
        for route, entry in routes.items():
            by = ', '.join('%s %d' % (k, v) for k, v in sorted(entry['by'].items(), key=lambda kv: -kv[1]))
            lines.append('| %s | %s | %d | %s | %d | %d | %d |' % (route, label, entry['n'], by or '-', entry['gc'], entry['cc'], entry['async']))
    return lines


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('folders', nargs='+')
    parser.add_argument('--markdown')
    parser.add_argument('--regression', action='store_true')
    parser.add_argument('--threshold', type=float, default=10.0)
    parser.add_argument('--floor-ms', type=float, default=0.25)
    parser.add_argument('--hitches', action='store_true', help='what held the frames in -SaHitchLog CSVs')
    options = parser.parse_args()
    data = [load(folder) for folder in options.folders]
    routes = []
    for _, found in data:
        routes += [r for r in found if r not in routes]
    lines = ['| route | build | runs | frames | mean | p50 | p95 | p99 | p99.9 | max | >8 ms | >16.7 ms | RT p99 / p99.9 / >8 ms | game p50/p95 | render p50/p95 | gpu p50 | mean vs first |',
             '|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|']
    stats = {}
    for route in routes:
        base_mean = None
        for label, found in data:
            entry = found.get(route)
            if not entry or not entry['frame']:
                continue
            x = summarise(entry)
            stats[(label, route)] = x
            if base_mean is None:
                base_mean = x['mean']
            present = '%.2f / %.2f / %d' % (x['present_p99'], x['present_p999'], x['present_over8']) if x['present_frames'] else '-'
            lines.append('| %s | %s | %d | %d | %.2f | %.2f | %.2f | %.2f | %.2f | %.1f | %d (%.1f‰) | %d | %s | %.2f / %.2f | %.2f / %.2f | %.2f | %+.1f%% |' % (
                route, label, entry['runs'], x['frames'], x['mean'], x['p50'], x['p95'], x['p99'], x['p999'], x['max'],
                x['over8'], 1000.0 * x['over8'] / x['frames'], x['over16'], present,
                percentile(x['game'], .5), percentile(x['game'], .95), percentile(x['render'], .5),
                percentile(x['render'], .95), percentile(x['gpu'], .5), 100.0 * (x['mean'] / base_mean - 1.0)))
    regressions = []
    if options.regression and len(data) >= 2:
        old_label, new_label = data[-2][0], data[-1][0]
        lines.append('')
        lines.append('p99 of %s against %s (a regression: > %.0f%% and > %.2f ms):' % (
            new_label, old_label, options.threshold, options.floor_ms))
        for route in routes:
            old, new = stats.get((old_label, route)), stats.get((new_label, route))
            if not old or not new:
                lines.append('- %s: %s' % (route, 'missing in the new run' if old else 'new route'))
                continue
            change = 100.0 * (new['p99'] / old['p99'] - 1.0) if old['p99'] else 0.0
            bad = change > options.threshold and new['p99'] - old['p99'] > options.floor_ms
            if bad:
                regressions.append(route)
            lines.append('- %s: p99 %.2f -> %.2f ms (%+.1f%%)%s' % (route, old['p99'], new['p99'], change, ' REGRESSION' if bad else ''))
        lines.append('p99 regressions: %s' % (', '.join(regressions) if regressions else 'none'))
    if options.hitches:
        lines += hitch_lines(options.folders)
    text = '\n'.join(lines)
    print(text)
    if options.markdown:
        open(options.markdown, 'w', encoding='utf-8').write(text + '\n')
    return 2 if regressions else 0


if __name__ == '__main__':
    sys.exit(main())
