"""Builds a PDB that holds the structure layouts of gta_sa.exe 1.0 US as plugin-sdk declares them.

plugin-sdk's headers are C++ and only a C++ compiler lays them out the way the game's compiler
did, so the layouts are taken from the 32-bit MSVC compiler itself: one translation unit includes
every game header, names each validated class in an exported variable, and is linked with debug
information. `tools/exe_mcp.py --types` then loads the data types of that PDB into the Ghidra
project, where the decompiler shows `pad->NewState.ButtonCircle` instead of `*(param_1 + 0x22)`.

Like the names, the layouts are a reading aid: plugin-sdk can be wrong, the executable cannot.

Usage: python tools/exe_types.py <plugin-sdk> [output directory]
Needs the Visual Studio C++ build tools with the x86 target.
"""
import os
from pathlib import Path
import re
import subprocess
import sys
from sa_paths import sa_path  # noqa: E402

DEFAULT_OUTPUT = sa_path("SA_TOOLS_DIR") / "exe-types"
VALIDATED = re.compile(r"VALIDATE_SIZE\(\s*([A-Za-z_]\w*)\s*,")
FAILED_UNIT = re.compile(r"layouts\.cpp\((\d+)(?:,\d+)?\)\s*:\s*(?:fatal )?error")
LAYOUT = re.compile(r" layout_(\w+) = ")
FAILED_IN = re.compile(r"^(.*?\.h)\(\d+(?:,\d+)?\)\s*:\s*(?:fatal )?error", re.MULTILINE)


def vcvars() -> Path:
    where = Path(os.environ["ProgramFiles(x86)"]) / "Microsoft Visual Studio" / "Installer" / "vswhere.exe"
    root = subprocess.check_output(
        [str(where), "-latest", "-products", "*", "-property", "installationPath"], text=True).strip()
    return Path(root) / "VC" / "Auxiliary" / "Build" / "vcvarsall.bat"


def write_unit(source: Path, headers: list, names: list):
    lines = ["#include \"plugin.h\""]
    lines += [f"#include \"{header.name}\"" for header in headers]
    # A pointer in an exported variable is enough for the compiler to describe the whole type.
    lines += [f"extern \"C\" __declspec(dllexport) {name}* layout_{name} = nullptr;" for name in names]
    source.write_text("\n".join(lines) + "\n", encoding="utf-8")


def main() -> int:
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    sdk = Path(sys.argv[1])
    output = Path(sys.argv[2]) if len(sys.argv) > 2 else DEFAULT_OUTPUT
    output.mkdir(parents=True, exist_ok=True)
    game = sdk / "plugin_sa" / "game_sa"
    headers = sorted(game.glob("*.h"))
    includes = [sdk / "plugin_sa", game, game / "enums", game / "rw", game / "meta", sdk / "safetyhook",
                sdk / "shared", sdk / "shared" / "game"]
    source = output / "layouts.cpp"
    command = (
        f'call "{vcvars()}" x86 >nul && cl /nologo /c /Zi /std:c++latest /EHsc /MD /w /bigobj '
        "/D_CRT_NON_CONFORMING_SWPRINTFS /D_SILENCE_CXX17_CODECVT_HEADER_DEPRECATION_WARNING "
        "/D_DX9_SDK_INSTALLED /DGTASA /DPLUGIN_SGV_10US /DRW "
        + " ".join(f'/I"{path}"' for path in includes)
        + f' /Fo"{output / "layouts.obj"}" /Fd"{output / "layouts-compile.pdb"}" "{source}"'
    )
    excluded = []
    hidden = set()  # validated inside a namespace, a class or a disabled block: not nameable here
    for attempt in range(40):
        kept = [header for header in headers if header not in excluded]
        names = sorted({name for header in kept
                        for name in VALIDATED.findall(header.read_text(encoding="utf-8", errors="replace"))} - hidden)
        write_unit(source, kept, names)
        result = subprocess.run(command, shell=True, capture_output=True, text=True, errors="replace")
        if result.returncode == 0:
            break
        unit = source.read_text(encoding="utf-8").splitlines()
        unnamed = {LAYOUT.search(unit[int(line) - 1]).group(1) for line in FAILED_UNIT.findall(result.stdout)
                   if LAYOUT.search(unit[int(line) - 1])}
        failing = {Path(path).name.lower() for path in FAILED_IN.findall(result.stdout)}
        dropped = [header for header in kept if header.name.lower() in failing]
        if not dropped and not unnamed:
            print(result.stdout[-3000:])
            return 1
        excluded += dropped
        hidden |= unnamed
        print(f"attempt {attempt + 1}: excluded headers {[header.name for header in dropped]}, names {sorted(unnamed)}")
    else:
        return 1
    link = (
        f'call "{vcvars()}" x86 >nul && link /nologo /DLL /NOENTRY /DEBUG:FULL /FORCE:UNRESOLVED '
        f'/OUT:"{output / "layouts.dll"}" /PDB:"{output / "layouts.pdb"}" "{output / "layouts.obj"}"'
    )
    result = subprocess.run(link, shell=True, capture_output=True, text=True, errors="replace")
    if not (output / "layouts.pdb").exists():
        print(result.stdout[-3000:])
        return 1
    print(f"{len(names)} classes from {len(kept)} headers ({len(excluded)} excluded) -> {output / 'layouts.pdb'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
