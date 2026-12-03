"""Reports which public functions and types of the portable core the Unreal host calls.

Outside contributors often port and prove a function of the executable in Source/SaGameCore and
never call it from Source/SaUnreal, so nothing changes in the game. This script lists, per core
system (one public header), the public functions and types and whether the host reaches them:

  host      the host names the symbol itself (Source/SaUnreal);
  core      the host does not, but core code of a system the host uses does (indirect reach);
  tests     only tests name it: proven, but no gameplay reaches it;
  unused    nothing outside its own system names it.

The scan is lexical (identifiers, no C++ parser): a member function counts as used by the host
only in a host file that also names its class or includes its header, which keeps common names
(Update, Init, Process) from matching other systems. A name used through a template or a macro
may be missed; a same-named symbol of another system in the same file may be counted. Treat a
"host" verdict as "named", not as "runs every frame". docs/notes/core-host-usage.ru.md explains
the columns and holds the last report.

Usage:
  python tools/core_host_usage.py                 summary per system, systems the host misses first
  python tools/core_host_usage.py --markdown      the same as the Markdown table of the note
  python tools/core_host_usage.py PedGroups       every public symbol of one system
  python tools/core_host_usage.py --unused        only systems the host does not reach at all
  python tools/core_host_usage.py --json          machine-readable, for other tools
"""
import argparse
import json
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parent.parent
CORE = ROOT / "Source" / "SaGameCore"
HOST = ROOT / "Source" / "SaUnreal"
TESTS = ROOT / "tests"

IDENT = re.compile(r"[A-Za-z_]\w*")
COMMENT = re.compile(r"//[^\n]*|/\*.*?\*/", re.S)
STRING = re.compile(r'"(?:\\.|[^"\\\n])*"')
INCLUDE = re.compile(r'#\s*include\s+"([A-Za-z0-9_]+)\.h"')
TYPE_DECL = re.compile(r"\b(?:class|struct|enum(?:\s+class)?)\s+(?:SA_CORE_API\s+)?([A-Z]\w*)\s*(?:final\s*)?[:{]")
USING_DECL = re.compile(r"\busing\s+([A-Z]\w*)\s*=")
# A declaration "ret Name(" at namespace or class scope; filtered against keywords below.
FUNC_DECL = re.compile(r"[\w\*&>]\s+[\*&]?([A-Z]\w*)\s*\(")
NAMESPACE = re.compile(r"\bnamespace\s+sa::(\w+)\s*\{|\bnamespace\s+(\w+)\s*\{")
GENERIC = {"Services", "Queries", "Request", "Records", "Settings", "Callbacks", "Context", "Instance",
           "Position", "Snapshot", "Identity"}
SKIP = {"SA_CORE_API", "if", "for", "while", "switch", "return", "sizeof", "decltype", "static_assert",
        "alignas", "alignof", "operator", "noexcept", "requires"}

# What each system would bring to the game once the host calls it (Russian, for the note).
# Only systems the host misses need an entry; others fall back to the header's first comment.
GAMEPLAY = {
    "AccidentManager": "Аварии: раненые пешеходы попадают в список, к ним едут медики (скорая) и лечат.",
    "Bridge": "Мост на PC: функции в exe пустые (Init/Update ничего не делают, огни не мигают) — видимого эффекта нет.",
    "BuildingLifecycle": "Служебные методы CBuilding (PreRender, пустой ProcessControl) — видимого эффекта сами не дают.",
    "ColourOctree": "COctTree — квантование цветов в палитру (в exe им пользуется сборка текстур одежды); отдельно эффекта нет.",
    "DummyLifecycle": "Конструкторы CDummy/CDummyObject (dummy из объекта и обратно) — основа смены dummy на объект у игрока.",
    "EntitySeekPositions": "Точки, к которым идёт пешеход за целью (позади/сбоку сущности) — следование, сопровождение.",
    "FurnitureSubgroups": "Мебель процедурных интерьеров (подгруппы furnitur.dat) — наполнение домов при входе (кражи).",
    "InputDeviceState": "CControllerState и состояния мыши/клавиатуры в форме exe — служебные, для точного ввода.",
    "PedGroups": "Группы пешеходов: лидер и до 7 последователей (банды Гроува, напарники миссий) — следование за лидером.",
    "PedList": "Списки пешеходов: члены группы не в машине, с оружием, слушающиеся игрока — команды группе.",
    "ScriptedTaskRecords": "Записи задач скриптов (кто выполняет какую задачу) — GET_SCRIPT_TASK_STATUS в миссиях.",
    "Scripted2dEffects": "2D-эффекты, заданные скриптом (точки притяжения пешеходов, места сидения) — миссии и магазины.",
    "ShelterAttractor": "Укрытия от дождя: под дождём пешеходы бегут под навесы и ждут, пока дождь кончится.",
    "VehicleAnimGroupData": "Анимационные группы машин (как садиться/выходить в разные типы машин) — посадка в машину.",
    "VehicleCheckTransmission": "Перевёрнутые машины: таймер перевёрнутой машины (горит/взрывается), простая коробка передач.",
    "IkLookAt": "Пешеходы поворачивают голову к игроку и к событиям (CTaskSimpleIKLookAt) — живость толпы.",
    "VehicleUpgrades": "Тюнинг: TransFender, Loco Low Co, Wheel Arch Angels — детали, колёса, нитро на машинах.",
    "RoadBlocks": "Полицейские заслоны на дорогах при розыске в машине (выбор места; сами машины строит хост).",
    "PoliceHelis": "Полицейский (и новостной) вертолёт при розыске: когда появляется, улетает, пропадает.",
    "HeliPhysics": "Управление вертолётом (FlyingControl, FLIGHTMODEL_HELI) в форме, общей с AI-вертолётами.",
    "PedSitDown": "Пешеход садится (на лавку, на ступеньку) — CTaskSimpleSitDown.",
    "PedStandUp": "Пешеход встаёт с места — CTaskSimpleStandUp.",
    "CoreGeometry": "Геометрия ядра (CVector/CMatrix-операции в форме exe) — служебная, видимого эффекта нет.",
    "MatrixLinkLists": "Пул матриц CMatrixLink (used1/used2/free) — служебный, видимого эффекта нет.",
    "BoneNodeManager": "Пул узлов костей IK (BoneNodeManager_c) — основа для IK взгляда/рук.",
    "PadSupport": "Опрос геймпада/руля в форме exe (CPad support) — точность управления с геймпада.",
    "TypedPools": "Пулы сущностей по типам (CPool) — служебные, видимого эффекта нет.",
    "ModelIndices": "Имена индексов моделей — служебные.",
    "PoolSlots": "Флаги слотов пула (свободен/поколение) — служебные.",
    "WaitPedOutCar": "Задача «ждать, пока пешеход выйдет из машины» — пешеход стоит у машины, пока водитель выходит.",
}


def strip(text):
    return STRING.sub('""', COMMENT.sub(" ", text))


def idents(text):
    return set(IDENT.findall(text))


def first_comment(text):
    for line in text.splitlines():
        line = line.strip()
        if line.startswith("//"):
            return line.lstrip("/ ").strip()
    return ""


def declarations(text):
    """(types, functions, sub-namespaces) declared in one public header."""
    body = strip(text)
    types = set(TYPE_DECL.findall(body)) | set(USING_DECL.findall(body))
    functions = {name for name in FUNC_DECL.findall(body) if name not in SKIP and name not in types}
    namespaces = {a or b for a, b in NAMESPACE.findall(body)} - {"sa"}
    return types, functions, namespaces


def system_of_source(stem, systems):
    """The system (header stem) a core source file belongs to: its own name or the longest prefix."""
    if stem in systems:
        return stem
    best = ""
    for name in systems:
        if stem.startswith(name) and len(name) > len(best):
            best = name
    return best or None


def collect():
    headers = {p.stem: p.read_text(encoding="utf-8", errors="replace")
               for p in sorted((CORE / "Public").glob("*.h"))}
    systems = {}
    for stem, text in headers.items():
        types, functions, namespaces = declarations(text)
        systems[stem] = {"types": types, "functions": functions, "namespaces": namespaces,
                         "comment": first_comment(text)}
    # A type names its system only when no other header declares the name and it is not a
    # generic word nested in many classes (Group, World, Services, Record).
    declared = {}
    for info in systems.values():
        for name in info["types"] | info["functions"]:
            declared[name] = declared.get(name, 0) + 1
    for info in systems.values():
        info["distinctive"] = {t for t in info["types"]
                               if declared[t] == 1 and len(t) >= 8 and t not in GENERIC}

    def read_tree(root, patterns):
        files = {}
        for pattern in patterns:
            for path in root.rglob(pattern):
                if "ThirdParty" in path.parts:
                    continue
                raw = path.read_text(encoding="utf-8", errors="replace")
                body = strip(raw)
                files[path] = (body, set(INCLUDE.findall(raw)), idents(body))
        # A file sees what the headers of its own tree that it includes see (SaBootstrapGameMode.h).
        own = {path.stem: entry[1] for path, entry in files.items() if path.suffix == ".h"}
        for path, (body, includes, ids) in list(files.items()):
            seen, todo = set(includes), list(includes)
            while todo:
                for nested in own.get(todo.pop(), ()):
                    if nested not in seen:
                        seen.add(nested)
                        todo.append(nested)
            files[path] = (body, seen, ids)
        return files

    host = read_tree(HOST, ["*.cpp", "*.h"])
    tests = read_tree(TESTS, ["*.cpp", "*.h"])
    core_private = read_tree(CORE / "Private", ["*.cpp", "*.h", "*.inc"])
    core_files = {}
    for path, (body, includes, ids) in core_private.items():
        core_files[path] = (body, includes, ids, system_of_source(path.stem, systems))
    for stem, text in headers.items():
        body = strip(text)
        core_files[CORE / "Public" / f"{stem}.h"] = (body, set(INCLUDE.findall(text)), idents(body), stem)
    return systems, host, tests, core_files


def named_in(files, system, info, symbol, is_member):
    """Files of a set that name a symbol of a system (members need the class or header too)."""
    hits = []
    owners = info["distinctive"]
    for path, entry in files.items():
        body, includes, ids = entry[0], entry[1], entry[2]
        if symbol not in ids:
            continue
        if info["namespaces"] and not is_member and symbol in info["functions"]:
            if not any(f"{ns}::{symbol}" in body for ns in info["namespaces"]) and system not in includes:
                continue
        if is_member and not (system in includes or ids & owners):
            continue
        if symbol in info["types"] and not (system in includes or symbol in owners):
            continue
        hits.append(path)
    return hits


def analyse():
    systems, host, tests, core_files = collect()
    host_systems = set()
    for path, (body, includes, ids) in host.items():
        host_systems |= includes & set(systems)

    # Members of a class are the functions declared in a header that also declares a type; a
    # free function is one with SA_CORE_API or in a sub-namespace. The lexical scan cannot tell
    # them apart reliably, so every function of a header with types is checked as a member.
    report = {}
    for system, info in systems.items():
        rows = []
        for kind, names in (("type", info["types"]), ("function", info["functions"])):
            for symbol in sorted(names):
                is_member = kind == "function" and bool(info["types"])
                host_hits = named_in(host, system, info, symbol, is_member)
                if host_hits:
                    host_systems.add(system)
                rows.append({"symbol": symbol, "kind": kind,
                             "host": sorted(p.name for p in host_hits),
                             "_member": is_member})
        report[system] = rows

    # Indirect reach: core code of a system the host uses names the symbol. Iterated to a fixed
    # point, since a system reached through the core uses others in turn.
    reached = set(host_systems)
    changed = True
    while changed:
        changed = False
        for system, rows in report.items():
            info = systems[system]
            for row in rows:
                if row["host"] or row.get("core"):
                    continue
                users = [path for path in named_in(core_files, system, info, row["symbol"], row["_member"])
                         if core_files[path][3] not in (system, None) and core_files[path][3] in reached]
                if users:
                    row["core"] = sorted({core_files[p][3] for p in users})
                    if system not in reached:
                        reached.add(system)
                        changed = True

    result = []
    for system, rows in report.items():
        for row in rows:
            row.pop("_member", None)
            if row["host"]:
                row["reach"] = "host"
            elif row.get("core"):
                row["reach"] = "core"
            elif named_in(tests, system, systems[system], row["symbol"], row["kind"] == "function"
                          and bool(systems[system]["types"])):
                row["reach"] = "tests"
            else:
                row["reach"] = "unused"
        counts = {k: sum(1 for r in rows if r["reach"] == k) for k in ("host", "core", "tests", "unused")}
        total = len(rows)
        reached_count = counts["host"] + counts["core"]
        if total == 0:
            status = "empty"
        elif reached_count == 0:
            status = "not wired"
        elif reached_count < total:
            status = "partly"
        else:
            status = "wired"
        result.append({"system": system, "status": status, "total": total, **counts,
                       "host_includes": system in host_systems,
                       "gameplay": GAMEPLAY.get(system, systems[system]["comment"]),
                       "symbols": rows})
    order = {"not wired": 0, "partly": 1, "wired": 2, "empty": 3}
    result.sort(key=lambda s: (order[s["status"]], -(s["tests"] + s["unused"]), s["system"]))
    return result


def markdown(result, only_unused=False):
    lines = ["| Система | Состояние | Хост | Через ядро | Только тесты | Никто | Что даст в игре |",
             "|---|---|---|---|---|---|---|"]
    names = {"not wired": "не подключена", "partly": "частично", "wired": "подключена", "empty": "—"}
    for s in result:
        if only_unused and s["status"] != "not wired":
            continue
        if s["status"] == "empty":
            continue
        gameplay = s["gameplay"].replace("|", "\\|") if s["status"] != "wired" else ""
        lines.append(f"| `{s['system']}` | {names[s['status']]} | {s['host']} | {s['core']} | "
                     f"{s['tests']} | {s['unused']} | {gameplay} |")
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("system", nargs="?", help="one system (public header stem) in detail")
    parser.add_argument("--markdown", action="store_true", help="the note's Markdown table")
    parser.add_argument("--unused", action="store_true", help="only systems the host does not reach")
    parser.add_argument("--json", action="store_true", help="machine-readable output")
    args = parser.parse_args()
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    result = analyse()
    if args.json:
        json.dump(result, sys.stdout, ensure_ascii=False, indent=1)
        return
    if args.system:
        match = [s for s in result if s["system"].lower() == args.system.lower()]
        if not match:
            sys.exit(f"no public header {args.system}.h in Source/SaGameCore/Public")
        s = match[0]
        print(f"{s['system']}: {s['status']} ({s['host']} host, {s['core']} core, "
              f"{s['tests']} tests only, {s['unused']} unused of {s['total']})")
        print(f"  {s['gameplay']}")
        for row in s["symbols"]:
            where = ", ".join(row["host"]) or ", ".join(row.get("core", []))
            print(f"  {row['reach']:6} {row['kind']:8} {row['symbol']}  {where}")
        return
    if args.markdown:
        print(markdown(result, args.unused))
        return
    totals = {k: sum(s[k] for s in result) for k in ("host", "core", "tests", "unused", "total")}
    statuses = {}
    for s in result:
        statuses[s["status"]] = statuses.get(s["status"], 0) + 1
    print(f"{len(result)} systems: " + ", ".join(f"{v} {k}" for k, v in statuses.items()))
    print(f"{totals['total']} public symbols: {totals['host']} named by the host, {totals['core']} reached "
          f"through the core, {totals['tests']} only in tests, {totals['unused']} nowhere else")
    for s in result:
        if args.unused and s["status"] != "not wired":
            continue
        if s["status"] in ("wired", "empty") and not args.unused:
            continue
        print(f"{s['status']:10} {s['system']:28} host {s['host']:3} core {s['core']:3} "
              f"tests {s['tests']:3} unused {s['unused']:3}  {s['gameplay'][:90]}")


if __name__ == "__main__":
    main()
