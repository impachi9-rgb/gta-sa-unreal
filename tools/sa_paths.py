"""Machine-specific paths for the tools, kept out of the repository.

A tool asks for a path by name; the answer comes from, in order:
  1. the environment variable of that name;
  2. ~/.sa-unreal/paths.json (a JSON object of the same names; tools/sa_paths.example.json);
  3. a default derived from another name (SA_EXE from SA_GAME_DIR, and so on);
otherwise the tool stops and says which name to set.

Names (docs/bootstrap.md, "Local paths"):
  SA_GAME_DIR         the converted 1.0 US installation: gta_sa.exe and content/ (read only)
  SA_CONTENT_ROOT     the converted content (default SA_GAME_DIR/content)
  SA_EXE              gta_sa.exe 1.0 US (default SA_GAME_DIR/gta_sa.exe)
  SA_CONVERTER        ResourceConverter.exe (default SA_GAME_DIR/ResourceConverter.exe)
  SA_ORIGINAL_DIR     the clean original installation used for frames of the original
  SA_REFERENCE_DIR    the modded reference installation (modloader HD assets)
  SA_TOOLS_DIR        Ghidra, JDK, the exe-mcp venv and the name index
  SA_REFS_DIR         local checkouts of the reference repositories (docs/references.ru.md)
  SA_GTA_REVERSED     gta-reversed checkout, a name map only (default SA_REFS_DIR/gta-reversed)
  SA_GTA_REVERSED_ROOT  the pinned gta-reversed checkout (default SA_REFS_DIR/gta-reversed-pinned)
  SA_ASPECT_FIXES_DIR the aspect-ratio fixes release used by tools/hd_overrides.py
  SA_MAIN_CHECKOUT    the main checkout (default: found through git from this file)

Usage: from sa_paths import sa_path; sa_path("SA_CONTENT_ROOT")
       python tools/sa_paths.py SA_CONTENT_ROOT     prints one path
       python tools/sa_paths.py                     prints every name that resolves
"""
from __future__ import annotations

import json
import os
from pathlib import Path
import subprocess
import sys

CONFIG = Path.home() / ".sa-unreal" / "paths.json"

DERIVED = {
    "SA_CONTENT_ROOT": ("SA_GAME_DIR", "content"),
    "SA_EXE": ("SA_GAME_DIR", "gta_sa.exe"),
    "SA_CONVERTER": ("SA_GAME_DIR", "ResourceConverter.exe"),
    "SA_GTA_REVERSED": ("SA_REFS_DIR", "gta-reversed"),
    "SA_GTA_REVERSED_ROOT": ("SA_REFS_DIR", "gta-reversed-pinned"),
}

NAMES = ("SA_GAME_DIR", "SA_CONTENT_ROOT", "SA_EXE", "SA_CONVERTER", "SA_ORIGINAL_DIR",
         "SA_REFERENCE_DIR", "SA_TOOLS_DIR", "SA_REFS_DIR", "SA_GTA_REVERSED",
         "SA_GTA_REVERSED_ROOT", "SA_ASPECT_FIXES_DIR", "SA_MAIN_CHECKOUT")

_config = None


def _read_config() -> dict:
    global _config
    if _config is None:
        try:
            _config = json.loads(CONFIG.read_text(encoding="utf-8"))
        except FileNotFoundError:
            _config = {}
    return _config


def _main_checkout() -> str | None:
    try:
        common = subprocess.run(
            ["git", "-C", str(Path(__file__).resolve().parent), "rev-parse", "--path-format=absolute",
             "--git-common-dir"], capture_output=True, text=True, check=True).stdout.strip()
    except (OSError, subprocess.CalledProcessError):
        return None
    return str(Path(common).parent)


def lookup(name: str) -> str | None:
    """The path for `name`, or None when nothing names it."""
    value = os.environ.get(name) or _read_config().get(name)
    if value:
        return value
    if name in DERIVED:
        base, leaf = DERIVED[name]
        root = lookup(base)
        return str(Path(root) / leaf) if root else None
    if name == "SA_MAIN_CHECKOUT":
        return _main_checkout()
    return None


def sa_path(name: str) -> Path:
    """The path for `name`; exits with a hint when it is not configured."""
    value = lookup(name)
    if not value:
        sys.exit(f"{name} is not set: set the environment variable or add it to {CONFIG} "
                 "(tools/sa_paths.example.json, docs/bootstrap.md)")
    return Path(value)


def sa_path_or(name: str, fallback: Path | None = None) -> Path | None:
    """The path for `name`, or `fallback` when it is not configured (for optional inputs)."""
    value = lookup(name)
    return Path(value) if value else fallback


if __name__ == "__main__":
    if len(sys.argv) > 1:
        print(sa_path(sys.argv[1]))
    else:
        for n in NAMES:
            print(f"{n}={lookup(n) or ''}")
