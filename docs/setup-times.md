# Setup times

The one place for the measured setup times of both contributor paths. `ONBOARDING.md`,
`README.md` and the Discord posts quote this file; when a step gets faster, the coordinator updates
the numbers here (with the date and the commit) and the copies after them.

Reference machine: AMD Ryzen 7 7800X3D (8 cores, 16 threads), NVMe SSDs, Windows 11. A slower CPU
or a hard disk can take several times longer, the full path most of all (step 0 is bound by the CPU
and the disk).

## Quick path (no Unreal)

Measured 2026-12-01 on main `4b846ae6` plus the `configure_oracles.ps1` of ADR 0072: a fresh
`git clone`, an empty `~/.sa-unreal`, no environment variables, a game folder holding only
`gta_sa.exe` 1.0 US. Visual Studio 2022 Build Tools, CMake and Python were already installed.

| Step | Time |
| --- | --- |
| `cmake -S . -B build/headless -G "Visual Studio 17 2022" -A x64` | 4 s |
| `tools\configure_oracles.ps1 -Game <folder with gta_sa.exe>` (reconfigure) | 12 s |
| `cmake --build build/headless --config Release --parallel` (core, tests and 103 oracle fixtures run in Unicorn) | 5 min 14 s |
| `ctest --test-dir build/headless -C Release -j 16` | 14 s |
| **Total** | **about 5.5 min** |

Result: 282 tests, 275 passed, 7 skipped, 0 failed; 105 executable comparisons ran. The build
folder takes 1.6 GB. Skipped with `gta_sa.exe` alone: `stats`, `fx`, `vehicle_fx`, `weapon_fx`
(they read `content\` next to the executable), `timecycle`, `plane`, `stencil_shadows`; not built at
all, because their options stay empty: the comparisons that read converted content (collision,
paths, vehicles, animations and about 40 more) and the audio data checks (they need the game's
`audio\` folder). The maintainer's configuration with content has 371 tests.

With fewer cores the build grows roughly in proportion: expect 10–20 minutes on 4–8 threads.

First-time installs, not measured here (typical figures, they depend mostly on the connection):

| What | Download | On disk | Time |
| --- | --- | --- | --- |
| Visual Studio 2022 Build Tools, C++ workload with recommended parts and Windows SDK 10.0.26100 | 2–3 GB | 7–9 GB | 15–40 min |
| Python 3.13 | 30 MB | 100 MB | 2 min |
| `pip install -r tools/requirements.txt` (Unicorn, Capstone) | 20 MB | 60 MB | 1 min |
| Git, GitHub CLI, CMake (if not from the Build Tools) | 150 MB | 400 MB | 3 min |
| Optional: `sa-exe` MCP (Ghidra 12.2, JDK 25, venv, one analysis of the exe) | 0.8 GB | 1.5 GB | 30–45 min |

So: about 30–60 minutes once, most of it the Build Tools download; then a small port with an
oracle is typically 20–60 minutes of agent time. A first task including setup fits in an evening.

Converting the game without Unreal (`tools\setup_content.ps1 -Game <game> -SkipImport
-SkipPackage`, for the comparisons that read converted content): converter build 3.6 min,
conversion 10.7 min, 3 GB (2026-12-01, `docs/notes/setup-content.ru.md`).

## Full path (the game)

Step 0, `tools\setup_content.ps1 -Game <game>`, from an empty `Content\` on a fresh clone
(2026-12-01, main after ADR 0148, `docs/notes/setup-content.ru.md`; Ryzen 7 7800X3D, 32 GB RAM, NVMe):
about **1 hour** for the default `full` profile, about **45 min** for `-Profile game`. The result
is identical to the earlier, slower import (130 612 assets compared by `tools/content_diff.py`).

| Step | Time |
| --- | --- |
| Converter and editor modules, built side by side | 2–4 min |
| Conversion | 6 min |
| World import (14 008 models, 3 editors at once) | 24 min |
| The other import steps (a few editor processes) | 18 min |
| Cooked package (`tools\package.ps1 -Full`) | 10 min |

Profiles: `-Profile core` stops after the exe check (the quick path needs nothing more);
`-Profile game` leaves out the Unreal LODs and the HLOD proxies (the game runs, far views are
heavier); `full` (default) builds everything.

The parallel import sizes itself from the free RAM: with 16 GB it runs fewer editors at once and
takes longer; with 8 cores or fewer, or a hard disk instead of an SSD, expect 2–3 hours or more.
The first run also fills Unreal's derived-data cache (shaders, compressed textures); a second run
of step 0 on the same machine reuses it.

Disk: about 31 GB for the project (Content 11.6, Intermediate 6.9, references 3.3, Saved 3.0,
converted content 2.9, package 2.6), besides Unreal Engine 5.8 (about 60 GB from the Epic Games
Launcher), the Visual Studio Build Tools, the .NET Framework 4.8 Developer Pack and Python.
Installing Unreal Engine itself takes 30–90 minutes depending on the connection.

