"""Runs several editor scripts (tools/ue_*.py) one after another in one editor process.

Started by tools/run_content_scripts.ps1 -OneEditor, not by hand. Each editor process used to
spend 50-100 s starting (most of it the asset registry scanning 130 000 packages of Content/)
for scripts that then ran a few seconds; one process for a run of scripts pays that once.

SA_RUN_SCRIPTS names a JSON file: {"scripts": [{"entry": "ue_x.py -Arg=1", "env": {...}}, ...],
"status": "<file>"}. For each entry, in order, the runner

- sets the entry's environment variables (and restores them afterwards);
- sets sys.argv to the script and its arguments, as -script="<script> <args>" does;
- runs the script as __main__ (runpy, a fresh namespace; __file__ is the script's path);
- logs "SaRunScripts: BEGIN <entry>" and "SaRunScripts: END <entry> ok|failed <seconds>", by
  which run_content_scripts.ps1 cuts the editor log into one log per script;
- logs every package the script left modified and unsaved;
- unloads every saved /Game package except levels and collects garbage, so the next script
  loads the assets from disk as a process of its own would, and memory does not pile up.

The first script that raises stops the run; the scripts after it are not run (they depend on the
earlier ones). The status file lists each entry with "ok", "failed" or "not run".

What one process changes against one process per script, and why the result is the same: the
next script finds the assets of the earlier ones unloaded and loads them from disk, as before;
the asset registry is not scanned again but is updated by every editor save
(UEditorEngine::Save -> IAssetRegistry::AssetsSaved), so it lists the same assets and tags. What
stays loaded: levels (the editor world) and packages a script modified without saving, which a
process of its own would have dropped; these are listed in the log ("left ... unsaved") so that
a script relying on that is found. tools/content_diff.py compares the result with the one of
separate processes (ADR 0148).
"""
import json
import os
from pathlib import Path
import runpy
import sys
import time
import traceback

import unreal

TOOLS = Path(__file__).resolve().parent


def dirty_packages():
    utils = getattr(unreal, "EditorLoadingAndSavingUtils", None)
    if utils is None:
        return []
    packages = list(utils.get_dirty_content_packages()) + list(utils.get_dirty_map_packages())
    return sorted(p.get_name() for p in packages)


def unload_saved_packages():
    """Unloads every loaded /Game package that is saved (not dirty) and holds no level, so the
    next script loads them from disk as its own process would, and the memory of one script is
    not carried into the next (editor assets stay loaded until their package is unloaded).
    Returns how many were unloaded."""
    utils = unreal.EditorLoadingAndSavingUtils
    dirty = {p.get_name() for p in list(utils.get_dirty_content_packages()) + list(utils.get_dirty_map_packages())}
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    packages = []
    for package in unreal.ObjectIterator(unreal.Package):
        name = package.get_name()
        if not name.startswith("/Game/") or name in dirty:
            continue
        assets = registry.get_assets_by_package_name(name)
        if any(str(a.asset_class_path.asset_name) in ("World", "Level") for a in assets):
            continue
        packages.append(package)
    if packages:
        utils.unload_packages(packages)
    unreal.SystemLibrary.collect_garbage()
    return len(packages)


def run(entry, environment):
    script_name, _, rest = entry.partition(" ")
    script = TOOLS / script_name
    saved_env = {name: os.environ.get(name) for name in environment}
    saved_argv = list(sys.argv)
    os.environ.update(environment)
    sys.argv = [str(script).replace("\\", "/")] + rest.split()
    try:
        runpy.run_path(str(script), run_name="__main__")
        return True
    except SystemExit as stop:
        if stop.code in (None, 0):
            return True
        unreal.log_error(f"SaRunScripts: {entry} exited with {stop.code}")
        return False
    except Exception:
        unreal.log_error(f"SaRunScripts: {entry} raised:\n{traceback.format_exc()}")
        return False
    finally:
        sys.argv = saved_argv
        for name, value in saved_env.items():
            if value is None:
                os.environ.pop(name, None)
            else:
                os.environ[name] = value


def main():
    config = json.loads(Path(os.environ["SA_RUN_SCRIPTS"]).read_text(encoding="utf-8"))
    status_path = Path(config["status"])
    results = [{"entry": item["entry"], "result": "not run"} for item in config["scripts"]]

    def write_status():
        status_path.write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8")

    write_status()
    for index, item in enumerate(config["scripts"]):
        entry = item["entry"]
        unreal.log(f"SaRunScripts: BEGIN {entry}")
        start = time.time()
        ok = run(entry, item.get("env", {}))
        unsaved = dirty_packages()
        if unsaved:
            unreal.log_warning(f"SaRunScripts: {entry} left {len(unsaved)} packages modified and unsaved: "
                               + ", ".join(unsaved[:20]))
        seconds = time.time() - start
        results[index].update(result="ok" if ok else "failed", seconds=round(seconds, 1), unsaved=unsaved)
        write_status()
        unreal.log(f"SaRunScripts: END {entry} {'ok' if ok else 'failed'} {seconds:.1f}")
        # Nothing to unload after the last script: the process ends. (After ue_world_hlod.py, alone
        # in its renderer editor and near the machine's memory, the unload itself ran out of memory.)
        if ok and index + 1 < len(config["scripts"]):
            unloaded = unload_saved_packages()
            results[index].update(unloaded=unloaded)
            write_status()
            unreal.log(f"SaRunScripts: {unloaded} packages unloaded after {entry}")
        if not ok:
            break


main()
