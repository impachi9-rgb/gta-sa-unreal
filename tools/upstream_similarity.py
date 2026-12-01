"""Find code shared between the port and a gta-reversed checkout.

The port may use gta-reversed only as a map of names. This tool measures, per port file, how
much token sequence it shares with the upstream sources, so a provenance verdict rests on a
measurement rather than on reading by eye.

Two measures, both over comment-free token streams:
  exact      runs of K_EXACT tokens equal in both (identifiers kept): copied text.
  structure  runs of K_STRUCT tokens equal after every identifier becomes `I` (literals and
             operators kept): translated code that renamed the variables.
Shingles that occur in more than MAX_DF upstream files are ignored (boilerplate, loops).
For each file the longest matching run is reported with line ranges on both sides.

Usage:
  python tools/upstream_similarity.py [--upstream DIR] [--json OUT] [--runs N] [paths...]
  --runs N lists every shared run of N or more tokens with line ranges on both sides.
The upstream defaults to SA_GTA_REVERSED_ROOT, then the nearest _refs/gta-reversed-pinned above.
"""

import argparse
import json
import os
import re
import sys
from collections import defaultdict
from pathlib import Path

K_EXACT = 14
K_STRUCT = 28
MAX_DF = 3
MIN_DISTINCT = 8  # a shingle of fewer distinct tokens is a list (`I , I , ...`), not code

TOKEN = re.compile(r"""
    (?P<str>"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*')
  | (?P<num>0[xX][0-9a-fA-F]+[uUlL]*|(?:\d+\.\d*|\.\d+|\d+)(?:[eE][+-]?\d+)?[fFuUlL]*)
  | (?P<id>[A-Za-z_]\w*)
  | (?P<op>->|::|<<=|>>=|<=|>=|==|!=|&&|\|\||\+\+|--|[-+*/%&|^]=|<<|>>|[^\s\w])
""", re.VERBOSE)
COMMENT = re.compile(r"//[^\n]*|/\*.*?\*/", re.DOTALL)
PREPROC = re.compile(r"^[ \t]*#[^\n]*(?:\\\n[^\n]*)*", re.MULTILINE)
KEYWORDS = set("""
if else for while do switch case default break continue return goto const static constexpr
inline auto void bool char int float double unsigned signed short long struct class enum
namespace using template typename true false nullptr sizeof this public private protected
virtual override operator new delete
""".split())


def normalize_number(text: str) -> str:
    text = text.rstrip("fFuUlL") if not text.lower().startswith("0x") else text.rstrip("uUlL")
    try:
        return repr(float(int(text, 16))) if text.lower().startswith("0x") else repr(float(text))
    except ValueError:
        return text


def tokenize(source: str):
    """Returns [(exact, structural, line)] for a C++ source without comments and directives."""
    def blank(match):
        return re.sub(r"[^\n]", " ", match.group(0))
    source = COMMENT.sub(blank, source)
    source = PREPROC.sub(blank, source)
    tokens = []
    line = 1
    pos = 0
    for match in TOKEN.finditer(source):
        line += source.count("\n", pos, match.start())
        pos = match.start()
        kind = match.lastgroup
        text = match.group(0)
        if kind == "num":
            text = normalize_number(text)
            tokens.append((text, text, line))
        elif kind == "id":
            tokens.append((text, text if text in KEYWORDS else "I", line))
        else:
            tokens.append((text, text, line))
    return tokens


def shingles(tokens, k, field):
    """Hashes of every k-token window; None for a window too repetitive to tell code apart."""
    seq = [t[field] for t in tokens]
    out = []
    for i in range(len(seq) - k + 1):
        window = tuple(seq[i:i + k])
        out.append(hash(window) if field == 0 or len(set(window)) >= MIN_DISTINCT else None)
    return out


def build_index(upstream: Path):
    index = {"exact": defaultdict(set), "struct": defaultdict(set)}
    files = {}
    for path in sorted((upstream / "source").rglob("*")):
        if path.suffix not in (".cpp", ".h", ".hpp"):
            continue
        rel = path.relative_to(upstream).as_posix()
        tokens = tokenize(path.read_text(encoding="utf-8", errors="replace"))
        files[rel] = tokens
        for key, k, field in (("exact", K_EXACT, 0), ("struct", K_STRUCT, 1)):
            for h in set(shingles(tokens, k, field)) - {None}:
                index[key][h].add(rel)
    return index, files


def longest_run(hashes, table, k):
    """Longest run of consecutive port shingles all present upstream; returns (start, length)."""
    best = (0, 0)
    start = None
    for i, h in enumerate(hashes + [None]):
        hit = h is not None and h in table and len(table[h]) <= MAX_DF
        if hit and start is None:
            start = i
        elif not hit and start is not None:
            if i - start > best[1]:
                best = (start, i - start)
            start = None
    return best


def all_runs(hashes, table, k):
    """Every run of consecutive port shingles present upstream; yields (start, length)."""
    start = None
    for i, h in enumerate(hashes + [None]):
        hit = h is not None and h in table and len(table[h]) <= MAX_DF
        if hit and start is None:
            start = i
        elif not hit and start is not None:
            yield start, i - start
            start = None


def locate_upstream(tokens_up, port_seq, field=0):
    """Line range of the first occurrence of port_seq in an upstream token list."""
    seq = [t[field] for t in tokens_up]
    n = len(port_seq)
    for i in range(len(seq) - n + 1):
        if seq[i:i + n] == port_seq:
            return tokens_up[i][2], tokens_up[i + n - 1][2]
    return None


def analyse(path: Path, index, upstream_files, runs_min=0):
    tokens = tokenize(path.read_text(encoding="utf-8", errors="replace"))
    result = {"tokens": len(tokens)}
    for key, k, field in (("exact", K_EXACT, 0), ("struct", K_STRUCT, 1)):
        hashes = shingles(tokens, k, field)
        table = index[key]
        covered = [False] * len(tokens)
        votes = defaultdict(int)
        for i, h in enumerate(hashes):
            owners = table.get(h) if h is not None else None
            if owners and len(owners) <= MAX_DF:
                for j in range(i, i + k):
                    covered[j] = True
                for owner in owners:
                    votes[owner] += 1
        start, length = longest_run(hashes, table, k)
        entry = {"shared_tokens": sum(covered),
                 "fraction": round(sum(covered) / len(tokens), 4) if tokens else 0.0,
                 "top_upstream": sorted(votes.items(), key=lambda kv: -kv[1])[:3]}
        if length:
            run_tokens = tokens[start:start + length + k - 1]
            entry["longest_run_tokens"] = len(run_tokens)
            entry["longest_run_lines"] = [run_tokens[0][2], run_tokens[-1][2]]
            owner = sorted(table[hashes[start]])[0]
            entry["longest_run_upstream"] = [owner, locate_upstream(upstream_files[owner],
                                                                    [t[field] for t in run_tokens], field)]
        if runs_min:
            listed = []
            for rs, rl in all_runs(hashes, table, k):
                run_tokens = tokens[rs:rs + rl + k - 1]
                if len(run_tokens) < runs_min:
                    continue
                owner = sorted(table[hashes[rs]])[0]
                listed.append({"tokens": len(run_tokens), "lines": [run_tokens[0][2], run_tokens[-1][2]],
                               "upstream": owner,
                               "upstream_lines": locate_upstream(upstream_files[owner],
                                                                 [t[field] for t in run_tokens], field)})
            entry["runs"] = listed
        result[key] = entry
    return result


def default_upstream() -> Path:
    env = os.environ.get("SA_GTA_REVERSED_ROOT")
    if env:
        return Path(env)
    for parent in Path(__file__).resolve().parents:
        candidate = parent / "_refs" / "gta-reversed-pinned"
        if (candidate / "source").is_dir():
            return candidate
    return Path("_refs") / "gta-reversed-pinned"


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("paths", nargs="*", type=Path, help="files or directories (default Source)")
    parser.add_argument("--upstream", type=Path, default=None)
    parser.add_argument("--json", type=Path, help="write the full report here")
    parser.add_argument("--min-tokens", type=int, default=40,
                        help="list only files whose longest structural run is at least this long")
    parser.add_argument("--runs", type=int, default=0,
                        help="also print every shared run of at least this many tokens with its lines")
    args = parser.parse_args()

    root = Path(__file__).resolve().parents[1]
    upstream = args.upstream or default_upstream()
    if not (upstream / "source").is_dir():
        sys.exit(f"no gta-reversed checkout at {upstream}")
    paths = args.paths or [root / "Source"]
    files = []
    for p in paths:
        p = p if p.is_absolute() else Path.cwd() / p
        if p.is_dir():
            files += sorted(f for f in p.rglob("*") if f.suffix in (".cpp", ".h", ".inl"))
        else:
            files.append(p)

    index, upstream_files = build_index(upstream)
    report = {}
    for f in files:
        try:
            rel = f.resolve().relative_to(root).as_posix()
        except ValueError:
            rel = f.as_posix()
        report[rel] = analyse(f, index, upstream_files, args.runs)

    ranked = sorted(report.items(), key=lambda kv: -kv[1]["struct"].get("longest_run_tokens", 0))
    print(f"{'struct run':>10} {'exact run':>9} {'struct %':>8}  file -> upstream")
    for rel, r in ranked:
        s, e = r["struct"], r["exact"]
        if s.get("longest_run_tokens", 0) < args.min_tokens and e.get("longest_run_tokens", 0) < args.min_tokens:
            continue
        up = s["top_upstream"][0][0] if s["top_upstream"] else "-"
        print(f"{s.get('longest_run_tokens', 0):>10} {e.get('longest_run_tokens', 0):>9} "
              f"{100 * s['fraction']:>7.1f}%  {rel} -> {up}")
    if args.runs:
        for rel, r in ranked:
            for key in ("struct", "exact"):
                for run in r[key].get("runs", []):
                    up_lines = run["upstream_lines"] or ("?", "?")
                    print(f"{key:>6} {run['tokens']:>4}  {rel}:{run['lines'][0]}-{run['lines'][1]}"
                          f"  ~ {run['upstream']}:{up_lines[0]}-{up_lines[1]}")
    if args.json:
        args.json.parent.mkdir(parents=True, exist_ok=True)
        args.json.write_text(json.dumps({"upstream": str(upstream), "k_exact": K_EXACT,
                                         "k_struct": K_STRUCT, "max_df": MAX_DF, "files": report},
                                        indent=1) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
