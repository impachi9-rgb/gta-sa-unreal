"""Make a test package of this checkout's game build without packaging.

Hard-links every file of the main checkout's package (build/package-play/Windows) into
<checkout>/build/package-test/Windows, leaves out the Saved folders (the game writes there, and a
write through a hard link would change the main package), then puts real copies of this checkout's
Binaries/Win64/SaUnreal.exe and .pdb (tools/build-game.ps1) in place of the linked ones. The cooked
content stays the main package's: a branch that changes Content/ or Config/ needs a real package.
Run tools/run_scenarios.ps1 -Package build\\package-test afterwards.

Usage: python tools/link_package.py [--main <main checkout>]
"""
import argparse
import os
from pathlib import Path
import shutil
from sa_paths import sa_path_or  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--main', type=Path, default=sa_path_or("SA_MAIN_CHECKOUT"))
    args = parser.parse_args()
    source = args.main / 'build' / 'package-play' / 'Windows'
    target = ROOT / 'build' / 'package-test' / 'Windows'
    if source.resolve() == target.resolve():
        raise SystemExit('the test package would be the main package')
    linked = 0
    for folder, dirs, files in os.walk(source):
        dirs[:] = [d for d in dirs if d != 'Saved']
        relative = Path(folder).relative_to(source)
        (target / relative).mkdir(parents=True, exist_ok=True)
        for name in files:
            destination = target / relative / name
            if not destination.exists():
                os.link(Path(folder) / name, destination)
                linked += 1
    binaries = target / 'SaUnreal' / 'Binaries' / 'Win64'
    for name in ('SaUnreal.exe', 'SaUnreal.pdb'):
        built = ROOT / 'Binaries' / 'Win64' / name
        if not built.exists():
            raise SystemExit(f'no {built}: run tools/build-game.ps1 first')
        destination = binaries / name
        if destination.exists():
            destination.unlink()  # the link only; the main package keeps its file
        shutil.copy2(built, destination)
    print(f'{linked} files linked; {binaries / "SaUnreal.exe"} is this checkout\'s build')


if __name__ == '__main__':
    main()
