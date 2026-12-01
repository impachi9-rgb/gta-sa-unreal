import math
from pathlib import Path
import struct


class ContentPaths:
    def __init__(self, root):
        self.root = Path(root).resolve(strict=True)
        self.directories = {}

    def resolve(self, logical):
        parts = logical.replace("\\", "/").split("/")
        if any(part in ("", ".", "..") for part in parts) or ":" in logical:
            raise ValueError(f"Invalid content path: {logical}")
        current = self.root
        for part in parts:
            if current not in self.directories:
                entries = {}
                for path in current.iterdir():
                    key = path.name.casefold()
                    if key in entries:
                        raise ValueError(f"Ambiguous case-insensitive content path: {current}")
                    entries[key] = path
                self.directories[current] = entries
            current = self.directories[current][part.casefold()]
        # The reference installation links native map descriptors to the user's original files.
        # Only reads use these paths; generated output goes to a separate staging directory.
        return current


def fields(line):
    return line.split("#", 1)[0].replace(",", " ").split()


def records(path, wanted):
    section = ""
    for number, line in enumerate(path.read_text(encoding="cp1252").splitlines(), 1):
        columns = fields(line)
        if len(columns) == 1:
            section = "" if columns[0].lower() == "end" else columns[0].lower()
        elif columns and section in wanted:
            yield section, columns, number


def definitions(paths, dat_files):
    models = {}
    inputs = []
    ipl_paths = []
    for dat in dat_files:
        path = paths.resolve(dat)
        inputs.append(path)
        for line in path.read_text(encoding="cp1252").splitlines():
            columns = fields(line)
            if len(columns) < 2:
                continue
            if columns[0].lower() == "ipl" and columns[1].lower().endswith(".ipl"):
                ipl_paths.append(columns[1])
            if columns[0].lower() != "ide":
                continue
            ide = paths.resolve(columns[1])
            inputs.append(ide)
            for kind, row, number in records(ide, {"objs", "tobj", "anim"}):
                identifier = int(row[0])
                if identifier in models:
                    raise ValueError(f"Duplicate model ID in registered IDEs: {identifier}")
                models[identifier] = {"id": identifier, "name": row[1], "kind": kind,
                                      "glb": f"objects/{ide.stem.lower()}/{row[1]}.glb",
                                      "ide": ide.relative_to(paths.root).as_posix(), "line": number}
    return models, ipl_paths, inputs


def read_ipl(path, logical):
    data = path.read_bytes()
    result = []
    if data[:4] == b"bnry":
        if len(data) < 76:
            raise ValueError(f"Truncated binary IPL header: {logical}")
        count = struct.unpack_from("<I", data, 4)[0]
        offset = struct.unpack_from("<I", data, 28)[0]
        if count and (offset < 76 or offset + count * 40 > len(data)):
            raise ValueError(f"Truncated binary IPL instances: {logical}")
        for index in range(count):
            row = struct.unpack_from("<7fiIi", data, offset + index*40)
            result.append({"model_id": row[7], "flags": row[8], "position": list(row[:3]),
                           "ipl_rotation": list(row[3:7]), "lod_index": row[9]})
    else:
        for _, row, line in records(path, {"inst"}):
            if len(row) != 11:
                raise ValueError(f"Unsupported text IPL instance: {logical}:{line}")
            values = [struct.unpack("<f", struct.pack("<f", float(value)))[0] for value in row[3:10]]
            result.append({"model_id": int(row[0]), "name": row[1], "flags": int(row[2]),
                           "position": values[:3], "ipl_rotation": values[3:], "lod_index": int(row[10])})
    for index, row in enumerate(result):
        if not all(math.isfinite(value) for value in row["position"] + row["ipl_rotation"]):
            raise ValueError(f"Non-finite IPL data: {logical}:{index}")
        row.update(source=logical, index=index, key=f"{logical}:{index}")
    return result


def placements(paths, main_ipls, streamed):
    tables = {}
    inputs = []
    main_by_stem = {}
    for logical in main_ipls + streamed:
        actual = paths.resolve(logical)
        canonical = actual.relative_to(paths.root).as_posix()
        if canonical in tables:
            continue
        inputs.append(actual)
        tables[canonical] = read_ipl(actual, canonical)
        if logical in main_ipls:
            stem = actual.stem.casefold()
            if stem in main_by_stem:
                raise ValueError(f"Ambiguous base IPL name: {stem}")
            main_by_stem[stem] = canonical
    lod_targets = set()
    for logical, rows in tables.items():
        stem = Path(logical).stem.casefold()
        base = main_by_stem.get(stem.split("_stream")[0], logical)
        for row in rows:
            lod = row["lod_index"]
            if lod < 0:
                row["lod_key"] = None
                continue
            if lod >= len(tables[base]):
                raise ValueError(f"Invalid LOD reference: {row['key']} -> {base}:{lod}")
            row["lod_key"] = tables[base][lod]["key"]
            lod_targets.add(row["lod_key"])
    return [row for rows in tables.values() for row in rows], lod_targets, inputs

