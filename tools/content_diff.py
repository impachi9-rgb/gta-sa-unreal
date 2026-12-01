"""Compares two Content/ trees asset by asset (step 0 speed-ups must not change the result).

    python tools/content_diff.py dump --project <clone> --out build\\content-diff\\ref.json.gz
    python tools/content_diff.py compare build\\content-diff\\ref.json.gz build\\content-diff\\new.json.gz

dump opens the project's Content/ in UnrealEditor-Cmd (no window, -nullrhi, Normal priority,
--shards processes at once, each over a disjoint part of the assets) with tools/ue_content_dump.py,
which loads every asset under /Game and writes its description (that script's docstring: the T3D
text export with made-up identifiers masked, mesh render data hashes per LOD, dependencies,
metadata tags). Files in Content/ that are not packages (Content/World/WorldRegistry.txt, ...)
are compared by SHA-256. The editor saves nothing; the dump is a gzip JSON of a few hundred MB.

compare lists assets only in one tree, then per asset what differs: class, dependencies, tags, the
T3D lines only in one of them (as multisets: subobjects come in load order), mesh counts and hashes,
plus the other files. Exit 0 for an identical comparison, 1 for differences, or 2 if either dump
has assets it could not describe.
"""
from __future__ import annotations

import argparse
import gzip
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import time

DEFAULT_UNREAL = r"C:\Program Files\Epic Games\UE_5.8"
TOOLS = Path(__file__).resolve().parent


def sha256(path: Path) -> str:
    with path.open("rb") as source:
        return hashlib.file_digest(source, "sha256").hexdigest()


def peak_working_set(pid: int) -> int:
    """Peak working set of a running process in bytes (Windows), 0 when unknown."""
    if os.name != "nt":
        return 0
    import ctypes
    from ctypes import wintypes

    class Counters(ctypes.Structure):
        _fields_ = [("cb", wintypes.DWORD), ("PageFaultCount", wintypes.DWORD),
                    ("PeakWorkingSetSize", ctypes.c_size_t), ("WorkingSetSize", ctypes.c_size_t),
                    ("QuotaPeakPagedPoolUsage", ctypes.c_size_t), ("QuotaPagedPoolUsage", ctypes.c_size_t),
                    ("QuotaPeakNonPagedPoolUsage", ctypes.c_size_t), ("QuotaNonPagedPoolUsage", ctypes.c_size_t),
                    ("PagefileUsage", ctypes.c_size_t), ("PeakPagefileUsage", ctypes.c_size_t)]
    handle = ctypes.windll.kernel32.OpenProcess(0x1000 | 0x0010, False, pid)
    if not handle:
        return 0
    try:
        counters = Counters()
        counters.cb = ctypes.sizeof(Counters)
        if ctypes.windll.psapi.GetProcessMemoryInfo(handle, ctypes.byref(counters), counters.cb):
            return counters.PeakWorkingSetSize
        return 0
    finally:
        ctypes.windll.kernel32.CloseHandle(handle)


def dump(args) -> int:
    project = Path(args.project).resolve()
    uproject = project / "SaUnreal.uproject"
    if not uproject.is_file():
        raise SystemExit(f"No SaUnreal.uproject in {project}")
    editor = Path(args.unreal_root) / "Engine/Binaries/Win64/UnrealEditor-Cmd.exe"
    out = Path(args.out).resolve()
    work = out.with_name(out.name + ".parts")
    work.mkdir(parents=True, exist_ok=True)
    script = (TOOLS / "ue_content_dump.py").as_posix()
    start = time.time()

    def launch(shard, first, run):
        part = work / f"shard-{shard}.jsonl"
        log = work / f"shard-{shard}-{run}.log"
        command = [str(editor), str(uproject), "-run=pythonscript",
                   f"-script={script} -SaDumpOut={part.as_posix()} -SaDumpShard={shard}/{args.shards} "
                   f"-SaDumpRoots={args.roots} -SaDumpStart={first} -SaDumpLimit={args.limit}",
                   "-unattended", "-nosplash", "-nullrhi", "-nop4", f"-abslog={log}",
                   # The engine crashed now and then (an access violation in CoreUObject) while
                   # Python read a static mesh whose asynchronous build was still running.
                   "-dpcvars=Editor.AsyncStaticMeshCompilation=0,Editor.AsyncTextureCompilation=0"] + args.editor_args.split()
        return {"shard": shard, "part": part, "log": log, "run": run,
                "process": subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)}

    running = [launch(shard, 0, 0) for shard in range(args.shards)]
    done, failed, crashes = [], [], []
    peaks = {}
    while running:
        time.sleep(5)
        for item in list(running):
            process = item["process"]
            if process.poll() is None:
                peaks[item["shard"]] = max(peaks.get(item["shard"], 0), peak_working_set(process.pid))
                continue
            running.remove(item)
            text = item["log"].read_text(encoding="utf-8", errors="replace") if item["log"].exists() else ""
            if "Content dump complete" in text:
                done.append(item)
                continue
            # The editor died inside one asset (an access violation in the engine): record that
            # asset as not described and continue the shard after it.
            progress = item["part"].with_suffix(".progress")
            fields = progress.read_text(encoding="utf-8").strip().split(chr(9)) if progress.exists() else []
            if len(fields) != 4 or item["run"] >= args.max_restarts:
                failed.append(f"shard {item['shard']}: exit {process.returncode}, no completion line in {item['log']}")
                continue
            index, path, name, cls = fields
            crashes.append(f"{path} ({cls}), shard {item['shard']}, log {item['log']}")
            with item["part"].open("a", encoding="utf-8") as stream:
                stream.write(json.dumps({"path": path, "name": name, "class": cls,
                                         "error": "the editor crashed while describing this asset"}) + chr(10))
            running.append(launch(item["shard"], int(index) + 1, item["run"] + 1))
    for crash in crashes:
        print(f"editor crash, asset not described: {crash}")
    if failed:
        print(chr(10).join(failed))
        return 2
    processes = [(item["shard"], item["part"], item["log"], item["process"]) for item in done]
    assets = {}
    errors = 0
    for shard, part, _, _ in processes:
        for line in part.read_text(encoding="utf-8").splitlines():
            record = json.loads(line)
            key = record["path"] + ":" + record.get("name", "")
            assets[key] = record
            errors += "error" in record
    files = {}
    content = project / "Content"
    for path in sorted(content.rglob("*")):
        if path.is_file() and path.suffix.lower() not in (".uasset", ".umap"):
            files[path.relative_to(content).as_posix()] = sha256(path)
    packages = sum(1 for p in content.rglob("*") if p.suffix.lower() in (".uasset", ".umap"))
    result = {"project": str(project), "written": time.strftime("%Y-%m-%dT%H:%M:%S"),
              "packages_on_disk": packages, "assets": assets, "files": files,
              "seconds": round(time.time() - start), "peak_working_set_gb":
              {str(k): round(v / 2**30, 2) for k, v in peaks.items()}}
    with gzip.open(out, "wt", encoding="utf-8") as stream:
        json.dump(result, stream, sort_keys=True)
    print(f"{len(assets)} assets ({packages} packages on disk), {len(files)} other files, {errors} assets "
          f"with dump errors, {result['seconds']} s, peak working set per editor "
          f"{result['peak_working_set_gb']} GB -> {out}")
    return 0


def load(path: str) -> dict:
    with gzip.open(path, "rt", encoding="utf-8") as stream:
        return json.load(stream)


def line_diff(left: list[str], right: list[str]) -> tuple[list[str], list[str]]:
    from collections import Counter
    a, b = Counter(left), Counter(right)
    return sorted((a - b).elements()), sorted((b - a).elements())


def compare(args) -> int:
    left, right = load(args.left), load(args.right)
    report = []
    differing = 0

    def say(text=""):
        report.append(text)

    only_left = sorted(set(left["assets"]) - set(right["assets"]))
    only_right = sorted(set(right["assets"]) - set(left["assets"]))
    for path, assets, names in ((args.left, left["assets"], only_left),
                                (args.right, right["assets"], only_right)):
        if names:
            say(f"{len(names)} assets only in {path}:")
            for name in names[:args.limit]:
                say(f"  {name} ({assets[name]['class']})")
    kinds = {}
    for name in sorted(set(left["assets"]) & set(right["assets"])):
        a, b = left["assets"][name], right["assets"][name]
        problems = []
        for field in ("class", "deps", "tags", "mesh", "error"):
            if a.get(field) != b.get(field):
                problems.append(field)
        # As multisets: the exporter writes subobjects in the order they were loaded, which
        # differs between editor sessions (an array's elements carry their index in the line).
        if sorted(a.get("t3d") or []) != sorted(b.get("t3d") or []):
            problems.append("t3d")
        if not problems:
            continue
        differing += 1
        kinds.setdefault((a["class"], tuple(problems)), []).append(name)
        if differing > args.limit:
            continue
        say(f"{name} ({a['class']}): {', '.join(problems)}")
        if "t3d" in problems:
            gone, new = line_diff(a.get("t3d") or [], b.get("t3d") or [])
            for line in gone[:args.lines]:
                say(f"    - {line[:300]}")
            for line in new[:args.lines]:
                say(f"    + {line[:300]}")
        for field in ("class", "deps", "tags", "mesh", "error"):
            if field in problems:
                say(f"    {field}: {json.dumps(a.get(field))[:400]}")
                say(f"    {' ' * len(field)}  {json.dumps(b.get(field))[:400]}")
    file_diffs = sorted(k for k in set(left["files"]) | set(right["files"])
                        if left["files"].get(k) != right["files"].get(k))
    for name in file_diffs[:args.limit]:
        say(f"file {name}: {left['files'].get(name, 'missing')[:16]} / {right['files'].get(name, 'missing')[:16]}")
    unreadable = [
        sorted(name for name, record in dump["assets"].items() if "error" in record)
        for dump in (left, right)
    ]
    say()
    say(f"{len(left['assets'])} / {len(right['assets'])} assets; {len(only_left)} only left, {len(only_right)} only "
        f"right, {differing} differ; {len(file_diffs)} of {len(set(left['files']) | set(right['files']))} other "
        f"files differ; dump errors {len(unreadable[0])} / {len(unreadable[1])}.")
    for (cls, problems), names in sorted(kinds.items(), key=lambda kv: -len(kv[1])):
        say(f"  {len(names):6} {cls}: {', '.join(problems)} (e.g. {names[0]})")
    if any(unreadable):
        for side, names in zip(("left", "right"), unreadable):
            if names:
                say(f"{side} dump could not describe {len(names)} assets:")
                for name in names[:args.limit]:
                    say(f"  {name}")
        say("INCOMPLETE: at least one asset could not be described.")
        status = 2
    else:
        identical = not (only_left or only_right or differing or file_diffs)
        say("IDENTICAL" if identical else "DIFFERENT")
        status = 0 if identical else 1
    text = "\n".join(report)
    print(text)
    if args.report:
        Path(args.report).write_text(text + "\n", encoding="utf-8")
    return status


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)
    d = sub.add_parser("dump", help="describe every asset of a project's Content/")
    d.add_argument("--project", required=True, help="the checkout whose Content/ is read")
    d.add_argument("--out", required=True, help="the .json.gz to write")
    d.add_argument("--shards", type=int, default=2, help="editor processes at once (up to 9 GB of commit each)")
    d.add_argument("--roots", default="/Game", help="comma-separated package paths")
    d.add_argument("--editor-args", default="", help="more editor arguments, one string (--editor-args=-a -b)")
    d.add_argument("--limit", type=int, default=0, help="only the first n assets of each shard (trial runs)")
    d.add_argument("--max-restarts", type=int, default=20, help="per shard, after editor crashes")
    d.add_argument("--unreal-root", default=os.environ.get("SA_UNREAL_ROOT", DEFAULT_UNREAL))
    c = sub.add_parser("compare", help="compare two dumps")
    c.add_argument("left")
    c.add_argument("right")
    c.add_argument("--limit", type=int, default=40, help="assets listed in detail")
    c.add_argument("--lines", type=int, default=8, help="T3D lines shown per side and asset")
    c.add_argument("--report", help="also write the report to this file")
    args = parser.parse_args()
    return dump(args) if args.command == "dump" else compare(args)


if __name__ == "__main__":
    sys.exit(main())
