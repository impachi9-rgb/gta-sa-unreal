"""Compares the timecycle inputs of the original's frames with the port's frames of the same shots.

The original: FrameCapture.log of tools\\capture_original.ps1 (a frame line "<name>: WxH written
to ..." followed by "  timecycle DNBalance ..., toSun x y z." read from CTimeCycle::m_CurrentColours).
The port: its log with "Survey shot <name>: HH:MM weather W, DNBalance ..." lines (-SaSurvey,
SaBootstrapSurvey.cpp). Both lines carry the same fields in the same order, so a shot whose sky,
colour filter, ambient or sun differs shows the field instead of a judgement by eye.

    python tools/timecycle_log_compare.py "%SA_ORIGINAL_DIR%/FrameCapture.log" Saved/Logs/SaUnreal.log
    python tools/timecycle_log_compare.py orig.log port.log --prefix dawn- --csv build/survey/dawn-timecycle.csv

The original's log is appended to by every capture: the last block of each shot name wins.
Exit code 1 when a field differs beyond its tolerance (colours stored as integers exactly, floats
1e-3 relative). The colour filter passes are the timecycle's own (before gfLaRiotsLightMult and the
player-light multiplier) on both sides; see docs/notes/dawn-colours.ru.md.
"""
from __future__ import annotations

import argparse
import csv
import re
import sys

FIELDS = [
    ("DNBalance", 1), ("ambient", 3), ("ambientObj", 3), ("skyTop", 3), ("skyBottom", 3),
    ("postFx1", 4), ("postFx2", 4), ("fogStart", 1), ("farClip", 1), ("sunCore", 3),
    ("sunCorona", 3), ("sunSize", 1), ("beforeBrightness", 3), ("toSun", 3),
]
NUMBER = r"(-?[0-9]+(?:\.[0-9]+)?)"


def parse_fields(text: str) -> dict[str, list[float]]:
    out: dict[str, list[float]] = {}
    for name, count in FIELDS:
        m = re.search(r"\b" + name + r" " + r" ".join([NUMBER] * count) + r"\b", text)
        if m:
            out[name] = [float(v) for v in m.groups()]
    return out


def read_original(path: str) -> dict[str, dict[str, list[float]]]:
    shots: dict[str, dict[str, list[float]]] = {}
    current = None
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            m = re.match(r"^([A-Za-z0-9_.-]+): \d+x\d+ written to ", line)
            if m:
                current = m.group(1)
                continue
            if current and "timecycle DNBalance" in line:
                shots[current] = parse_fields(line)
                current = None
    return shots


def read_port(path: str, prefix: str) -> dict[str, dict[str, list[float]]]:
    shots: dict[str, dict[str, list[float]]] = {}
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            m = re.search(r"Survey shot ([A-Za-z0-9_.-]+): (.*)$", line)
            if m and (not prefix or m.group(1).startswith(prefix)):
                shots[m.group(1)] = parse_fields(m.group(2))
    return shots


def tolerance(field: str, value: float) -> float:
    if field in ("skyTop", "skyBottom", "sunCore", "sunCorona"):
        return 0.0
    return max(1e-3, abs(value) * 1e-3)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("original")
    ap.add_argument("port")
    ap.add_argument("--prefix", default="", help="only port shots whose names start with this")
    ap.add_argument("--csv", default="")
    args = ap.parse_args()
    original = read_original(args.original)
    port = read_port(args.port, args.prefix)
    rows = []
    bad = 0
    for name in sorted(port):
        if name not in original:
            print(f"{name}: no timecycle line in the original's log")
            continue
        for field, count in FIELDS:
            a, b = original[name].get(field), port[name].get(field)
            if a is None or b is None:
                continue
            for i in range(count):
                diff = b[i] - a[i]
                ok = abs(diff) <= tolerance(field, a[i])
                rows.append([name, f"{field}[{i}]", a[i], b[i], diff, "ok" if ok else "DIFF"])
                if not ok:
                    bad += 1
                    print(f"{name}: {field}[{i}] original {a[i]:g}, port {b[i]:g} (diff {diff:+g})")
    missing = sorted(set(original) - set(port))
    print(f"{len(port)} port shots, {len(original)} original shots, {bad} differing values"
          + (f"; only in the original: {', '.join(missing)}" if missing else ""))
    if args.csv:
        with open(args.csv, "w", newline="", encoding="utf-8") as f:
            w = csv.writer(f)
            w.writerow(["shot", "field", "original", "port", "diff", "status"])
            w.writerows(rows)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
