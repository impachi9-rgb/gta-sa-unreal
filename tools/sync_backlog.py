"""Keeps the contributors' backlog on GitHub Issues in step with the port's coverage of gta_sa.exe.

The backlog is one issue per gta-reversed file (a class or a system), split into parts of at most
CHUNK unported functions; files with only a few unported functions are bundled per directory and
area. Each issue lists the exe functions as a checklist that this script ticks from the port's
citations (tools/port_coverage.py), and carries a size (S/M/L by bytes of unported x86 code), a
path and an area. The path follows what an oracle for the functions needs: `quick` when it runs
gta_sa.exe alone; `full` when it reads converted content (CONTENT_SYSTEMS; the body says which) or
the system needs the Unreal host (AREAS). Existing oracle scripts are split the same way from their
sa_add_oracle blocks (oracle_needs), and a quick issue only suggests the exe-only ones. A function
that is a `jmp` into the copy-protected section is sized by the body the jump leads to.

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
  python tools/sync_backlog.py --bugs --allow-russian-bugs
                                                       also import open bugs of docs/bugs.ru.md; not for
                                                       the public backlog yet (see main())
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
MANAGED_PREFIXES = ("size:", "area:", "priority:")
MANAGED_NAMES = {"quick", "full"}
CREATE_PAUSE = 7.5  # seconds between content-creating requests: GitHub allows about 500 an hour
RATE_LIMIT_WAIT = 120  # seconds to wait when GitHub still answers with its secondary rate limit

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

# Systems whose functions work on data the game loads from its files (collision models, path
# nodes, animations, zone and surface tables): an oracle for them runs the executable's own loader
# on the player's converted content, so the issue needs step 0 without Unreal. `full` with the
# reason in the body. Matched like AREAS, against the gta-reversed path without "source/". Only
# systems where that holds for most functions: CShopping or CWeaponInfo also load a .dat file, but
# most of their functions can be fed a few entries in emulated memory, so they stay `quick`.
CONTENT_SYSTEMS: list[tuple[str, str]] = [
    (r"^game_sa/Collision/", "collision models (`content/collision`)"),
    (r"^game_sa/Animation/", "animations (`content/anims`, `data/animgrp.dat`)"),
    (r"^game_sa/PathFind\.cpp$", "path nodes (`content/paths`)"),
    (r"^game_sa/(CutsceneMgr|Cutscene\w*)\.cpp$", "cutscene data (`content/cutscene`)"),
    (r"^game_sa/WaterLevel\.cpp$", "`water.dat`"),
    (r"^game_sa/cHandlingDataMgr\.cpp$", "`handling.cfg`"),
    (r"^game_sa/(TheZones|Zone)\.cpp$", "`map.zon` and `info.zon`"),
    (r"^game_sa/PopCycle\.cpp$", "`popcycle.dat`, `pedgrp.dat`, `cargrp.dat`"),
    (r"^game_sa/SurfaceInfos_c\.cpp$", "`surfinfo.dat`"),
    (r"^game_sa/ClothesBuilder\.cpp$", "player clothes models (`content/peds`)"),
]
CONTENT_RULES = [(re.compile(p), why) for p, why in CONTENT_SYSTEMS]
# What a part needs, from least to most: only gta_sa.exe, converted content, the Unreal host.
EXE, CONTENT, HOST = "exe", "content", "host"


def classify(file: str) -> tuple[str, str]:
    """(area, path) of a gta-reversed file by its folder (AREAS); plan_parts refines the path."""
    short = file.removeprefix("source/")
    for pattern, area, path in AREA_RULES:
        if pattern.search(short):
            return area, path
    raise AssertionError("the last rule matches everything")


# What a part gives the game, for the `priority:` label and the order of work (docs/backlog.md).
# `engine`: machinery the port gets from Unreal instead (platform layer, RenderWare and its
# pipelines and plugins, memory and pools, the CD/IMG streaming and file layer, intrusive lists):
# worth porting only when a gameplay system or a save needs it. `visual`: what the game draws and
# shows (rendering effects, FX, HUD and menus). `gameplay`: everything the player does and meets.
# Matched against the gta-reversed path without "source/"; first match wins.
GAMEPLAY, VISUAL, ENGINE = "gameplay", "visual", "engine"
TIERS: list[tuple[str, str]] = [
    # Plugins that carry game logic, not RenderWare plumbing: animation blending, 2D effects
    # (lights, ped attractors, escalators) and breakable objects.
    (r"^game_sa/Plugins/(RpAnimBlendPlugin|TwoDEffectPlugin|BreakablePlugin)/", GAMEPLAY),
    (r"^app/", ENGINE),
    (r"^game_sa/(Pipelines|Plugins|RenderWare|Memory|Pools)/", ENGINE),
    (r"^game_sa/(MemoryMgr|Pools|RwHelper|TxdStore\w*|CdStreamInfo|Directory|FileMgr|Streaming"
     r"|StreamingInfo|ModelInfoAccelerator|LoadMonitor|IniFile|Debug|Remote)\.cpp$", ENGINE),
    (r"^game_sa/Core/(QuadTreeNode|MatrixLink\w*|KeyGen|Link\w*|List_c|PtrList\w*|PtrNode\w*"
     r"|EntryInfo\w*|Pool)\b", ENGINE),
]
TIER_RULES = [(re.compile(p), t) for p, t in TIERS]
TIER_ORDER = (GAMEPLAY, VISUAL, ENGINE)
TIER_LINES = {
    GAMEPLAY: "something the player does or meets in the game: the most wanted work",
    VISUAL: "what the game draws or shows; wanted after the gameplay that uses it",
    ENGINE: "machinery Unreal provides in the port; port it only when a gameplay system or a save "
            "needs it, and say which in the pull request",
}


def tier_of(file: str) -> str:
    short = file.removeprefix("source/")
    found = next((t for pattern, t in TIER_RULES if pattern.search(short)), None)
    if found:
        return found
    return VISUAL if classify(file)[0] in ("rendering", "fx", "ui") else GAMEPLAY


def content_reason(file: str) -> str | None:
    short = file.removeprefix("source/")
    return next((why for pattern, why in CONTENT_RULES if pattern.search(short)), None)


@dataclass
class Func:
    address: int
    name: str
    file: str            # gta-reversed file, "source/game_sa/..."
    size: int            # bytes from the Ghidra ranges, 0 when unknown
    cited: bool
    cited_in: list[str] = field(default_factory=list)   # "Source/...:line"
    protected: int | None = None   # jump target in the copy-protected section, if it is one


@dataclass
class Part:
    key: str                     # marker value, e.g. "file:game_sa/Camera.cpp#2"
    group: str                   # key without "#n"
    title: str
    funcs: list[Func]
    area: str
    path: str
    files: list[str]             # gta-reversed files covered
    needs: str = EXE             # EXE, CONTENT or HOST
    content: list[str] = field(default_factory=list)   # what converted content, when CONTENT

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

    @property
    def tier(self) -> str:
        """The most wanted tier among its files (a bundle with one gameplay file is gameplay)."""
        return min((tier_of(f) for f in self.files), key=TIER_ORDER.index)

    def labels(self) -> list[str]:
        return [BACKLOG_LABEL, f"size:{self.size_label}", f"area:{self.area}", f"priority:{self.tier}",
                self.path]


# ---------------------------------------------------------------------------------------------
# Coverage data


PROTECTED = (0x1556000, 0x1577000)   # .HOODLUM, the copy-protected section of gta_sa.exe 1.0 US


def protected_body_size(image, target: int) -> int:
    """Bytes of the code reached from `target` inside the protected section.

    Ghidra has no functions there, so the body is walked with Capstone: every branch that stays in
    the section is followed, calls are stepped over, and the walk ends at a `ret` or a jump out of
    the section (back into .text). The protection's inline stubs (`push ss`/`pop ss` helpers
    behind a computed `call eax`) are counted with the body; they are a few dozen bytes."""
    import capstone
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    md.detail = True
    seen: set[int] = set()
    size = 0
    pending = [target]
    while pending and size < 0x10000:
        address = pending.pop()
        while PROTECTED[0] <= address < PROTECTED[1] and address not in seen:
            try:
                code = image.read(address, 16)
            except ValueError:
                break
            insn = next(md.disasm(code, address), None)
            if insn is None:
                break
            seen.add(address)
            size += insn.size
            address += insn.size
            if insn.mnemonic in ("ret", "retf", "iretd", "int3", "hlt"):
                break
            if insn.group(capstone.CS_GRP_JUMP):
                op = insn.operands[0] if insn.operands else None
                destination = op.imm if op is not None and op.type == capstone.x86.X86_OP_IMM else None
                if insn.mnemonic == "jmp":
                    if destination is None:
                        break
                    address = destination
                elif destination is not None:
                    pending.append(destination)
    return size


IMAGE_START, IMAGE_END = 0x401000, 0x1577000  # .text up to the end of .HOODLUM


def load_functions() -> list[Func]:
    """Every named exe function with its size and whether the port cites it (port_coverage).

    A function that is only a `jmp` into the copy-protected section has no Ghidra range; it is
    sized by the jump target's body (protected_body_size) when the executable can be read."""
    import port_coverage
    names, ranges = port_coverage.load()
    _, cited = port_coverage.citations()
    sizes = {start: end - start + 1 for start, end in ranges}
    image = exe_image()
    funcs = []
    for address, entry in sorted(names.items()):
        if not IMAGE_START <= address < IMAGE_END:
            continue  # gta-reversed's placeholder for an unknown address (0xDEADBEEF)
        places = [p for p in cited.get(address, []) if p.startswith("Source/")]
        func = Func(address, entry["name"], entry["file"], sizes.get(address, 0),
                    address in cited, places)
        target = protected_target(image, address) if image is not None else None
        if target is not None:
            func.protected = target
            func.size = 5 + protected_body_size(image, target)
        funcs.append(func)
    return funcs


def exe_image():
    """The maintainer's gta_sa.exe (SA_EXE) as a tools/exe_disasm.py Image, or None."""
    import sa_paths
    path = sa_paths.sa_path_or("SA_EXE")
    if path is None or not Path(path).is_file():
        print("note: SA_EXE not found; functions in the protected section stay unsized")
        return None
    from exe_disasm import Image
    return Image(Path(path))


def protected_target(image, address: int) -> int | None:
    """Where `address` jumps when its first instruction is a `jmp` into the protected section."""
    try:
        code = image.read(address, 5)
    except ValueError:
        return None
    if len(code) < 5 or code[0] != 0xE9:
        return None
    target = (address + 5 + int.from_bytes(code[1:5], "little", signed=True)) & 0xFFFFFFFF
    return target if PROTECTED[0] <= target < PROTECTED[1] else None


# What an oracle script needs besides gta_sa.exe, read from its sa_add_oracle block in the CMake
# files: a content or data option (SA_*_DATA, _CONTENT, _DIR, _DAT), or a content/ folder next to
# the executable. Those oracles are not built on the quick path (tools/configure_oracles.ps1).
CONTENT_OPTION = re.compile(r"\bSA_\w+_(?:DATA|CONTENT|DIR|DAT)\b|/content\b")
NOT_CONTENT = {"SA_GTA_REVERSED_ROOT"}


def oracle_needs() -> dict[str, str]:
    """Oracle script name -> "exe" (gta_sa.exe alone) or "content" (also converted content or
    the game's data folders), from every sa_add_oracle call in CMakeLists.txt and cmake/*.cmake.

    The text that decides is the call itself and its enclosing if() blocks up to the call (the
    variables set there, such as a content path next to the executable). Script names made from
    a foreach variable are expanded over the loop's values."""
    needs: dict[str, str] = {}
    paths = [ROOT / "CMakeLists.txt", *sorted((ROOT / "cmake").glob("*.cmake"))]
    # tools/configure_oracles.ps1 also leaves an SA_<X>_EXE empty when a content option shares
    # its prefix (SA_WEAPON_EXE and SA_WEAPON_DATA) or is paired with it in `if(EXE AND OTHER)`.
    every = "\n".join(p.read_text(encoding="utf-8") for p in paths)
    content_options = {m for m in re.findall(r"set\((SA_\w+) \"\" CACHE", every)
                       if CONTENT_OPTION.fullmatch(m) and m not in NOT_CONTENT}
    paired = {exe for exe, other in re.findall(r"if\((SA_\w+_EXE) AND (SA_\w+)\)", every)
              if other in content_options}
    tied = paired | {o for o in re.findall(r"set\((SA_\w+_EXE) \"\" CACHE", every)
                     if any(c.startswith(o[:-3]) for c in content_options)}
    for path in paths:
        lines = path.read_text(encoding="utf-8").splitlines()
        blocks: list[int] = []                    # line index of each open if()
        loops: list[tuple[str, list[str]]] = []   # open foreach(var values...)
        i = 0
        while i < len(lines):
            stripped = lines[i].split("#", 1)[0].strip()
            lower = stripped.lower()
            if lower.startswith("if("):
                blocks.append(i)
            elif lower.startswith("endif(") and blocks:
                blocks.pop()
            elif lower.startswith(("elseif(", "else(")) and blocks:
                blocks[-1] = i
            elif lower.startswith("foreach("):
                words = stripped[8:].rstrip(")").split()
                loops.append((words[0], words[1:] if words[1:2] != ["IN"] else []))
            elif lower.startswith("endforeach(") and loops:
                loops.pop()
            elif lower.startswith("sa_add_oracle("):
                end = i
                depth = 0
                while True:
                    text = lines[end].split("#", 1)[0]
                    depth += text.count("(") - text.count(")")
                    if depth <= 0:
                        break
                    end += 1
                call = "\n".join(lines[i:end + 1])
                start = blocks[-1] if blocks else i
                context = "\n".join(l.split("#", 1)[0] for l in lines[start:end + 1])
                found = [m for m in CONTENT_OPTION.findall(context) if m not in NOT_CONTENT]
                found += [m for m in re.findall(r"\bSA_\w+_EXE\b", call) if m in tied]
                script = re.search(r"SCRIPT\s+tools/(\S+\.py)", call)
                if script:
                    names = [script.group(1)]
                    if "${" in names[0] and loops and loops[-1][1]:
                        # tools/prepare_${x_lower}_oracle.py over foreach(x A B): a, b
                        names = [re.sub(r"\$\{\w+\}", v.lower(), names[0]) for v in loops[-1][1]]
                    # "_DATA}" catches the options named through a loop variable (SA_${x}_DATA).
                    need = "content" if found or "_DATA}" in context else "exe"
                    for name in names:
                        # Any call of a script that needs only the exe makes it exe-only.
                        if needs.get(name) != "exe":
                            needs[name] = need
                i = end
            i += 1
    return needs


def oracle_index(registered: dict[str, str]) -> dict[str, Counter]:
    """gta-reversed file -> Counter of oracle scripts citing its functions. Only scripts registered
    with sa_add_oracle count; shared emulation modules (tools/*_oracle.py imported by them) are
    not oracles of their own."""
    import port_coverage
    names, ranges = port_coverage.load()
    starts = [s for s, _ in ranges]
    index: dict[str, Counter] = defaultdict(Counter)
    for script in sorted(HERE.glob("prepare_*.py")):
        if script.name not in registered:
            continue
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


def plan_parts(funcs: list[Func], existing: dict[str, list[int]]) -> list[Part]:
    """Parts to keep in the backlog. `existing` maps an issue's marker key to its addresses, in
    the order of its checklist."""
    by_address = {f.address: f for f in funcs}
    taken = set().union(*existing.values()) if existing else set()
    parts: dict[str, Part] = {}

    def part(key: str, members: list[Func]) -> Part:
        group, index = key.rsplit("#", 1)
        files = sorted({f.file for f in members})
        area, _ = classify(files[0])
        reasons = sorted({r for r in map(content_reason, files) if r})
        if any(classify(f)[1] == FULL for f in files):
            needs = HOST
        elif reasons:
            needs = CONTENT
        else:
            needs = EXE
        path = QUICK if needs == EXE else FULL
        return Part(key, group, make_title(group, members, int(index)), members, area, path, files,
                    needs, reasons)

    # Existing issues keep their functions (those gta-reversed still names).
    for key, addresses in existing.items():
        if not key.startswith(("file:", "bundle:")):
            continue
        members = [by_address[a] for a in addresses if a in by_address]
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


# ---------------------------------------------------------------------------------------------
# Consumers: which host code already calls the core system an issue ports (ADR 0212)


@dataclass
class Consumer:
    rank: int                    # HOST_CALLS, CORE_CALLS, TESTS_ONLY or NO_SYSTEM
    systems: list[str]           # core systems (public header stems) of the part
    host: list[str] = field(default_factory=list)      # Source/SaUnreal files that call them
    via: list[str] = field(default_factory=list)       # core systems the host reaches them through


HOST_CALLS, CORE_CALLS, TESTS_ONLY, NO_SYSTEM = range(4)
CORE_CITE = re.compile(r"^Source/SaGameCore/(?:Private|Public)/(?:.*/)?([A-Za-z0-9_]+)\.\w+(?::|$)")
HOST_CITE = re.compile(r"^Source/SaUnreal/(?:.*/)?([A-Za-z0-9_]+\.\w+)(?::|$)")


class Consumers:
    """tools/core_host_usage.py's report, looked up per backlog part."""

    def __init__(self, report: list[dict]):
        self.systems: dict[str, dict] = {}
        for s in report:
            host = sorted({f for row in s["symbols"] for f in row["host"]})
            via = sorted({c for row in s["symbols"] for c in row.get("core", [])})
            self.systems[s["system"]] = {"host": host, "via": via, "status": s["status"]}
        self.lower = {name.lower(): name for name in self.systems}
        self._parts: dict[str, Consumer] = {}
        # gta-reversed file -> the port's files that cite any of its functions (set by plan()),
        # so a part whose own functions are all unported still finds its system.
        self.cited_by_file: dict[str, Counter] = {}

    @classmethod
    def scan(cls) -> "Consumers":
        import core_host_usage
        return cls(core_host_usage.analyse())

    def system_of_file(self, file: str) -> str | None:
        """The core system named like a gta-reversed file: Foo.cpp, CFoo.cpp -> Foo or Foos."""
        stem = Path(file).stem
        candidates = [stem]
        if re.match(r"^C[A-Z]", stem):
            candidates.append(stem[1:])
        for name in candidates:
            for guess in (name, name + "s"):
                if guess.lower() in self.lower:
                    return self.lower[guess.lower()]
        return None

    def of(self, p: Part) -> Consumer:
        if p.key not in self._parts:
            self._parts[p.key] = self._of(p)
        return self._parts[p.key]

    def _of(self, p: Part) -> Consumer:
        from core_host_usage import system_of_source
        systems: set[str] = set()
        host: set[str] = set()
        cites = [c for f in p.funcs for c in f.cited_in]
        # The port files that cite the rest of the file most (a large class like CWeapon is cited
        # from many systems; its main ones are the few that cite it most).
        cites += [c for file in p.files for c, _ in self.cited_by_file.get(file, Counter()).most_common(2)]
        for cite in cites:
            if m := CORE_CITE.match(cite):
                if system := system_of_source(m.group(1), self.systems):
                    systems.add(system)
            elif m := HOST_CITE.match(cite):
                host.add(m.group(1))
        named = {s for file in p.files if (s := self.system_of_file(file))}
        systems |= named
        via: set[str] = set()
        for system in systems:
            host.update(self.systems[system]["host"])
            via.update(self.systems[system]["via"])
        ordered = sorted(systems, key=lambda s: (s not in named, s))   # the file's namesake first
        if host:
            return Consumer(HOST_CALLS, ordered, sorted(host))
        if via:
            return Consumer(CORE_CALLS, ordered, via=sorted(via - systems) or sorted(via))
        return Consumer(TESTS_ONLY if systems else NO_SYSTEM, ordered)


def consumer_line(c: Consumer) -> str:
    names = ", ".join(f"`{s}`" for s in c.systems[:3]) + (f" (+{len(c.systems) - 3})" if len(c.systems) > 3 else "")
    usage = f"`python tools/core_host_usage.py {c.systems[0]}`" if c.systems else ""
    if c.rank == HOST_CALLS:
        shown = ", ".join(f"`{f}`" for f in c.host[:4]) + (f" and {len(c.host) - 4} more" if len(c.host) > 4 else "")
        return (f"- **Consumer:** the host already calls {names or 'this system'} from {shown}"
                + (f" ({usage})" if usage else "") + ": a port here reaches the game through that code.")
    if c.rank == CORE_CALLS:
        return (f"- **Consumer:** the host reaches {names} through the core "
                f"({', '.join(f'`{s}`' for s in c.via)}; {usage}); no host file names it directly.")
    if c.rank == TESTS_ONLY:
        return (f"- **Consumer:** none yet: the core has {names}, but only tests call it ({usage}). "
                "Name the host code (`Source/SaUnreal`) that should call it (ONBOARDING, step 3.3).")
    return ("- **Consumer:** none yet: no core system ports this file. Name the host code "
            "(`Source/SaUnreal`) that should call it (ONBOARDING, step 3.3).")


def in_game_line(c: Consumer, systems: dict[str, dict]) -> str:
    """Whether the game reaches the ported code: the local list of wiring work is
    docs/wiring.ru.md (tools/core_host_usage.py --write); the issue only mirrors the state."""
    names = ", ".join(f"`{s}`" for s in c.systems[:3]) + (f" (+{len(c.systems) - 3})" if len(c.systems) > 3 else "")
    if c.rank == HOST_CALLS:
        shown = ", ".join(f"`{f}`" for f in c.host[:3]) + (f" and {len(c.host) - 3} more" if len(c.host) > 3 else "")
        if all(systems[s]["status"] == "wired" for s in c.systems):
            return f"- **In game:** the code is wired into the game (the host calls it from {shown})."
        return (f"- **In game:** partly wired: the host calls {names} from {shown}; some of its public "
                "functions only tests reach yet.")
    if c.rank == CORE_CALLS:
        return (f"- **In game:** wired through the core: the host reaches {names} through "
                f"{', '.join(f'`{s}`' for s in c.via[:3])}.")
    if c.rank == TESTS_ONLY:
        return (f"- **In game:** not wired yet: only tests call {names}. The maintainers track this "
                "wiring in `docs/wiring.ru.md`.")
    return "- **In game:** nothing of this file is ported yet."


def priority(p: Part, file_ratio: dict[str, float], consumers: Consumers | None = None) -> tuple:
    """Creation order under --limit: gameplay first; inside a tier, systems the host already
    calls, then core-only work, then started systems."""
    started = max(file_ratio.get(f, 0.0) for f in p.files)
    consumer = consumers.of(p).rank if consumers else NO_SYSTEM
    return (TIER_ORDER.index(p.tier), consumer, p.path != QUICK, -round(started, 2),
            "SML".index(p.size_label), p.key)


# ---------------------------------------------------------------------------------------------
# Bodies


PROTECTED_NOTE = "protected (see ONBOARDING: push ss/pop ss)"
NEW_ORACLE = ("a new pair `tools/prepare_<feature>_oracle.py` + `tests/<feature>_comparison.cpp` "
              "with its own `cmake/<Feature>.cmake` and a single `SA_<FEATURE>_EXE` option: "
              "`python tools/new_oracle.py <feature>` generates the three files, and you fill in "
              "the cases and the port call; `pickup_shot` shows functions that need a few game "
              "objects set up in emulated memory")


def path_line(p: Part) -> str:
    if p.needs == EXE:
        return ("only your `gta_sa.exe`: the core and an oracle that runs the executable alone; "
                "no Unreal, no converted content")
    if p.needs == CONTENT:
        return ("**needs converted content** for the oracle: " + "; ".join(p.content)
                + ". No Unreal: convert the game once with `tools\\setup_content.ps1 -Game <game> "
                "-SkipImport -SkipPackage` (about 15 minutes, 3 GB) and rerun "
                "`tools\\configure_oracles.ps1 -Content <its content folder>` (ONBOARDING, "
                "\"What the quick path cannot check\")")
    return ("needs the Unreal host or rendering (`Source/SaUnreal`), so Unreal Engine 5.8 and "
            "your converted, imported content (step 0)")


def body_for(p: Part, repo: str, oracles: dict[str, Counter], places: dict[str, Counter],
             needs: dict[str, str], consumers: Consumers | None = None) -> str:
    unported = p.unported
    unported_bytes = sum(f.size for f in unported)
    protected = [f for f in unported if f.protected is not None]
    lines = [f"<!-- sa-backlog:{p.key} -->",
             "Port these functions of `gta_sa.exe` 1.0 US into the portable core "
             "(`Source/SaGameCore`) and prove them with an oracle. The executable is the source of "
             "truth; gta-reversed is a name map only.",
             "",
             f"- **System:** {', '.join(f'`{f}`' for f in p.files)} (gta-reversed "
             + ("files)" if len(p.files) > 1 else "file)"),
             f"- **Area:** `area:{p.area}` · **Path:** `{p.path}`: {path_line(p)}",
             f"- **Priority:** `priority:{p.tier}`: {TIER_LINES[p.tier]}",
             f"- **Size:** `size:{p.size_label}` ({unported_bytes} bytes of x86 code unported"
             + (f"; {len(protected)} of the functions are in the copy-protected section and are "
                "sized by the body their `jmp` leads to" if protected else "") + ")",
             *([in_game_line(consumers.of(p), consumers.systems), consumer_line(consumers.of(p))]
               if consumers else []),
             "",
             "### Functions",
             ""]
    for f in p.funcs:
        mark = "x" if f.cited else " "
        where = f" — cited in `{f.cited_in[0]}`" if f.cited and f.cited_in else ""
        size = f" ({f.size} bytes)" if f.size else ""
        if f.protected is not None:
            size = (f" ({f.size} bytes; `jmp 0x{f.protected:X}`, {PROTECTED_NOTE})" if f.size
                    else f" (`jmp 0x{f.protected:X}`, {PROTECTED_NOTE})")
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

    def pair(script: str, count: int, need: str = "") -> str:
        feature = re.sub(r"^prepare_|_oracle\.py$", "", script)
        test = ROOT / "tests" / f"{feature}_comparison.cpp"
        return (f"`tools/{script}`" + (f" + `tests/{test.name}`" if test.exists() else "")
                + f" ({need}already runs {count} function{'s' if count != 1 else ''} of this "
                "system)")

    exe_only = [(s, c) for s, c in scripts.most_common() if needs.get(s) == EXE]
    with_content = [(s, c) for s, c in scripts.most_common() if needs.get(s) != EXE]
    if p.needs == EXE:
        if exe_only:
            lines.append("- Suggested oracle (needs only `gta_sa.exe`): extend "
                         + "; or ".join(pair(s, c) for s, c in exe_only[:2]) + ".")
        else:
            lines.append(f"- Suggested oracle (needs only `gta_sa.exe`): {NEW_ORACLE}.")
        if with_content:
            shown = with_content[:2]
            lines.append("- Not on the quick path: "
                         + " and ".join(f"`tools/{s}`" for s, _ in shown)
                         + (" also runs functions of this system but reads" if len(shown) == 1
                            else " also run functions of this system but read")
                         + " converted content, so a build with `gta_sa.exe` alone leaves "
                         + ("it" if len(shown) == 1 else "them") + " out. Set up the state "
                         "these functions read in emulated memory instead.")
    elif scripts:
        ranked = scripts.most_common(2)
        lines.append("- Suggested oracle: extend " + "; or ".join(
            pair(s, c, "reads converted content; " if needs.get(s) != EXE else
                 "needs only `gta_sa.exe`; ") for s, c in ranked) + ".")
    else:
        lines.append(f"- Suggested oracle: {NEW_ORACLE}"
                     + ("; it also reads the converted content named above" if p.needs == CONTENT
                        else "") + ".")
    if protected:
        lines.append(f"- {len(protected)} function{'s are' if len(protected) > 1 else ' is'} only "
                     "a `jmp` into the copy-protected section (0x156xxxx): read the body at the "
                     "jump target. The protection's helper there runs `push ss`/`pop ss`, which "
                     "Unicorn cannot execute; the oracle steps over that pair (ONBOARDING, step 4).")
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
        for attempt in range(10):
            out = subprocess.run(command, input=json.dumps(body) if body is not None else None,
                                 capture_output=True, text=True, encoding="utf-8")
            # A request refused by a rate limit did nothing, so it is safe to send again.
            if out.returncode and "rate limit" in out.stderr.lower() and attempt < 9:
                print(f"rate limited ({method} {path}); waiting {RATE_LIMIT_WAIT} s", flush=True)
                time.sleep(RATE_LIMIT_WAIT)
                continue
            # A dropped connection may have been applied or not; GET and PATCH (the same title,
            # body and labels) give the same result when sent again, POST would create twice.
            dropped = ("forcibly closed" in out.stderr or "connection reset" in out.stderr.lower()
                       or "timeout" in out.stderr.lower())
            if out.returncode and dropped and method in ("GET", "PATCH") and attempt < 9:
                print(f"connection dropped ({method} {path}); retrying in 10 s", flush=True)
                time.sleep(10)
                continue
            break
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

    def labels(self) -> dict[str, str]:
        """Label name -> description."""
        return {l["name"]: l.get("description") or ""
                for l in self.api(f"repos/{self.repo}/labels?per_page=100", paginate=True)}

    def describe_label(self, name: str, description: str):
        self.api(f"repos/{self.repo}/labels/{name.replace(' ', '%20')}", "PATCH",
                 {"description": description})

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
    QUICK: ("c2e0c6", "Only gta_sa.exe: core and an exe-only oracle; no Unreal, no converted content"),
    FULL: ("f9d0c4", "Needs converted content (the body says which) or the Unreal host"),
    "size:S": ("ededed", "Under 1.5 KB of x86 code to port"),
    "size:M": ("bfdadc", "1.5 to 6 KB of x86 code to port"),
    "size:L": ("7f8c8d", "Over 6 KB of x86 code to port"),
    f"priority:{GAMEPLAY}": ("b60205", "Gameplay the player meets: the most wanted work"),
    f"priority:{VISUAL}": ("d4c5f9", "What the game draws or shows: after the gameplay that uses it"),
    f"priority:{ENGINE}": ("cfd3d7", "Machinery Unreal provides: port only when gameplay or a save needs it"),
}


def wanted_labels(desired: list[str], current: list[str]) -> list[str]:
    """Current labels with the managed ones replaced by the desired ones."""
    kept = [l for l in current if not l.startswith(MANAGED_PREFIXES) and l not in MANAGED_NAMES]
    return sorted(set(kept) | set(desired))


# ---------------------------------------------------------------------------------------------
# Sync


@dataclass
class Action:
    kind: str          # create, update, close, keep, refresh, closed, orphan
    key: str
    title: str
    number: int | None = None
    body: str = ""
    labels: list[str] = field(default_factory=list)
    comment: str = ""
    part: Part | None = None
    consumer: int | None = None   # Consumer.rank of the part, when consumers were scanned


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
         bugs: dict[int, Bug] | None, needs: dict[str, str] | None = None,
         consumers: Consumers | None = None) -> list[Action]:
    needs = needs or {}
    # The checklist order of an issue's body is kept: sorting it would rewrite every issue whose
    # functions were grouped by file when it was created.
    existing = {k: list(dict.fromkeys(int(a, 16) for a in CHECK_LINE.findall(i.get("body") or "")))
                for k, i in issues.items()}
    file_totals: dict[str, list[int]] = defaultdict(lambda: [0, 0])
    for f in funcs:
        file_totals[f.file][0] += 1
        file_totals[f.file][1] += f.cited
    ratio = {file: done / total for file, (total, done) in file_totals.items()}
    places: dict[str, Counter] = defaultdict(Counter)
    for f in funcs:
        places[f.file].update(c.split(":")[0] for c in f.cited_in)

    if consumers:
        consumers.cited_by_file = places
    actions: list[Action] = []
    parts = plan_parts(funcs, existing)
    for p in sorted(parts, key=lambda p: priority(p, ratio, consumers)):
        body = body_for(p, repo, oracles, places, needs, consumers)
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
            # Closed for good; only its body follows (the In game line), labels and state stay.
            kind = "refresh" if issue.get("body") != body else "keep"
            actions.append(Action(kind, p.key, p.title, issue["number"], body))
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

    if consumers:
        for a in actions:
            if a.part:
                a.consumer = consumers.of(a.part).rank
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
          f"{kinds['refresh']} closed to refresh (body only), "
          f"{kinds['closed']} closed by people with functions still uncited (body refreshed)")
    parts = [a.part for a in actions if a.part and a.kind in ("create", "update", "keep")]
    if parts:
        funcs = sum(len(p.unported) for p in parts)
        print(f"open function issues: {len(parts)}, {funcs} unported functions in them")
        print("  size: " + ", ".join(f"{k} {v}" for k, v in sorted(Counter(p.size_label for p in parts).items())))
        print("  path: " + ", ".join(f"{k} {v}" for k, v in sorted(Counter(p.path for p in parts).items()))
              + " (needs: " + ", ".join(f"{k} {v}" for k, v in sorted(Counter(p.needs for p in parts).items())) + ")")
        protected = [f for p in parts for f in p.unported if f.protected is not None]
        print(f"  protected-section functions: {len(protected)}, {sum(f.size for f in protected)} bytes")
        tiers = Counter(p.tier for p in parts)
        print("  priority: " + ", ".join(f"{t} {tiers[t]}" for t in TIER_ORDER))
        consumers = Counter(a.consumer for a in actions if a.part and a.consumer is not None
                            and a.kind in ("create", "update", "keep"))
        if consumers:
            names = {HOST_CALLS: "host calls", CORE_CALLS: "through the core", TESTS_ONLY: "tests only",
                     NO_SYSTEM: "no core system"}
            print("  consumer: " + ", ".join(f"{names[k]} {consumers[k]}" for k in sorted(consumers)))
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
    for name in sorted(needed - set(have)):
        colour, description = LABELS.get(name, ("c5def5", "Area of the port" if name.startswith("area:") else ""))
        gh.create_label(name, colour, description)
        print(f"label {name}")
    # Descriptions of the backlog's own labels follow the table above; `bug` is GitHub's default
    # label, which people's issues use too, so its description is left as it is.
    for name, (_, description) in LABELS.items():
        if name != "bug" and name in have and have[name] != description:
            gh.describe_label(name, description)
            print(f"label {name}: {description}")
    created = 0
    for a in actions:
        if a.kind == "create":
            if limit is not None and created >= limit:
                continue
            number = gh.create(a.title, a.body, a.labels)
            created += 1
            print(f"created #{number} {a.title}", flush=True)
            time.sleep(CREATE_PAUSE)
        elif a.kind == "update":
            gh.update(a.number, title=a.title, body=a.body, labels=a.labels)
            print(f"updated #{a.number} {a.title}")
        elif a.kind in ("refresh", "closed") and a.body:
            # A closed issue stays closed with its labels: only the body (checklist, In game) moves.
            gh.update(a.number, body=a.body)
            print(f"refreshed #{a.number} {a.title}")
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
    parser.add_argument("--allow-russian-bugs", action="store_true",
                        help="needed with --bugs outside --dry-run")
    parser.add_argument("--show", metavar="KEY", help="print the planned body of one issue key")
    args = parser.parse_args(argv)
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    if args.offline:
        args.dry_run = True
    if args.bugs and not args.dry_run and not args.allow_russian_bugs:
        # 2026-12-02, the coordinator: the rows of docs/bugs.ru.md are in Russian, cite the owner's
        # screenshots and local paths, often have no repro steps, and the performance ones depend
        # on the owner's machine. Public bug issues are written by hand, in English, with repro
        # steps; --bugs stays for a dry run and for a private mirror.
        parser.error("--bugs is not for the public backlog: bug issues are written by hand in "
                     "English (docs/backlog.md). Use --dry-run, or add --allow-russian-bugs.")

    funcs = load_functions()
    needs = oracle_needs()
    oracles = oracle_index(needs)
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
    consumers = Consumers.scan()
    actions = plan(funcs, issues, args.repo, oracles, bugs, needs, consumers)
    report(actions, args.limit)
    if args.show:
        match = [a for a in actions if a.key == args.show]
        print(f"\n--- {args.show}: " + (match[0].title + "\n" + match[0].body if match else "not planned"))
    if not args.dry_run:
        apply(gh, actions, args.limit)
    return 0


if __name__ == "__main__":
    sys.exit(main())
