"""tools/ue_world_import.py for one of several import processes running at once.

Started by tools/import-full-world.ps1 -Workers n, not by hand. It runs ue_world_import.py
unchanged (runpy keeps its __file__, whose SHA-256 is part of every checkpoint key and so of
every /Game/WorldProbe folder name) with one difference: the coordinate fixture GLB
(references/coordinate-fixture.glb) is written only when it is missing. The importer rewrites
it at every start; with several processes starting at once one of them could hash the file while
another is rewriting it. The pre-pass (one process before the workers) writes it; its content is
fixed (tools/coordinate_fixture.py), so leaving it in place changes nothing else.
"""
from pathlib import Path
import runpy
import sys

TOOLS = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOLS))

import coordinate_fixture  # noqa: E402

_write_fixture = coordinate_fixture.write_fixture


def write_fixture_once(path):
    if not Path(path).is_file():
        _write_fixture(path)


coordinate_fixture.write_fixture = write_fixture_once
runpy.run_path(str(TOOLS / "ue_world_import.py"), run_name="__main__")
