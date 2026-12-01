"""List the world models a development region needs and write its cook profile.

A development package for one area of the map (docs/notes/dev-region.ru.md) cooks only the
models that can be drawn there. This tool reads the converted content the game reads (the
same level files, IDE and IPL files and maps/streaming.json as SaWorldStreamer), and selects
every model with an instance that can be drawn from a point inside the region's rectangle:

    2D distance from the rectangle to the instance <= draw distance * --lod-mult

The executable draws an instance while the camera is within its model's draw distance times
CCamera::m_fLODDistMultiplier (SaGameCore WorldRenderer: lodDistMultiplier * drawDistance), so
the margin of each model is its own draw distance. --lod-mult defaults to 1.8, the largest menu
draw distance at the normal 70 degree field of view; a zoomed sniper or camera view (a smaller
field of view) draws farther and can show models outside the list. The 2D distance never
exceeds the 3D one, so height adds nothing outside. The LOD of each selected instance (its IPL
LOD index) is selected as well, even where its own distance would not select it, and so is
every world object the start-up and intro scripts request (below).

For each model the manifest lists its texture dictionary (IDE), the collision file that holds
its collision model (read at run time from the content, not cooked), its mesh in
Content/World/WorldRegistry.txt and the folder of the imported model (mesh, materials and
textures of that model only, tools/ue_world_import.py).

It also lists, for information, the ped and vehicle models the area's population can create and
the models the start of the game requests: the info zones that overlap the rectangle, their
population type and gang strengths from a static scan of main.scm (the start-up scripts MAIN,
INITIAL and INITIL2; SET_ZONE_POPULATION_TYPE 0767, SET_ZONE_GANG_STRENGTH 076C), the groups that
data/popcycle.dat gives a weight for that type at any hour, their LA rows of data/pedgrp.dat and
data/cargrp.dat, the LA police models, and the REQUEST_MODEL (0247) and LOAD_SPECIAL_CHARACTER
(023C) operands of MAIN, INITIAL, INITIL2, INTRO, INTRO1 and INTRO2. The scan reads operands
where the opcode bytes are followed by typed constants; it does not run the scripts. Peds are
cooked as the whole /Game/Peds folder and vehicles are read from the content at run time, so
these lists do not change the cook.

Outputs (all derived from the user's content, so none of them is in Git):
    Content/World/Regions/<region>.txt    model id and name per line, read by -SaWorldRegion
    Content/World/Regions/<region>.json   the full manifest
    Config/Custom/<Region>/DefaultGame.ini  the cook profile: removes /Game/WorldProbe from
        DirectoriesToAlwaysCook and adds the folder of each selected model, and cooks loose files
        without the Zen store (bUseZenStore=False); the cooker reads it with
        -CustomConfig=<Region> (tools/package.ps1 -Region)
"""
import argparse
import json
import math
from pathlib import Path
import re
import struct

from world_ipl import ContentPaths, fields, placements, records
from sa_paths import lookup as sa_lookup  # noqa: E402

# x min, y min, x max, y max in GTA metres.
REGIONS = {"grove": (2200.0, -1850.0, 2700.0, -1450.0)}
LEVEL_FILES = ["maps/default.dat", "maps/gta.dat"]
START_SCRIPTS = ["MAIN", "INITIAL", "INITIL2"]
INTRO_SCRIPTS = START_SCRIPTS + ["INTRO", "INTRO1", "INTRO2"]
# PopulationGroupsCars.cpp, GetDefaultCopCarModel: LA cop and car of currentLevel 0, the cop bike.
LA_POLICE_PEDS = [280, 284]
LA_POLICE_CARS = [596, 523]
POPCYCLE_ZONE_TYPES = 20
POPCYCLE_GROUPS = 18
# PopulationGroups.cpp, executable table 0x8D2540: abstract ped group -> LA row (world zone 0).
PED_GROUP_LA_ROW = [0, 3, 6, 9, 10, 11, 14, 17, 20, 23, 26, 29, 30, 33, 36, 39, 40, 41,
                    42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56]


def ide_models(paths):
    """Model id -> name, kind, texture dictionary, draw distance, IDE path."""
    models = {}
    for dat in LEVEL_FILES:
        for line in paths.resolve(dat).read_text(encoding="cp1252").splitlines():
            columns = fields(line)
            if len(columns) < 2 or columns[0].lower() != "ide":
                continue
            ide = paths.resolve(columns[1])
            logical = ide.relative_to(paths.root).as_posix()
            for kind, row, _ in records(ide, {"objs", "tobj", "anim", "peds", "cars", "weap", "hier"}):
                entry = {"id": int(row[0]), "name": row[1], "kind": kind, "ide": logical,
                         "txd": row[2].lower() if len(row) > 2 else None, "draw_distance": None}
                if kind in ("objs", "tobj"):
                    values = row[3:-3] if kind == "tobj" else row[3:-1]
                    # id name txd dd flags, or id name txd count dd1..ddN flags
                    if len(values) > 1:
                        values = values[1:]
                    entry["draw_distance"] = max(float(value) for value in values)
                elif kind == "anim":
                    entry["draw_distance"] = float(row[4])
                models[entry["id"]] = entry
    return models


def ipl_files(paths):
    main = []
    for dat in LEVEL_FILES:
        for line in paths.resolve(dat).read_text(encoding="cp1252").splitlines():
            columns = fields(line)
            if len(columns) >= 2 and columns[0].lower() == "ipl":
                main.append(columns[1])
    streaming = json.loads(paths.resolve("maps/streaming.json").read_text(encoding="utf-8"))
    streamed = [item for item in streaming["resources"] if item.lower().endswith(".ipl")]
    return main, streamed


def rect_distance(rect, x, y):
    dx = max(rect[0] - x, 0.0, x - rect[2])
    dy = max(rect[1] - y, 0.0, y - rect[3])
    return math.hypot(dx, dy)


def collision_index(paths):
    """Upper case model name -> first collision file holding it (CColStore order: sorted files)."""
    result = {}
    folder = paths.resolve("collision")
    for path in sorted(folder.glob("*.col"), key=lambda item: item.name):
        data = path.read_bytes()
        offset = 0
        while offset + 32 <= len(data) and data[offset:offset + 3] == b"COL":
            size = struct.unpack_from("<I", data, offset + 4)[0]
            name = data[offset + 8:offset + 30].split(b"\0")[0].decode("latin-1").upper()
            result.setdefault(name, f"collision/{path.name}")
            offset += 8 + size
    return result


def registry(project):
    meshes = {}
    for line in (project / "Content/World/WorldRegistry.txt").read_text(encoding="utf-8").splitlines():
        parts = line.split("\t")
        if len(parts) == 3:
            meshes[int(parts[0])] = parts[1]
    return meshes


def model_folder(mesh):
    """/Game/WorldProbe/M615_x/veg_tree3/StaticMeshes/veg_tree3.veg_tree3 -> /Game/WorldProbe/M615_x"""
    parts = mesh.split("/")
    return "/".join(parts[:4])


# --- main.scm static scan ---

def scm_segments(data):
    """Script name -> (start, end) byte range of MAIN and each mission."""
    objects_at = struct.unpack_from("<i", data, 3)[0]
    missions_at = struct.unpack_from("<i", data, objects_at + 3)[0]
    count = struct.unpack_from("<I", data, objects_at + 8)[0]
    objects = [data[objects_at + 12 + 24 * i:objects_at + 36 + 24 * i].split(b"\0")[0].decode("latin-1")
               for i in range(count)]
    main_size, _, missions, _, _ = struct.unpack_from("<IIHHI", data, missions_at + 8)
    offsets = list(struct.unpack_from(f"<{missions}i", data, missions_at + 24))
    ends = sorted(offsets[1:] + [len(data)])
    segments = {"MAIN": (0, main_size)}
    for start in offsets:
        end = min([value for value in ends if value > start] + [len(data)])
        found = data.find(b"\xa4\x03\x09", start, start + 64)
        if found >= 0:
            segments.setdefault(data[found + 3:found + 11].split(b"\0")[0].decode("latin-1").upper(), (start, end))
    return segments, objects


def scm_constant(data, offset):
    """Typed numeric constant at offset -> (value, size) or None."""
    kind = data[offset]
    if kind == 0x01:
        return struct.unpack_from("<i", data, offset + 1)[0], 5
    if kind == 0x04:
        return struct.unpack_from("<b", data, offset + 1)[0], 2
    if kind == 0x05:
        return struct.unpack_from("<h", data, offset + 1)[0], 3
    return None


# Operand layout per opcode: s = short string (type 09), i = integer constant.
SCM_OPERANDS = {0x0767: "si", 0x076C: "sii", 0x0247: "i", 0x023C: "is"}


def scm_scan(data, ranges, opcode):
    """Operands of each occurrence of opcode in ranges whose operands are all constants."""
    pattern = re.compile(re.escape(struct.pack("<H", opcode)))
    for start, end in ranges:
        for match in pattern.finditer(data, start, end):
            offset = match.end()
            operands = []
            for kind in SCM_OPERANDS[opcode]:
                if offset + 9 > len(data):
                    break
                if kind == "s":
                    if data[offset] != 0x09:
                        break
                    operands.append(data[offset + 1:offset + 9].split(b"\0")[0].decode("latin-1").upper())
                    offset += 9
                else:
                    constant = scm_constant(data, offset)
                    if constant is None:
                        break
                    operands.append(constant[0])
                    offset += constant[1]
            if len(operands) == len(SCM_OPERANDS[opcode]):
                yield operands


def population(paths, rect, models):
    by_name = {model["name"].casefold(): model["id"] for model in models.values()}
    zones = []
    for line in paths.resolve("data/info.zon").read_text(encoding="cp1252").splitlines():
        columns = fields(line)
        if len(columns) != 10:
            continue
        x1, y1, x2, y2 = float(columns[2]), float(columns[3]), float(columns[5]), float(columns[6])
        if x1 <= rect[2] and x2 >= rect[0] and y1 <= rect[3] and y2 >= rect[1]:
            zones.append(columns[0].upper())
    data = paths.resolve("data/script/main.scm").read_bytes()
    segments, objects = scm_segments(data)
    start = [segments[name] for name in START_SCRIPTS if name in segments]
    zone_types = {zone: set() for zone in zones}
    gangs = {zone: set() for zone in zones}
    for zone, value in scm_scan(data, start, 0x0767):
        if zone in zone_types and 0 <= value < POPCYCLE_ZONE_TYPES:
            zone_types[zone].add(value)
    for zone, gang, strength in scm_scan(data, start, 0x076C):
        if zone in gangs and 0 <= gang < 10 and strength > 0:
            gangs[zone].add(gang)

    rows = []
    for line in paths.resolve("data/popcycle.dat").read_text(encoding="cp1252").splitlines():
        tokens = line.replace(",", " ").split()
        if tokens and not tokens[0].startswith("/"):
            rows.append([int(value) for value in tokens[6:6 + POPCYCLE_GROUPS]])
    groups = set()
    for zone_type in set().union(*zone_types.values()) if zone_types else set():
        for row in rows[zone_type * 24:zone_type * 24 + 24]:
            groups.update(index for index, weight in enumerate(row) if weight > 0)

    def group_rows(name):
        result = []
        for line in paths.resolve(name).read_text(encoding="cp1252").splitlines():
            # PopulationText Tokens: separators space, tab, comma; '#' ends the row.
            tokens = line.split("#", 1)[0].replace(",", " ").split()
            if tokens:
                result.append(tokens)
        return result

    ped_rows, car_rows = group_rows("data/pedgrp.dat"), group_rows("data/cargrp.dat")
    ped_names, car_names = set(), set()
    gang_set = set().union(*gangs.values()) if gangs else set()
    for group in groups:
        ped_names.update(ped_rows[PED_GROUP_LA_ROW[group]])
        car_names.update(car_rows[group])
    for gang in gang_set:
        ped_names.update(ped_rows[PED_GROUP_LA_ROW[18 + gang]])
        car_names.update(car_rows[18 + gang])
    ped_ids = sorted({by_name[name.casefold()] for name in ped_names if name.casefold() in by_name} |
                     set(LA_POLICE_PEDS))
    car_ids = sorted({by_name[name.casefold()] for name in car_names if name.casefold() in by_name} |
                     set(LA_POLICE_CARS))

    intro = [segments[name] for name in INTRO_SCRIPTS if name in segments]
    requested = set()
    for (model,) in scm_scan(data, intro, 0x0247):
        if model >= 0:
            requested.add(model)
        elif -model < len(objects) and objects[-model].casefold() in by_name:
            requested.add(by_name[objects[-model].casefold()])
    special = sorted({name for _, name in scm_scan(data, intro, 0x023C) if name})

    def described(ids):
        return [{"id": i, "name": models[i]["name"], "kind": models[i]["kind"]} for i in sorted(ids) if i in models]

    return {
        "zones": [{"name": zone, "population_types": sorted(zone_types[zone]), "gangs": sorted(gangs[zone])}
                  for zone in zones],
        "popcycle_groups": sorted(groups),
        "population_peds": described(ped_ids),
        "population_vehicles": described(car_ids),
        "script_requested_models": described(requested),
        "script_special_characters": special,
        "scripts_scanned": [name for name in INTRO_SCRIPTS if name in segments],
    }


def build(args):
    project = args.project.resolve()
    paths = ContentPaths(args.content)
    rect = tuple(args.rect) if args.rect else REGIONS[args.region]
    models = ide_models(paths)
    main_ipls, streamed = ipl_files(paths)
    instances, _, _ = placements(paths, main_ipls, streamed)
    by_key = {row["key"]: row for row in instances}

    selected = {}
    for row in instances:
        model = models.get(row["model_id"])
        if not model or model["draw_distance"] is None:
            continue
        x, y = row["position"][0], row["position"][1]
        if rect_distance(rect, x, y) <= model["draw_distance"] * args.lod_mult:
            selected.setdefault(row["model_id"], set()).add("instance")
            lod = by_key.get(row["lod_key"]) if row["lod_key"] else None
            if lod:
                selected.setdefault(lod["model_id"], set()).add("lod")

    # World objects the start-up and intro scripts request are created by model id: cooked too.
    people = population(paths, rect, models)
    for model in people["script_requested_models"]:
        if model["kind"] in ("objs", "tobj", "anim"):
            selected.setdefault(model["id"], set()).add("script")

    meshes = registry(project)
    collision = collision_index(paths)
    entries = []
    for identifier in sorted(selected):
        model = models[identifier]
        mesh = meshes.get(identifier)
        entries.append({"id": identifier, "name": model["name"], "kind": model["kind"], "ide": model["ide"],
                        "draw_distance": model["draw_distance"], "reasons": sorted(selected[identifier]),
                        "txd": model["txd"], "collision": collision.get(model["name"].upper()),
                        "mesh": mesh, "folder": model_folder(mesh) if mesh else None})
    folders = sorted({entry["folder"] for entry in entries if entry["folder"]})
    manifest = {
        "region": args.region, "rect": rect, "lod_mult": args.lod_mult, "content": str(paths.root),
        "instances_total": len(instances), "models_total_registered": len(meshes),
        "models": entries, "asset_folders": folders,
        "texture_dictionaries": sorted({entry["txd"] for entry in entries if entry["txd"]}),
        "collision_files": sorted({entry["collision"] for entry in entries if entry["collision"]}),
        "population": people,
    }

    out = project / "Content/World/Regions"
    out.mkdir(parents=True, exist_ok=True)
    (out / f"{args.region}.json").write_text(json.dumps(manifest, indent=1), encoding="utf-8", newline="\n")
    (out / f"{args.region}.txt").write_text(
        "".join(f"{entry['id']}\t{entry['name']}\n" for entry in entries if entry["mesh"]),
        encoding="utf-8", newline="\n")
    profile = project / "Config/Custom" / args.region.capitalize()
    profile.mkdir(parents=True, exist_ok=True)
    lines = [f"; Generated by tools/region_manifest.py --region {args.region}; not in Git.",
             "[/Script/UnrealEd.ProjectPackagingSettings]",
             # The whole-map cook keeps its packages in the Zen oplog <project>/Windows, which
             # every cook of the project deletes and recreates; a loose cook into the region's
             # own folder leaves it alone (staging uses Zen only when ue.projectstore exists).
             "bUseZenStore=False",
             '-DirectoriesToAlwaysCook=(Path="/Game/WorldProbe")']
    lines += [f'+DirectoriesToAlwaysCook=(Path="{folder}")' for folder in folders]
    (profile / "DefaultGame.ini").write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")

    with_mesh = sum(1 for entry in entries if entry["mesh"])
    pop = manifest["population"]
    print(f"Region {args.region} {rect}, lod mult {args.lod_mult}: {len(entries)} models "
          f"({with_mesh} with meshes, {sum('lod' in e['reasons'] for e in entries)} as LODs, "
          f"{sum('script' in e['reasons'] for e in entries)} for scripts) "
          f"of {len(meshes)} registered; {len(manifest['texture_dictionaries'])} TXDs, "
          f"{len(manifest['collision_files'])} collision files; zones {[z['name'] for z in pop['zones']]}; "
          f"{len(pop['population_peds'])} population peds, {len(pop['population_vehicles'])} vehicles, "
          f"{len(pop['script_requested_models'])} script models")
    print(f"Wrote {out / (args.region + '.txt')}, {out / (args.region + '.json')}, {profile / 'DefaultGame.ini'}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--project", type=Path, default=Path("."), help="checkout whose Content/World is read and written")
    parser.add_argument("--content", type=Path, default=sa_lookup("SA_CONTENT_ROOT"))
    parser.add_argument("--region", default="grove")
    parser.add_argument("--rect", type=float, nargs=4, metavar=("XMIN", "YMIN", "XMAX", "YMAX"))
    parser.add_argument("--lod-mult", type=float, default=1.8)
    build(parser.parse_args())
