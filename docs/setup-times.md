# Setup times

The one place for the measured setup times of both contributor paths. `ONBOARDING.md`,
`README.md` and the Discord posts quote this file; when a step gets faster, the coordinator updates
the numbers here (with the date and the commit) and the copies after them.

Reference machine: AMD Ryzen 7 7800X3D (8 cores, 16 threads), NVMe SSDs, Windows 11. A slower CPU
or a hard disk can take several times longer, the full path most of all (step 0 is bound by the CPU
and the disk).

## Quick path (no Unreal)

Measured 2026-12-02 on main `f6797c69`: a fresh `git clone` of the public repository, an empty
`~/.sa-unreal` except `paths.json` with `SA_GAME_DIR`, no `SA_*` environment variables, and a game
folder holding **only `gta_sa.exe`** 1.0 US (copied alone into an empty folder). Visual Studio 2022
Build Tools, CMake, Python and the `tools/requirements.txt` packages were already installed. Other
work ran on the machine at the same time, so the build time is an upper bound.

| Step | Only `gta_sa.exe` (2026-12-02) | Folder with content (2026-12-02 dry run) |
| --- | --- | --- |
| `git clone https://github.com/sonochiwa/gta-sa-unreal` | 4 s | 4 s |
| `cmake -S . -B build/headless -G "Visual Studio 17 2022" -A x64` | 3 s | 4 s |
| `tools\configure_oracles.ps1 -Game <folder>` (reconfigure) | 12 s | 13 s |
| `cmake --build build/headless --config Release --parallel` (core, tests and the oracle fixtures run in Unicorn) | 5 min 34 s (105 fixtures) | 16 min 31 s (with the content oracles and one CMake rerun mid-build) |
| `ctest --test-dir build/headless -C Release` | 15 s (`-j 16`) | 47 s (`-j 8`) |
| **Total** | **about 6 min** | **about 18 min** |
| Tests | 284: 277 passed, 7 skipped, 0 failed | 373, 168 executable comparisons, 0 skipped |
| Build folder | 1.6 GB | 3.8 GB |

Result: 284 tests, 277 passed, 7 skipped, 0 failed; 105 executable comparisons ran (with
`gta_sa.exe` alone).

Only `gta_sa.exe` is the quick path of `ONBOARDING.md`. Skipped there: `timecycle`, `plane`,
`stencil_shadows`, `stats`, `fx`, `vehicle_fx`, `weapon_fx` (their options stay empty because they
also read content); not built at all, because their options stay empty: the comparisons that read
converted content (collision, paths, vehicles, animations and about 50 more) and the audio data
checks (they need the game's `audio\` folder). The second column is the outside-contributor dry
run of 2026-12-02 (PRs #41 and #42) on the owner's installation, which has `content\` and `audio\`
next to the executable, so every comparison was built: that is what the quick path grows to after
`tools\setup_content.ps1 -SkipImport -SkipPackage`.

With fewer cores the build grows roughly in proportion: expect 10–20 minutes on 4–8 threads.

First-time installs, not measured here (typical figures, they depend mostly on the connection):

| What | Download | On disk | Time |
| --- | --- | --- | --- |
| Visual Studio 2022 Build Tools, C++ workload with recommended parts and Windows SDK 10.0.26100 | 2–3 GB | 7–9 GB | 15–40 min |
| Python 3.13 | 30 MB | 100 MB | 2 min |
| `pip install -r tools/requirements.txt` (Unicorn, Capstone) | 20 MB | 60 MB | 1 min |
| Git, GitHub CLI, CMake (if not from the Build Tools) | 150 MB | 400 MB | 3 min |
| Optional: `sa-exe` MCP (Ghidra 12.2, JDK 25, venv, one analysis of the exe) | 0.8 GB | 1.5 GB | 30–45 min |

So: about 30 minutes once, most of it the Build Tools download; then a small port with an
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

