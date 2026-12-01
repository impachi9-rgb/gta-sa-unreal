"""Keeps the contributors' backlog on GitHub Issues in step with the port's coverage of gta_sa.exe.

The backlog is one issue per gta-reversed file (a class or a system), split into parts of at most
CHUNK unported functions; files with only a few unported functions are bundled per directory and
area. Each issue lists the exe functions as a checklist that this script ticks from the port's
citations (tools/port_coverage.py), and carries a size (S/M/L by bytes of unported x86 code), a
path (`quick`: core and oracle only; `full`: needs the Unreal host or rendering) and an area.

The script only touches the issues it wrote: they carry a `<!-- sa-backlog:... -->` marker in the
body and were opened by the account running it. It creates missing issues, rewrites bodies and
managed labels (size, area, path) when coverage changed, and closes an issue once every function in
it is cited. It never changes `free`/`claimed`/`in review` on an existing issue (the claim workflow,
.github/workflows/backlog-claims.yml, owns those) and never reopens an issue a person closed.
Membership is read back from the existing issues, so a part keeps its functions when gta-reversed
names more of them; new functions go into new parts.

It needs the maintainer's Ghidra function ranges and gta-reversed name index (SA_TOOLS_DIR,
exe-functions.json and exe-names.json, as tools/port_coverage.py), so it runs on the maintainer's
machine, not in CI. GitHub access goes through the `gh` CLI. docs/backlog.md describes the backlog
for contributors.

Usage:
  python tools/sync_backlog.py --dry-run               print the plan (reads existing issues if it can)
  python tools/sync_backlog.py --dry-run --offline     the plan as if the repository had no issues
  python tools/sync_backlog.py --dry-run --show KEY    also print the body of one planned issue
  python tools/sync_backlog.py --limit 20              apply: create at most 20 new issues
  python tools/sync_backlog.py --bugs                  also import open bugs of docs/bugs.ru.md
  --repo OWNER/NAME   (default sonochiwa/gta-sa-unreal)
"""
from __future__ import annotations

import argparse
from collections import Counter, defaultdict
from dataclasses import dataclass, field
import json
import math
from pathlib import Path
import re
import subprocess
import sys
import time

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
sys.path.insert(0, str(HERE))

DEFAULT_REPO = "sonochiwa/gta-sa-unreal"
SITE_URL = "https://sonochiwa.github.io/gta-sa-unreal/"
MARKER = re.compile(r"<!--\s*sa-backlog:(\S+)\s*-->")
CHECK_LINE = re.compile(r"^- \[[ xX]\] `0x([0-9A-Fa-f]{6})`", re.M)
CHUNK = 15          # unported functions per issue at most
BUNDLE_BELOW = 8    # files with fewer unported functions are bundled per directory and area
SIZE_BYTES = ((1500, "S"), (6000, "M"))   # bytes of unported x86 code; above is L
BACKLOG_LABEL = "backlog"
MANAGED_PREFIXES = ("size:", "area:")
MANAGED_NAMES = {"quick", "full"}
CREATE_PAUSE = 2.0  # seconds between content-creating requests (GitHub's secondary rate limit)

# gta-reversed path (without "source/") -> area and path. First match wins.
FULL, QUICK = "full", "quick"
AREAS: list[tuple[str, str, str]] = [
    (r"^app/securom/", "ignore", FULL),
    (r"^app/", "platform", FULL),
    (r"^game_sa/(Pipelines|Plugins|RenderWare)/", "rendering", FULL),
    (r"^game_sa/(VisibilityPlugins|Renderer|RwHelper|Sprite2d|Sprite|PostEffects|Shadows|ShadowCamera"
     r"|RealTimeShadow\w*|StencilShadow\w*|Coronas|Clouds|Skidmarks|Lines|TxdStore\w*|Draw|Mirrors"
     r"|SpecialFX|BrightLights|MBlur|MotionBlurStreaks|RegisteredMotionBlurStreak|GrassRenderer"
     r"|PPTriPlantBuffer|PlantMgr|PlantSurfPropMgr|RenderBuffer|ShinyTexts|Gamma|PointLights"
     r"|WeaponEffects|BulletTraces|PlaneTrails?|PlaneBanners|Glass|FallingGlassPane|3dMarkers?"
     r"|Checkpoints?|Occlu\w*|ActiveOccluder|TimeCycle|Weather|MovingThings|Birds|Rubbish"
     r"|WaterCreature\w*|CustomRoadsignMgr|CustomCarPlateMgr|SpecialPlateHandler)\.cpp$",
     "rendering", FULL),
    (r"^game_sa/Plant/", "rendering", FULL),
    (r"^game_sa/Fx/", "fx", FULL),
    (r"^game_sa/Audio/(Hardware|Loaders)/", "audio", FULL),
    (r"^game_sa/Audio/", "audio", QUICK),
    (r"^game_sa/(Hud|HudColours|Radar|MenuManager|MenuSystem|Font|Frontend/.*|Text/.*|Messages"
     r"|LoadingScreen|Credits|UserDisplay|OnscreenCounterEntry|PlaceName|Localisation)\.cpp$",
     "ui", FULL),
    (r"^game_sa/(Frontend|Text)/", "ui", FULL),
    (r"^game_sa/(Pad|ControllerConfigManager|ControllerState|KeyboardState|MouseControllerState)\.cpp$",
     "input", QUICK),
    (r"^game_sa/(Streaming|StreamingInfo|CdStreamInfo|Directory|FileLoader|FileMgr|IplStore"
     r"|LoadMonitor|LoadedCarGroup|ModelInfoAccelerator|StreamedScripts|ColStore|IniFile"
     r"|C_PcSave|GenericGameStorage|\w*SaveStructure)\.cpp$", "streaming-io", FULL),
    (r"^game_sa/Models/", "models", FULL),
    (r"^game_sa/(Memory|Pools)/", "core", QUICK),
    (r"^game_sa/(MemoryMgr|Pools|References|Timer|Maths|General|Debug|Remote|Wor|common)\.cpp$",
     "core", QUICK),
    (r"^game_sa/Core/", "core", QUICK),
    (r"^game_sa/(Tasks|Events|DecisionMakers|Attractors|Conversations)/", "ped-ai", QUICK),
    (r"^game_sa/(Ped\w*|PlayerPedData|PlayerRelationshipRecorder|Acquaintance|InformFriends\w*"
     r"|InformGroup\w*|InterestingEvents|MentalState|Formation|Cover|CoverPoint|PatrolRoute"
     r"|EntityScanner|VehicleScanner|PedScanner|Gangs|GangWars|Population|PopCycle|Clothes\w*"
     r"|TagManager|PlayerInfo|Wanted|Darkel|SetPieces?|RoadBlocks)\.cpp$", "peds", QUICK),
    (r"^game_sa/Entity/Ped/", "peds", QUICK),
    (r"^game_sa/Entity/Vehicle/", "vehicles", QUICK),
    (r"^game_sa/(Car\w*|cHandlingDataMgr|cTransmission|VehicleAnimGroupData|VehicleRecording"
     r"|StuckCarCheck|UpsideDownCarCheck|TheCarGenerators|TrafficLights|TrainNode|Bridge"
     r"|DamageManager|BouncingPanel|CurrentVehicle|Remote|Garages?|Cranes|Escalators?"
     r"|AccidentManager)\.cpp$", "vehicles", QUICK),
    (r"^game_sa/(Cam|Camera|IdleCam)\.cpp$", "camera", QUICK),
    (r"^game_sa/(Collision|Ragdoll)/", "physics", QUICK),
    (r"^game_sa/(Entity/.*|World|SurfaceInfos_c|BreakManager_c|BreakObject_c|Rope|Ropes"
     r"|Explosion|FireManager|Fire|CreepingFire|WaterCannons?|WaterLevel|WindModifiers"
     r"|GridRef|SimpleTransform|CompressedMatrixNotAligned)\.cpp$", "world-physics", QUICK),
    (r"^game_sa/Entity/", "world-physics", QUICK),
    (r"^game_sa/(Weapon|WeaponInfo|BulletInfo|ProjectileInfo|ShotInfo|Pickups?|Projectile\w*)\.cpp$",
     "weapons", QUICK),
    (r"^game_sa/Scripts/", "scripts", QUICK),
    (r"^game_sa/(TheZones|Zone|CullZones|EntryExit\w*|PathFind|Shopping|Stats|GameLogic|Game"
     r"|Replay\w*|ReplayBlockType|CutsceneMgr|StuntJumpManager|ScriptResourceManager"
     r"|ScriptsForBrains|SearchLight|Curves|ModelIndices|Checkpoint)\.cpp$", "game", QUICK),
    (r"^game_sa/Interior/", "game", QUICK),
    (r"^game_sa/Animation/", "animation", QUICK),
    (r"", "game", QUICK),
]
AREA_RULES = [(re.compile(p), a, w) for p, a, w in AREAS]


def classify(file: str) -> tuple[str, str]:
    """(area, path) of a gta-reversed file."""
    short = file.removeprefix("source/")
    for pattern, area, path in AREA_RULES:
        if pattern.search(short):
            return area, path
    raise AssertionError("the last rule matches everything")


@dataclass
class Func:
    address: int
    name: str
    file: str            # gta-reversed file, "source/game_sa/..."
    size: int            # bytes from the Ghidra ranges, 0 when unknown
    cited: bool
    cited_in: list[str] = field(default_factory=list)   # "Source/...:line"


@dataclass
class Part:
    key: str                     # marker value, e.g. "file:game_sa/Camera.cpp#2"
    group: str                   # key without "#n"
    title: str
    funcs: list[Func]
    area: str
    path: str
    files: list[str]             # gta-reversed files covered

    @property
    def unported(self) -> list[Func]:
        return [f for f in self.funcs if not f.cited]

    @property
    def size_label(self) -> str:
        unported_bytes = sum(f.size for f in self.unported)
        for limit, label in SIZE_BYTES:
            if unported_bytes < limit:
                return label
        return "L"

    def labels(self) -> list[str]:
        return [BACKLOG_LABEL, f"size:{self.size_label}", f"area:{self.area}", self.path]


# ---------------------------------------------------------------------------------------------
# Coverage data


def load_functions() -> list[Func]:
    """Every named exe function with its size and whether the port cites it (port_coverage)."""
    import port_coverage
    names, ranges = port_coverage.load()
    _, cited = port_coverage.citations()
    sizes = {start: end - start + 1 for start, end in ranges}
    funcs = []
    for address, entry in sorted(names.items()):
        places = [p for p in cited.get(address, []) if p.startswith("Source/")]
        funcs.append(Func(address, entry["name"], entry["file"], sizes.get(address, 0),
                          address in cited, places))
    return funcs


def oracle_index() -> dict[str, Counter]:
    """gta-reversed file -> Counter of oracle scripts (tools/*oracle*.py) citing its functions."""
    import port_coverage
    names, ranges = port_coverage.load()
    starts = [s for s, _ in ranges]
    index: dict[str, Counter] = defaultdict(Counter)
    for script in sorted(HERE.glob("*oracle*.py")):
        seen = set()
        for match in port_coverage.ADDRESS.finditer(script.read_text(encoding="utf-8", errors="replace")):
            address = int(match.group(1), 16)
            if not port_coverage.TEXT_START <= address < port_coverage.TEXT_END:
                continue
            entry = port_coverage.containing(ranges, starts, address)
            entry = entry if entry is not None else (address if address in names else None)
            if entry in names and entry not in seen:
                seen.add(entry)
                index[names[entry]["file"]][script.name] += 1
    return index


# ---------------------------------------------------------------------------------------------
# Planning


def short_file(file: str) -> str:
    return file.removeprefix("source/").removeprefix("game_sa/")


def class_of(funcs: list[Func]) -> str:
    owners = Counter(f.name.split("::")[0] for f in funcs if "::" in f.name)
    return owners.most_common(1)[0][0] if owners else Path(funcs[0].file).stem


def split_even(funcs: list[Func], cap: int) -> list[list[Func]]:
    parts = math.ceil(len(funcs) / cap)
    size = math.ceil(len(funcs) / parts)
    return [funcs[i:i + size] for i in range(0, len(funcs), size)]


def pack_files(by_file: dict[str, list[Func]], cap: int) -> list[list[Func]]:
    """Whole files, in name order, packed greedily into parts of at most cap functions."""
    parts: list[list[Func]] = []
    current: list[Func] = []
    for file in sorted(by_file):
        funcs = by_file[file]
        if current and len(current) + len(funcs) > cap:
            parts.append(current)
            current = []
        current = current + funcs
    if current:
        parts.append(current)
    return parts


def make_title(group: str, funcs: list[Func], index: int) -> str:
    kind, name = group.split(":", 1)
    unported = sum(1 for f in funcs if not f.cited)
    if kind == "file":
        return f"Port {class_of(funcs)} ({name}) #{index}: {unported} functions"
    folder, area = name.split("@")
    classes = sorted({class_of([f]) for f in funcs})
    shown = ", ".join(classes[:3]) + (f" +{len(classes) - 3}" if len(classes) > 3 else "")
    return f"Port {shown} ({folder}, {area}): {unported} functions"


def plan_parts(funcs: list[Func], existing: dict[str, set[int]]) -> list[Part]:
    """Parts to keep in the backlog. `existing` maps an issue's marker key to its addresses."""
    by_address = {f.address: f for f in funcs}
    taken = set().union(*existing.values()) if existing else set()
    parts: dict[str, Part] = {}

    def part(key: str, members: list[Func]) -> Part:
        group, index = key.rsplit("#", 1)
        files = sorted({f.file for f in members})
        area, path = classify(files[0])
        if any(classify(f)[1] == FULL for f in files):
            path = FULL
        return Part(key, group, make_title(group, members, int(index)), members, area, path, files)

    # Existing issues keep their functions (those gta-reversed still names).
    for key, addresses in existing.items():
        if not key.startswith(("file:", "bundle:")):
            continue
        members = [by_address[a] for a in sorted(addresses) if a in by_address]
        if members:
            parts[key] = part(key, members)

    # Unported functions nobody's issue holds yet go into new parts.
    by_file: dict[str, list[Func]] = defaultdict(list)
    for f in funcs:
        if not f.cited and f.address not in taken and classify(f.file)[0] != "ignore":
            by_file[f.file].append(f)
    groups: dict[str, list[list[Func]]] = {}
    bundles: dict[str, dict[str, list[Func]]] = defaultdict(dict)
    for file, members in by_file.items():
        if len(members) >= BUNDLE_BELOW:
            groups[f"file:{short_file(file)}"] = split_even(members, CHUNK)
        else:
            folder = Path(short_file(file)).parent.as_posix()
            folder = "game_sa" if folder == "." else folder
            bundles[f"bundle:{folder}@{classify(file)[0]}"][file] = members
    for group, by in bundles.items():
        groups[group] = pack_files(by, CHUNK)
    used = defaultdict(int)
    for key in existing:
        if not key.startswith(("file:", "bundle:")):
            continue
        group, index = key.rsplit("#", 1)
        used[group] = max(used[group], int(index))
    for group, chunks in sorted(groups.items()):
        for chunk in chunks:
            used[group] += 1
            key = f"{group}#{used[group]}"
            parts[key] = part(key, chunk)
    return sorted(parts.values(), key=lambda p: p.key)


def priority(p: Part, file_ratio: dict[str, float]) -> tuple:
    """Creation order under --limit: core-only work first, then systems the port has started."""
    started = max(file_ratio.get(f, 0.0) for f in p.files)
    return (p.path != QUICK, -round(started, 2), "SML".index(p.size_label), p.key)


# ---------------------------------------------------------------------------------------------
# Bodies


def body_for(p: Part, repo: str, oracles: dict[str, Counter], places: dict[str, Counter]) -> str:
    unported = p.unported
    lines = [f"<!-- sa-backlog:{p.key} -->",
             "Port these functions of `gta_sa.exe` 1.0 US into the portable core "
             "(`Source/SaGameCore`) and prove them with an oracle. The executable is the source of "
             "truth; gta-reversed is a name map only.",
             "",
             f"- **System:** {', '.join(f'`{f}`' for f in p.files)} (gta-reversed "
             + ("files)" if len(p.files) > 1 else "file)"),
             f"- **Area:** `area:{p.area}` · **Path:** `{p.path}` "
             + ("(core and oracle only; no Unreal needed)" if p.path == QUICK
                else "(needs the Unreal host or rendering, and your converted content)"),
             f"- **Size:** `size:{p.size_label}` ({sum(f.size for f in unported)} bytes of x86 "
             f"code unported)",
             "",
             "### Functions",
             ""]
    for f in p.funcs:
        mark = "x" if f.cited else " "
        where = f" — cited in `{f.cited_in[0]}`" if f.cited and f.cited_in else ""
        size = f" ({f.size} bytes)" if f.size else ""
        lines.append(f"- [{mark}] `0x{f.address:X}` `{f.name}`{size}{where}")
    done = len(p.funcs) - len(unported)
    lines += ["", f"{done} of {len(p.funcs)} cited by the port. The list is ticked by "
              "`tools/sync_backlog.py` from `tools/port_coverage.py` (a function counts once its "
              "address is written in `Source/`).", "", "### Where to start", ""]
    cited_in = Counter()
    for file in p.files:
        cited_in.update(places.get(file, Counter()))
    if cited_in:
        lines.append("- The port already cites this system in "
                     + ", ".join(f"`{x}`" for x, _ in cited_in.most_common(3)) + ".")
    scripts = Counter()
    for file in p.files:
        scripts.update(oracles.get(file, Counter()))
    if scripts:
        hints = []
        for script, count in scripts.most_common(2):
            feature = re.sub(r"^prepare_|_oracle\.py$", "", script)
            test = ROOT / "tests" / f"{feature}_comparison.cpp"
            pair = f"`tools/{script}`" + (f" + `tests/{test.name}`" if test.exists() else "")
            hints.append(f"{pair} (already runs {count} functions of this system)")
        lines.append("- Suggested oracle: extend " + "; or ".join(hints) + ".")
    else:
        lines.append("- Suggested oracle: a new pair `tools/prepare_<feature>_oracle.py` + "
                     "`tests/<feature>_comparison.cpp`, registered with `sa_add_oracle` "
                     "(`cmake/Oracles.cmake`); follow `money` (`cmake/Money.cmake`).")
    first = unported[0] if unported else p.funcs[0]
    lines += [f"- Read each function in your own `gta_sa.exe`, starting at `0x{first.address:X}`: "
              f"`python tools/exe_disasm.py <gta_sa.exe> 0x{first.address:X}` (Capstone only), or "
              f"with the `sa-exe` Ghidra set-up, "
              f"`python tools/exe_mcp.py --call decompile 0x{first.address:X}`.",
              "",
              "### Done when",
              "",
              "- every box above is ticked: each function is ported with its address cited next "
              "to it, or the note says why it is left out;",
              "- the oracle matches the port bit for bit, and deliberate breakages of the port are "
              "caught (say how many in the PR);",
              "- `docs/notes/<system>.ru.md` (or English) lists what is ported, what is not, and "
              "the deviations;",
              "- the PR says `Closes #<this issue>` and fills the template's `Model:` line.",
              "",
              "---",
              f"Comment `/claim` to take it ([how the backlog works](https://github.com/{repo}/blob/"
              f"main/docs/backlog.md)) · [Progress site]({SITE_URL}) · Generated by "
              "`tools/sync_backlog.py`; edits to this body are overwritten on the next sync."]
    return "\n".join(lines) + "\n"


# ---------------------------------------------------------------------------------------------
# Bugs from docs/bugs.ru.md

BUG_ROW = re.compile(r"^\|\s*(\d+)\s*\|(.*?)\|(.*?)\|(.*)\|\s*$")
# Statuses of docs/bugs.ru.md that leave work for a contributor (cause unknown or partly fixed).
# "Fixed, waiting for the owner's check" and "as in the exe" rows are not offered.
OPEN_STATUS = re.compile(r"^\s*(открыт|причина найдена|не найден|частично|исправлено частично"
                         r"|нужен кадр|не воспроизвед)", re.I)


@dataclass
class Bug:
    number: int
    seen: str
    status: str
    known: str

    @property
    def key(self) -> str:
        return f"bug:{self.number}"


def load_bugs(path: Path = ROOT / "docs" / "bugs.ru.md") -> dict[int, Bug]:
    """Every row of the open-bugs table, open for contributors or not."""
    bugs: dict[int, Bug] = {}
    section = ""
    for line in path.read_text(encoding="utf-8").splitlines():
        if line.startswith("## "):
            section = line
        match = BUG_ROW.match(line)
        if match and section.startswith("## Открытые"):
            number = int(match.group(1))
            bugs[number] = Bug(number, match.group(2).strip(), match.group(3).strip(),
                               match.group(4).strip())
    return bugs


def bug_open(bug: Bug) -> bool:
    return bool(OPEN_STATUS.match(bug.status)) and "ждёт проверки" not in bug.status


def bug_title(bug: Bug) -> str:
    text = re.sub(r"\s+", " ", bug.seen)
    if len(text) > 90:
        text = text[:87].rsplit(" ", 1)[0] + "…"
    return f"Bug {bug.number}: {text}"


def bug_body(bug: Bug, repo: str) -> str:
    return "\n".join([
        f"<!-- sa-backlog:{bug.key} -->",
        f"Imported from `docs/bugs.ru.md`, row {bug.number} (the maintainer's bug list, kept in "
        "Russian as written). Checking against the original game needs your own copy of GTA SA "
        "1.0 US; a frame of the original settles \"is it like this in the original\".",
        "",
        "**Что видит пользователь:** " + bug.seen,
        "",
        "**Статус:** " + bug.status,
        "",
        "**Что известно:** " + bug.known,
        "",
        "---",
        f"Comment `/claim` to take it ([how the backlog works](https://github.com/{repo}/blob/"
        f"main/docs/backlog.md)) · [Progress site]({SITE_URL}) · Generated by "
        "`tools/sync_backlog.py --bugs`; edits to this body are overwritten on the next sync.",
    ]) + "\n"


# ---------------------------------------------------------------------------------------------
# GitHub


class GitHub:
    """The few REST calls the sync needs, through the gh CLI (its login and token)."""

    def __init__(self, repo: str):
        self.repo = repo

    def api(self, path: str, method: str = "GET", body: dict | None = None, paginate=False):
        command = ["gh", "api", "-X", method, path, "-H", "Accept: application/vnd.github+json"]
        if paginate:
            command += ["--paginate", "--slurp"]
        if body is not None:
            command += ["--input", "-"]
        out = subprocess.run(command, input=json.dumps(body) if body is not None else None,
                             capture_output=True, text=True, encoding="utf-8")
        if out.returncode:
            raise RuntimeError(f"gh api {method} {path}: {out.stderr.strip()}")
        data = json.loads(out.stdout) if out.stdout.strip() else None
        if paginate:
            data = [item for page in data for item in page]
        return data

    def me(self) -> str:
        return self.api("user")["login"]

    def backlog_issues(self) -> list[dict]:
        items = self.api(f"repos/{self.repo}/issues?state=all&labels={BACKLOG_LABEL}&per_page=100",
                         paginate=True)
        return [i for i in items if "pull_request" not in i]

    def labels(self) -> set[str]:
        return {l["name"] for l in self.api(f"repos/{self.repo}/labels?per_page=100", paginate=True)}

    def create_label(self, name: str, color: str, description: str):
        self.api(f"repos/{self.repo}/labels", "POST",
                 {"name": name, "color": color, "description": description})

    def create(self, title: str, body: str, labels: list[str]) -> int:
        return self.api(f"repos/{self.repo}/issues", "POST",
                        {"title": title, "body": body, "labels": labels})["number"]

    def update(self, number: int, **fields):
        self.api(f"repos/{self.repo}/issues/{number}", "PATCH", fields)

    def comment(self, number: int, text: str):
        self.api(f"repos/{self.repo}/issues/{number}/comments", "POST", {"body": text})


LABELS = {  # name -> (colour, description); the claim workflow uses the same names.
    BACKLOG_LABEL: ("5319e7", "Managed by tools/sync_backlog.py"),
    "free": ("0e8a16", "Nobody works on it: comment /claim to take it"),
    "claimed": ("fbca04", "Someone works on it (/unclaim releases it)"),
    "in review": ("1d76db", "A pull request that closes it is open"),
    "bug": ("d73a4a", "Something the port does differently from the original"),
    QUICK: ("c2e0c6", "Core and oracle only: no Unreal, no converted content"),
    FULL: ("f9d0c4", "Needs the Unreal host or rendering and converted content"),
    "size:S": ("ededed", "Under 1.5 KB of x86 code to port"),
    "size:M": ("bfdadc", "1.5 to 6 KB of x86 code to port"),
    "size:L": ("7f8c8d", "Over 6 KB of x86 code to port"),
}


def wanted_labels(desired: list[str], current: list[str]) -> list[str]:
    """Current labels with the managed ones replaced by the desired ones."""
    kept = [l for l in current if not l.startswith(MANAGED_PREFIXES) and l not in MANAGED_NAMES]
    return sorted(set(kept) | set(desired))


# ---------------------------------------------------------------------------------------------
# Sync


@dataclass
class Action:
    kind: str          # create, update, close, keep, closed, orphan
    key: str
    title: str
    number: int | None = None
    body: str = ""
    labels: list[str] = field(default_factory=list)
    comment: str = ""
    part: Part | None = None


def own_issues(issues: list[dict], me: str | None) -> dict[str, dict]:
    """Marker key -> issue, for issues this script wrote (marker and author)."""
    mine = {}
    for issue in issues:
        match = MARKER.search(issue.get("body") or "")
        if not match:
            continue
        if me and issue.get("user", {}).get("login") != me:
            continue
        mine[match.group(1)] = issue
    return mine


def plan(funcs: list[Func], issues: dict[str, dict], repo: str, oracles: dict[str, Counter],
         bugs: dict[int, Bug] | None) -> list[Action]:
    existing = {k: {int(a, 16) for a in CHECK_LINE.findall(i.get("body") or "")}
                for k, i in issues.items()}
    file_totals: dict[str, list[int]] = defaultdict(lambda: [0, 0])
    for f in funcs:
        file_totals[f.file][0] += 1
        file_totals[f.file][1] += f.cited
    ratio = {file: done / total for file, (total, done) in file_totals.items()}
    places: dict[str, Counter] = defaultdict(Counter)
    for f in funcs:
        places[f.file].update(c.split(":")[0] for c in f.cited_in)

    actions: list[Action] = []
    parts = plan_parts(funcs, existing)
    for p in sorted(parts, key=lambda p: priority(p, ratio)):
        body = body_for(p, repo, oracles, places)
        issue = issues.get(p.key)
        all_done = not p.unported
        if issue is None:
            if not all_done:
                actions.append(Action("create", p.key, p.title, body=body,
                                      labels=p.labels() + ["free"], part=p))
            continue
        current = [l["name"] for l in issue.get("labels", [])]
        labels = wanted_labels(p.labels(), current)
        changed = issue.get("body") != body or issue.get("title") != p.title or sorted(current) != labels
        if issue["state"] == "closed" and all_done:
            actions.append(Action("keep", p.key, p.title, issue["number"]))
        elif issue["state"] == "open" and all_done:
            actions.append(Action("close", p.key, p.title, issue["number"], body, labels,
                                  "Every function in this issue is now cited by the port "
                                  "(`tools/port_coverage.py`); closing.", part=p))
        elif issue["state"] == "closed" and not all_done:
            # Never reopen: a person or a merged PR closed it. Report it for the maintainer.
            actions.append(Action("closed", p.key, p.title, issue["number"], body, labels, part=p))
        elif changed:
            actions.append(Action("update", p.key, p.title, issue["number"], body, labels, part=p))
        else:
            actions.append(Action("keep", p.key, p.title, issue["number"], part=p))

    if bugs is not None:
        for bug in sorted(bugs.values(), key=lambda b: b.number):
            issue = issues.get(bug.key)
            title, body = bug_title(bug), bug_body(bug, repo)
            if issue is None:
                if bug_open(bug):
                    actions.append(Action("create", bug.key, title, body=body,
                                          labels=[BACKLOG_LABEL, "bug", "free"]))
                continue
            current = [l["name"] for l in issue.get("labels", [])]
            if issue["state"] == "open" and not bug_open(bug):
                actions.append(Action("close", bug.key, title, issue["number"], body, current,
                                      f"`docs/bugs.ru.md` now says: {bug.status}"))
            elif issue["state"] == "open" and (issue.get("body") != body or issue.get("title") != title):
                actions.append(Action("update", bug.key, title, issue["number"], body, current))
            else:
                actions.append(Action("keep", bug.key, title, issue["number"]))
        for key, issue in issues.items():
            if key.startswith("bug:") and int(key[4:]) not in bugs and issue["state"] == "open":
                actions.append(Action("close", key, issue["title"], issue["number"],
                                      issue.get("body", ""), [l["name"] for l in issue["labels"]],
                                      "This row is no longer in the open bugs of `docs/bugs.ru.md`."))
    return actions


def report(actions: list[Action], limit: int | None) -> None:
    kinds = Counter(a.kind for a in actions)
    creates = [a for a in actions if a.kind == "create"]
    shown = creates if limit is None else creates[:limit]
    print(f"plan: {kinds['create']} to create"
          + (f" ({len(shown)} now, --limit {limit})" if limit is not None else "")
          + f", {kinds['update']} to update, {kinds['close']} to close, {kinds['keep']} unchanged, "
          f"{kinds['closed']} closed by people with functions still uncited")
    parts = [a.part for a in actions if a.part and a.kind in ("create", "update", "keep")]
    if parts:
        funcs = sum(len(p.unported) for p in parts)
        print(f"open function issues: {len(parts)}, {funcs} unported functions in them")
        print("  size: " + ", ".join(f"{k} {v}" for k, v in sorted(Counter(p.size_label for p in parts).items())))
        print("  path: " + ", ".join(f"{k} {v}" for k, v in sorted(Counter(p.path for p in parts).items())))
        areas = Counter(p.area for p in parts)
        print("  area: " + ", ".join(f"{k} {v}" for k, v in areas.most_common()))
        kinds_of = Counter(p.key.split(":")[0] for p in parts)
        print("  kind: " + ", ".join(f"{k} {v}" for k, v in sorted(kinds_of.items())))
    bugs = [a for a in actions if a.key.startswith("bug:") and a.kind == "create"]
    if bugs:
        print(f"bugs to import: {len(bugs)}")
    for a in actions:
        if a.kind in ("close", "closed"):
            print(f"  {a.kind:6} #{a.number} {a.title}")
    print(f"first {min(len(shown), 25)} to create:")
    for a in shown[:25]:
        tags = " ".join(l for l in a.labels if l != BACKLOG_LABEL)
        print(f"  {a.key:58} [{tags}]  {a.title}")


def apply(gh: GitHub, actions: list[Action], limit: int | None) -> None:
    have = gh.labels()
    needed = {l for a in actions for l in a.labels}
    for name in sorted(needed - have):
        colour, description = LABELS.get(name, ("c5def5", "Area of the port" if name.startswith("area:") else ""))
        gh.create_label(name, colour, description)
        print(f"label {name}")
    created = 0
    for a in actions:
        if a.kind == "create":
            if limit is not None and created >= limit:
                continue
            number = gh.create(a.title, a.body, a.labels)
            created += 1
            print(f"created #{number} {a.title}")
            time.sleep(CREATE_PAUSE)
        elif a.kind == "update":
            gh.update(a.number, title=a.title, body=a.body, labels=a.labels)
            print(f"updated #{a.number} {a.title}")
        elif a.kind == "close":
            gh.update(a.number, title=a.title, body=a.body, labels=a.labels)
            gh.comment(a.number, a.comment)
            gh.update(a.number, state="closed", state_reason="completed")
            print(f"closed #{a.number} {a.title}")
            time.sleep(CREATE_PAUSE)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--repo", default=DEFAULT_REPO)
    parser.add_argument("--dry-run", action="store_true", help="print the plan, change nothing")
    parser.add_argument("--offline", action="store_true", help="do not read GitHub (implies --dry-run)")
    parser.add_argument("--limit", type=int, help="create at most N new issues")
    parser.add_argument("--bugs", action="store_true", help="also sync open bugs of docs/bugs.ru.md")
    parser.add_argument("--show", metavar="KEY", help="print the planned body of one issue key")
    args = parser.parse_args(argv)
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    if args.offline:
        args.dry_run = True

    funcs = load_functions()
    oracles = oracle_index()
    bugs = load_bugs() if args.bugs else None
    gh = GitHub(args.repo)
    issues: dict[str, dict] = {}
    if not args.offline:
        try:
            issues = own_issues(gh.backlog_issues(), gh.me())
        except RuntimeError as error:
            if not args.dry_run:
                raise
            print(f"note: could not read {args.repo} ({error}); planning as if it had no issues")
    actions = plan(funcs, issues, args.repo, oracles, bugs)
    report(actions, args.limit)
    if args.show:
        match = [a for a in actions if a.key == args.show]
        print(f"\n--- {args.show}: " + (match[0].title + "\n" + match[0].body if match else "not planned"))
    if not args.dry_run:
        apply(gh, actions, args.limit)
    return 0


if __name__ == "__main__":
    sys.exit(main())
