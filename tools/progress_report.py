"""Measures how far the port has come and writes a self-contained progress page.

Every number is counted from the repository, not estimated:
  - functions of gta_sa.exe the port cites (tools/port_coverage.py: an address written next to
    ported code; "cited" is nearly but not exactly "ported"), in total and per gta-reversed area;
  - executable comparisons (oracles registered with sa_add_oracle) and core tests (ctest -N);
  - scenarios in tools/scenarios.json and the latest nightly summary under build/scenarios/;
  - bugs in docs/bugs.ru.md by status, decision records in docs/adr/;
  - story missions from docs/notes/story-coverage.ru.md (tools/story_coverage.py writes it);
  - merges and commits per day from git;
  - the setup times of both contributor paths, as measured in docs/setup-times.md.

Usage:
  python tools/progress_report.py                 writes build/progress/index.html with the data
                                                  embedded (the claude.ai Artifact) and progress.json
  python tools/progress_report.py --out DIR
  python tools/progress_report.py --site          writes site/index.html and site/progress.json for
                                                  GitHub Pages (the page has the data embedded too,
                                                  so it renders without waiting for a fetch)
  python tools/progress_report.py --site --site-dir DIR --build ../sa-unreal/build
  python tools/progress_report.py --site --render-only   redraws site/index.html from the committed
                                                  site/progress.json (after a template change)

Without the Ghidra analysis (CI, .github/workflows/pages.yml), coverage is counted from the committed
function list and a gta-reversed checkout, which give the same number as the analysis (ADR 0160):
  python tools/progress_report.py --site --site-dir OUT --exe-functions data/exe-functions.txt
         --gta-reversed DIR --previous deployed-progress.json --ref HEAD

--build is where the headless core build (ctest -N) and the nightly summaries are; a worktree has
none of its own, so point it at the main checkout's build folder.

Each run also appends the headline numbers to a history the page charts: build/progress/history.json,
or with --site the "history" of the previous site/progress.json, or of --previous (CI passes the
progress.json the site serves, so the history lives in the deployed site). A nightly summary the
build folder does not have (CI) is carried over from --previous.

Percentages are capped at 100 here and in the page.
"""
from __future__ import annotations

import argparse
import datetime as dt
import json
import pathlib
import re
import subprocess
import sys
from collections import Counter, defaultdict

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import port_coverage  # noqa: E402
import exe_names  # noqa: E402
from export_exe_functions import ranges_from_file  # noqa: E402

# gta-reversed folders shown as their own rows; files directly under game_sa are "Game systems".
AREAS = {
    "Tasks": "Ped tasks (AI)", "Entity": "Peds, vehicles, objects", "Audio": "Audio",
    "Events": "Ped events", "Fx": "Effects", "Models": "Model info", "Collision": "Collision",
    "Animation": "Animation", "Interior": "Interiors", "Scripts": "Script commands", "Core": "Math and core",
    "Attractors": "Ped attractors", "Plant": "Plants and grass", "Frontend": "Menus", "Text": "Text",
    "Conversations": "Conversations", "DecisionMakers": "Decision makers",
}
SKIP_AREAS = {"Plugins", "Pipelines", "RenderWare", "Pools", "Memory", "source"}   # replaced by Unreal
# Files directly under game_sa, by the first pattern their name matches (re.search, case-insensitive).
ROOT_AREAS = [
    (r"^(Cam|Camera|ShadowCamera)", "Camera"),
    (r"Streaming|IplStore|TxdStore|ColStore|FileLoader|FileMgr|Loading|Pools|RwHelper|VisibilityPlugins|app_", "Streaming and loading"),
    (r"^(CarCtrl|CarAI|CarGen|CarEnterExit|PathFind|Train|Heli|Plane|Boat|Bike|Vehicle|Damage|Transmission|cTransmission|Handling|Road|Autopilot)", "Traffic and vehicles"),
    (r"^(Ped|Population|Gang|PlayerPed|PlayerInfo|Wanted|Police|Cop|Darkel|Group|DecisionMaker|Clothes|Stats)", "Peds and population"),
    (r"^(Pad|ControllerConfig|Mouse|Keyboard|Cheat)", "Input and cheats"),
    (r"^(Hud|Radar|Menu|Font|Text|Messages|Sprite2d|Localisation|LoadingScreen|UserDisplay|Frontend)", "HUD and menus"),
    (r"^(Weapon|Fire|Explosion|Projectile|Bullet|Glass|Shot|Pickups?|Darts)", "Weapons and damage"),
    (r"^(Renderer|Sprite|Shadows|Clouds|Coronas|PostEffects|TimeCycle|Weather|WaterLevel|WaterCannon|3dMarkers|Draw|Plant|Mirrors|Skidmarks|SpecialFX|Rope|Birds|Rainbow|Moon|Stars)", "World rendering"),
    (r"^(World|Zone|TheZones|CullZones|Clock|Game|GameLogic|Timer|General|Entity|Physical|Placeable|Collision|Object)", "World and game loop"),
    (r"^(Garage|Shopping|EntryExit|Restart|Replay|VehicleRecording|Cutscene|Mission|TheScripts|Running|Script|GenericGameStorage|Tag|Pickups|Stunt|Gangs)", "Missions, saves, replays"),
]
AREAS_ROOT_FALLBACK = "Other game systems"


def git(*args: str, cwd: pathlib.Path = ROOT) -> str:
    return subprocess.run(["git", *args], cwd=cwd, capture_output=True, text=True, encoding="utf-8").stdout


def percent(done: int, total: int) -> float:
    """done of total in percent, never above 100."""
    return min(100.0, 100 * done / total) if total else 0.0


def coverage(exe_functions: pathlib.Path | None = None, gta_reversed: pathlib.Path | None = None) -> dict:
    """Functions the port cites. Which functions count (and their gta-reversed file, for the areas)
    comes from tools/exe_names.py's index in SA_TOOLS_DIR or, with gta_reversed, is built from that
    checkout; the function ranges come from the Ghidra analysis or from exe_functions."""
    names = exe_names.build(gta_reversed) if gta_reversed else None
    ranges = ranges_from_file(exe_functions) if exe_functions else None
    names, cited = port_coverage.citations(names=names, ranges=ranges)
    areas: dict[str, list[int]] = defaultdict(lambda: [0, 0])
    files: dict[str, list[int]] = defaultdict(lambda: [0, 0])
    for address, entry in names.items():
        parts = entry["file"].replace("source/game_sa/", "").split("/")
        folder = parts[0] if len(parts) > 1 else ""
        if folder in SKIP_AREAS:
            continue
        if folder:
            area = AREAS.get(folder, "Other")
        else:
            stem = pathlib.Path(entry["file"]).stem
            area = next((name for pattern, name in ROOT_AREAS if re.search(pattern, stem, re.I)), AREAS_ROOT_FALLBACK)
        done = address in cited
        areas[area][0] += 1
        areas[area][1] += done
        stem = pathlib.Path(entry["file"]).stem
        files[stem][0] += 1
        files[stem][1] += done
    total = sum(t for t, _ in areas.values())
    done = sum(d for _, d in areas.values())
    top = sorted(((f, t, d) for f, (t, d) in files.items() if t >= 15), key=lambda r: (-r[2] / r[1], -r[1], r[0]))
    return {
        "total": total, "cited": done,
        "areas": sorted(({"name": a, "total": t, "cited": d} for a, (t, d) in areas.items()),
                        key=lambda r: (-r["total"], r["name"])),
        "complete_classes": [{"name": f, "total": t, "cited": d} for f, t, d in top[:12]],
        "skipped_areas": sorted(SKIP_AREAS - {"source"}),
        "names_from": (git("rev-parse", "--short", "HEAD", cwd=gta_reversed).strip() or None) if gta_reversed else None,
    }


def oracles_and_tests(build: pathlib.Path) -> dict:
    text = "\n".join(p.read_text(encoding="utf-8") for p in [ROOT / "CMakeLists.txt", *ROOT.glob("cmake/*.cmake")])
    oracles = len(re.findall(r"^\s*sa_add_oracle\(\s*\w", text, re.M))
    tests = None
    out = subprocess.run(["ctest", "-N", "--test-dir", str(build / "headless")],
                         capture_output=True, text=True)
    match = re.search(r"Total Tests:\s*(\d+)", out.stdout)
    if match:
        tests = int(match.group(1))
    return {"oracles": oracles, "tests": tests}


def scenarios(build: pathlib.Path) -> dict:
    data = json.loads((ROOT / "tools" / "scenarios.json").read_text(encoding="utf-8"))
    items = data if isinstance(data, list) else data["scenarios"]
    kinds = Counter(s.get("kind", "logic") for s in items)
    nightly = sorted((build / "scenarios").glob("nightly-*.txt"))
    last = None
    if nightly:
        head = nightly[-1].read_text(encoding="utf-8", errors="replace").splitlines()[0]
        match = re.search(r"(\d+) scenarios, (\d+) failed", head)
        if match:
            last = {"date": nightly[-1].stem.removeprefix("nightly-"), "run": int(match.group(1)),
                    "failed": int(match.group(2))}
    return {"count": len(items), "kinds": dict(kinds), "nightly": last}


def bugs() -> dict:
    counts = Counter()
    for line in (ROOT / "docs" / "bugs.ru.md").read_text(encoding="utf-8").splitlines():
        if not re.match(r"^\|\s*\d+\s*\|", line):
            continue
        cells = line.split(" | ")
        status = cells[2].strip().lower() if len(cells) > 2 else ""
        if status.startswith(("исправлен", "слит", "сделан", "закрыт", "готов")):
            counts["fixed"] += 1
        elif status.startswith("частично"):
            counts["partial"] += 1
        elif status.startswith(("не баг", "как в оригинале", "не воспроизвод", "дубль")):
            counts["closed"] += 1
        else:
            counts["open"] += 1
    return dict(counts)


def story() -> dict:
    path = ROOT / "docs" / "notes" / "story-coverage.ru.md"
    rows = []
    for line in path.read_text(encoding="utf-8").splitlines():
        match = re.match(r"^\|\s*(\d+)\s*\|\s*([A-Z0-9_]+)\s*\((\d+)\)\s*\|\s*([^|]*)\|\s*(\d+)\s*\|\s*(\d+)\s*%\s*\|\s*(\d+)\s*%", line)
        if match:
            rows.append({"mission": match.group(2), "title": match.group(4).strip(), "commands": int(match.group(5)),
                         "ready": int(match.group(6)), "in_vm": int(match.group(7))})
    updated = git("log", "-1", "--format=%cs", "--", str(path.relative_to(ROOT))).strip()
    return {"missions": rows, "updated": updated}


def activity(ref: str, days: int = 42) -> dict:
    since = (dt.date.today() - dt.timedelta(days=days)).isoformat()
    merges = Counter(git("log", ref, "--merges", f"--since={since}", "--format=%cs").split())
    commits = Counter(git("log", ref, "--no-merges", f"--since={since}", "--format=%cs").split())
    first = git("log", ref, "--reverse", "--format=%cs").split()[:1]
    span = [(dt.date.today() - dt.timedelta(days=i)).isoformat() for i in range(days - 1, -1, -1)]
    return {"days": [{"date": d, "merges": merges.get(d, 0), "commits": commits.get(d, 0)} for d in span],
            "total_commits": int(git("rev-list", "--count", ref).strip() or 0),
            "total_merges": int(git("rev-list", "--count", "--merges", ref).strip() or 0),
            "started": first[0] if first else None}


def setup_times() -> dict:
    """The headline numbers of docs/setup-times.md; a figure the text no longer states is left out."""
    text = (ROOT / "docs" / "setup-times.md").read_text(encoding="utf-8")
    found = {}
    patterns = {
        "quick_min": r"\*\*Total\*\*\s*\|\s*\*\*about ([\d.]+) min",
        "full_hours": r"about \*\*([\d.]+) hours?\*\* for the default",
        "full_disk_gb": r"Disk: about (\d+) GB for the project",
        "quick_tests": r"Result: (\d+) tests",
        "quick_compares": r"(\d+) executable comparisons ran",
        "measured": r"Measured (\d{4}-\d{2}-\d{2})",
    }
    for key, pattern in patterns.items():
        match = re.search(pattern, text)
        if match:
            value = match.group(1)
            found[key] = value if key == "measured" else float(value) if "." in value else int(value)
    match = re.search(r"about (\d+)(?:\D(\d+))? minutes once", text)
    if match:
        found["installs_min"] = int(match.group(1))
    return found


def load_history(path: pathlib.Path, from_report: bool) -> list:
    if not path.exists():
        return []
    data = json.loads(path.read_text(encoding="utf-8"))
    return data.get("history", []) if from_report else data


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=str(ROOT / "build" / "progress"))
    ap.add_argument("--site", action="store_true",
                    help="write the GitHub Pages site into --site-dir instead")
    ap.add_argument("--site-dir", default=str(ROOT / "site"))
    ap.add_argument("--build", default=str(ROOT / "build"),
                    help="build folder with headless/ (ctest -N) and scenarios/nightly-*.txt")
    ap.add_argument("--render-only", action="store_true",
                    help="redraw index.html from the progress.json already in the output folder (after a "
                         "change of the template) without recounting; only the setup times are re-read")
    ap.add_argument("--exe-functions", type=pathlib.Path,
                    help="function ranges from this file (data/exe-functions.txt) instead of the Ghidra analysis")
    ap.add_argument("--gta-reversed", type=pathlib.Path,
                    help="build the name index from this gta-reversed checkout instead of SA_TOOLS_DIR/exe-names.json")
    ap.add_argument("--previous", type=pathlib.Path,
                    help="the last published progress.json: its history is continued and its nightly "
                         "summary kept when the build folder has none")
    ap.add_argument("--ref", default="main", help="the revision whose history is counted (CI: HEAD)")
    args = ap.parse_args()
    out = pathlib.Path(args.site_dir if args.site else args.out)
    out.mkdir(parents=True, exist_ok=True)
    build = pathlib.Path(args.build)
    if args.render_only:
        report = json.loads((out / "progress.json").read_text(encoding="utf-8"))
        report["setup"] = setup_times()
        write_pages(out, report)
        return

    previous = json.loads(args.previous.read_text(encoding="utf-8")) \
        if args.previous and args.previous.exists() else None
    report = {
        "generated": dt.datetime.now().strftime("%Y-%m-%d %H:%M"),
        "commit": git("rev-parse", "--short", args.ref).strip(),
        "coverage": coverage(args.exe_functions, args.gta_reversed),
        "checks": oracles_and_tests(build),
        "scenarios": scenarios(build),
        "bugs": bugs(),
        "adrs": len(list((ROOT / "docs" / "adr").glob("[0-9][0-9][0-9][0-9]-*.ru.md"))) - 1,  # minus the template
        "story": story(),
        "activity": activity(args.ref),
        "setup": setup_times(),
    }
    if report["scenarios"]["nightly"] is None and previous:
        # The nightly run plays on the maintainer's machine; CI keeps the last summary published.
        report["scenarios"]["nightly"] = previous.get("scenarios", {}).get("nightly")
    # The site keeps its history inside progress.json, which is committed; the first site run starts
    # from <build>/progress/history.json if there is one.
    if previous:
        history = previous.get("history", [])
    elif not args.site:
        history = load_history(out / "history.json", False)
    elif (out / "progress.json").exists():
        history = load_history(out / "progress.json", True)
    else:
        history = load_history(build / "progress" / "history.json", False)
    point = {"date": report["generated"][:10], "cited": report["coverage"]["cited"],
             "oracles": report["checks"]["oracles"], "scenarios": report["scenarios"]["count"]}
    history = [h for h in history if h["date"] != point["date"]] + [point]
    if not args.site:
        (out / "history.json").write_text(json.dumps(history, indent=1), encoding="utf-8")
    report["history"] = history

    write_pages(out, report)


def write_pages(out: pathlib.Path, report: dict) -> None:
    (out / "progress.json").write_text(json.dumps(report, ensure_ascii=False, indent=1) + "\n",
                                       encoding="utf-8", newline="\n")
    template = (ROOT / "tools" / "progress" / "page.html").read_text(encoding="utf-8")
    # Both the site and the Artifact embed the data, so the page draws its numbers at once; "</" is
    # escaped so no string in the data can close the script element.
    page = template.replace("/*PROGRESS_DATA*/null", json.dumps(report, ensure_ascii=False).replace("</", "<\\/"))
    (out / "index.html").write_text(page, encoding="utf-8", newline="\n")
    c = report["coverage"]
    print(f"{out / 'index.html'}: {c['cited']} of {c['total']} functions cited "
          f"({percent(c['cited'], c['total']):.1f} %), {report['checks']['oracles']} oracles, "
          f"{report['scenarios']['count']} scenarios")


if __name__ == "__main__":
    main()
