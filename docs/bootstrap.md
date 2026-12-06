# Building the bootstrap

## Step 0: your own copy of the game to a cooked package

Every developer converts their own legal copy of GTA San Andreas 1.0 US and cooks it with Unreal;
no game file is in the repository or downloaded. One script does it:

```powershell
tools\setup_content.ps1 -Game "<GTA San Andreas folder>" [-Out <folder>] [-UnrealRoot <UE 5.8>] [-Profile core|game|full]
```

Profiles (`-Profile`, default `full`):

| Profile | Steps | Enough for |
| --- | --- | --- |
| `core` | the exe check only | the headless core, its tests and the oracles: they read `gta_sa.exe` (`-DSA_GAME_EXE=`), not converted content |
| `game` | everything except the Unreal LODs (`ue_world_lods.py`) and the HLOD proxies (`ue_world_hlod.py`) | starting and playing the game: both are deviations for the raised HD draw distance (bug 188); without them the streamer draws SA's own LOD models beyond the HD reach, as the executable does, and the far HD models cost more triangles (`Far proxies: none` in the log). Checked: the package passes `play-start` |
| `full` | everything | the `Content\` the project is developed and checked with |

A later run with a larger profile continues the import with the steps it lacks.

1. **Check**: `gta_sa.exe` must be 1.0 US (SHA-256 `237dcd1b…e0e059`, the file every oracle is
   pinned to); the folder must hold the original, unconverted files (`data\gta.dat`,
   `models\gta3.img`, `anim\ped.ifp`, `text\american.gxt`). The game folder is only read.
2. **Build** the converter, Resource System, from `converter/` (its source, v0.10.2,
   `335eb54c` of sa-resource-system, the release that reproduces today's content; THIRD_PARTY_NOTICES.md). MSBuild,
   Release|Win32, Visual Studio 2022 C++ tools (v143); about 2-4 minutes. The editor modules
   (`tools\build-editor.ps1`, about 4-5 minutes on a fresh clone) build in the background at the
   same time.
3. **Convert** into `<Out>\content` (default `sa-content` next to the repository, never inside the
   repository or the game folder): `ResourceConverter convert <game> <Out>`, then
   `convert-data <game> <Out>\content` and `validate <Out>\content`. About 6-11 minutes, 3 GB,
   36 484 files.
4. **Import** the content into `Content\`: 25 steps from an empty `Content\` (the list `$ImportSteps`
   in the script, with the dependency of each step): the full-world manifest and import, the world
   registry, the world material passes, the sky map and its materials, FX, water, coronas, every
   ped model, vehicle and ped materials, display space, Unreal LODs, HLOD (needs a GPU, no window)
   and the ResourceProbe default map. Editor scripts run through `tools\run_content_scripts.ps1
   -OneEditor`: consecutive scripts share one editor process (`tools\ue_run_scripts.py`; the
   editor's start, mostly the asset registry scanning `Content\`, took 50-100 s per script), the
   LOD script runs in two processes when the free RAM allows (`PARALLEL_SHARDS`), the probe scene
   in a process of its own (`OWN_EDITOR`). The world import (`tools\import-full-world.ps1`) runs
   up to 4 editors at once on disjoint sets of models, as many as the free RAM holds at about
   6 GB each (`-ImportWorkers <n>`; 1 = the sequential import). `-SeparateEditors -ImportWorkers 1`
   is the former one-process-per-step import. ADR 0148.
   After the material passes, `tools\material_compile_check.ps1` cooks `Content\SaMaterials` in a
   throwaway project with ray tracing on and fails on a material without a shader map (a custom
   HLSL node that does not compile as HLSL 2021; bug 338, ADR 0180). `run_content_scripts.ps1`
   runs it too, after scripts that saved a material there (`-NoMaterialCheck` skips it).
   Only in the main checkout: a worktree has no `Content\`.
5. **Package**: `tools\package.ps1 -Full`. Then
   `build\package-play\Play.cmd "<Out>\content" "-SaGameDir=<game>"`: `<Out>` is not the game
   folder, and without `-SaGameDir=` the game looks for `gta_sa.exe` next to `content` and runs
   without its sounds, stock animation groups and menu screens (`Exe tables: ... cannot open`).

`-SkipBuild`, `-SkipConvert`, `-SkipImport`, `-SkipPackage` skip a step; a step whose output is up
to date is skipped by itself (stamps `<Out>\setup-content.json`, `build\setup-content\*.json`:
converter commit, exe hash, which conversion an import and a package were made from); an
interrupted import resumes at the step it stopped at. `-Force` redoes everything; `-DryRun` prints
every command without running it. SA's LOD models are not imported (the LOD chain replaces them,
`docs/notes/world-slod.ru.md`); `-KeepSaLods` imports them, for `-SaOriginalLods`. A `Content\` imported
before that is cleaned by `python tools\drop_sa_lods.py --content "<Out>\content"` (`--dry-run` measures).
Afterwards point the tools at the result:
`SA_CONTENT_ROOT=<Out>\content`, `SA_EXE=<game>\gta_sa.exe`,
`SA_CONVERTER=converter\build\ResourceConverter.exe` (see "Local paths").

`python tools\compare_content.py <content A> <content B>` compares two conversions file by file
(path, size, SHA-256). Checked 2026-12-01: the converter built from `converter/`, run on the clean
original, reproduced the content the project was developed against byte for byte (36 484 of
36 484 files).

`python tools\content_diff.py dump --project <checkout> --out <file.json.gz>` describes every asset
of a checkout's `Content\` (through the editor, which saves nothing), and `python
tools\content_diff.py compare <a> <b>` lists what differs between two such descriptions: a change
to step 0 is checked by comparing the `Content\` it builds from empty with the one before. Times
and the comparison of the faster step 0: `docs/notes/setup-content.ru.md`, "Ускорение".

## Local paths

Nothing in the repository names a folder of one machine. Tools ask for a path by name
(`tools/sa_paths.py`, and `tools/sa_path.ps1` for PowerShell parameter defaults); the value comes
from the environment variable of that name, else from `~/.sa-unreal/paths.json` (start from
`tools/sa_paths.example.json`), else from a default derived from another name. Docs write the
names as `%SA_GAME_DIR%` and so on; `python tools/sa_paths.py` prints this machine's values.

| Name | What | Default |
| --- | --- | --- |
| `SA_GAME_DIR` | converted 1.0 US installation (`gta_sa.exe`, `content/`), read only | — |
| `SA_CONTENT_ROOT` | converted content | `SA_GAME_DIR/content` |
| `SA_EXE` | `gta_sa.exe` 1.0 US | `SA_GAME_DIR/gta_sa.exe` |
| `SA_CONVERTER` | `ResourceConverter.exe` | `SA_GAME_DIR/ResourceConverter.exe` |
| `SA_ORIGINAL_DIR` | clean original installation (frames of the original) | — |
| `SA_REFERENCE_DIR` | modded reference installation (modloader HD assets) | — |
| `SA_TOOLS_DIR` | Ghidra, JDK, `exe-mcp-venv`, name index | — |
| `SA_REFS_DIR` | reference repositories (docs/references.ru.md) | — |
| `SA_GTA_REVERSED` / `SA_GTA_REVERSED_ROOT` | gta-reversed, latest / pinned | `SA_REFS_DIR/gta-reversed[-pinned]` |
| `SA_ASPECT_FIXES_DIR` | aspect-ratio fixes release (`tools/hd_overrides.py`) | — |
| `SA_MAIN_CHECKOUT` | the main checkout | found through git |

`.mcp.json` starts `tools/exe_mcp.py` with the `python` on PATH, which hands over to
`SA_TOOLS_DIR/exe-mcp-venv`. `Play.cmd` without an argument takes `SA_CONTENT_ROOT` the same way.

### Public audit

`python tools/public_audit.py [--tree] [--history] [--summary] [--category ...]` lists personal
data, files derived from the original game (media, binaries, literal tables next to a citation of
the executable), secrets and code that adapts gta-reversed, with file, line and (in `--history`)
the first commit. Exit code 1 when anything is found. Findings of the history:
docs/notes/public-audit.ru.md.

### gtasa-pc-matching: the first source, by 1.0 US address (ADR 0181)

gtasa-pc-matching is a byte-matching decompilation of the 1.0 compact exe. Its addresses are our
1.0 US addresses: our `gta_sa.exe` is the cracked exe the compact one was made from, with the same
seven sections at the same places (docs/notes/gtasa-pc-matching.ru.md). The committed
`data/compact-to-us.txt` gives every function and named variable its name and source file, so
lookups need only the repository; reading the source needs the clone.

```
git clone -c core.longpaths=true https://github.com/Almamu/gtasa-pc-matching "%SA_REFS_DIR%\gtasa-pc-matching"
python tools/matching_source.py 0x5E8CD0             the source of the function holding an address
python tools/matching_source.py CPed::ProcessControl by name; --list for the table's entries only
python tools/compact_map.py --find 0xB7CB84          name, source file and kind of an address
python tools/compact_map.py                          rebuild the table (clone + SA_EXE, pefile, capstone)
python tools/compact_map.py --self-test              show that a shifted mapping fails the check
```

`tools/exe_names.py --find`, the `sa-exe` MCP (`matching_source`, `find_name`, `decompile` by
name) and `tools/port_coverage.py --units` read the same table. `tools/public_audit.py` allows that
one file only while each line is a row of it (COMPACT_MAPS).

### Progress site and Discord announcements

The progress page counts everything from the repository (`tools/progress_report.py`, see its
docstring). Two outputs from one template, `tools/progress/page.html`:

- `python tools/progress_report.py` writes `build/progress/index.html` with the data embedded
  (the claude.ai Artifact) and `build/progress/progress.json`.
- `python tools/progress_report.py --site [--build <main checkout>\build]` writes the GitHub Pages
  site: `site/index.html` fetches `site/progress.json` next to it. `--build` is where `headless\`
  (`ctest -N`) and `scenarios\nightly-*.txt` are; a worktree has none of its own.

CI publishes the site on every push to `main` (ADR 0160): `.github/workflows/pages.yml` recounts
everything, deploys `site/` with `actions/deploy-pages` and posts what grew to Discord
`#announcements`. Nobody runs a script for it. How each number is counted there:

- Function coverage without Ghidra: the function ranges come from the committed
  `data/exe-functions.txt`, which functions count (and their areas) from a gta-reversed checkout
  the workflow clones and never commits (`--exe-functions`, `--gta-reversed`). It gives the same
  count as the analysis in `SA_TOOLS_DIR` (3172 of 9218 at `f384f5ae`). After the analysis changes,
  `python tools/export_exe_functions.py` rewrites the list (`--check` only compares) and the
  maintainer commits it; `tools/public_audit.py` allows that one file only while it holds
  nothing but address pairs.
- Tests: what a clean checkout registers (`cmake` configure on `windows-2022`, then `ctest -N`),
  without the oracle tests that need `gta_sa.exe`; fewer than on the maintainer's machine.
- The history the page charts ("+79 since 30 Nov") and the last nightly summary come from the
  `progress.json` the site serves; the workflow reads it before counting (`--previous`). The
  committed `site/progress.json` is only the seed for a site that serves none yet, and is not
  updated any more. If the deployed file cannot be read (other than a 404), the run fails rather
  than drop the history.
- The Discord embed (`tools/discord/progress_post.py`) lists functions cited, oracles, scenarios and
  bugs fixed with the change since the deployed `progress.json`; it is not posted when none of them
  grew, nor by the daily redeploy. It needs the repository secret `DISCORD_BOT_TOKEN` (the owner
  adds it once: Settings > Secrets and variables > Actions; the bot's token as in
  `~/.sa-unreal/discord-token.txt`), plus the variable `DISCORD_GUILD_ID` if the bot is on more than
  one server. Without the secret (forks) the post is skipped. Optional variable
  `GTA_REVERSED_REF` pins the gta-reversed commit the names are read from (default: its latest).

To see locally what the next push would publish (nothing is committed or posted):

    tools\preview_progress.ps1           count as CI does into build\progress-preview and print
                                         the Discord embed against the deployed page
    tools\preview_progress.ps1 -Ghidra   count with the Ghidra analysis instead; the two must agree

The page also shows live numbers from the GitHub REST API in the visitor's browser
(unauthenticated, cached for 10 minutes in `sessionStorage`): open and merged PRs, the last 10
merges with authors, and open issues labelled `free`, `claimed` and `in review`. The repository is
the `REPO` constant at the top of the page's script; while it is private the page says so instead.

One setting the owner flips once, in the repository on GitHub: Settings > Pages > Build and
deployment > Source = "GitHub Actions" (Pages on a private repository needs a paid plan; on the
public repository it is free). The site is then at `https://<owner>.github.io/<repo>/`; move
`REPO` in `tools/progress/page.html` and `SITE_URL` in `tools/discord/progress_post.py` together
when the public repository is created.

The commit and PR feed in Discord `#github` is a GitHub webhook, not this script:
`python tools/discord/setup.py --github-webhook` creates it and writes its URL to
`build/discord-github-webhook.txt`; add that URL in GitHub, Settings > Webhooks (content type
`application/json`, events: pushes, pull requests, issues).

## Portable x64 checks

```powershell
cmake -S . -B build/headless -G "Visual Studio 17 2022" -A x64
cmake --build build/headless --config Release --parallel 4
ctest --test-dir build/headless -C Release --output-on-failure
```

To enable the upstream differential test, pass the separate checkout:

```powershell
cmake -S . -B build/headless -A x64 "-DSA_GTA_REVERSED_ROOT=<gta-reversed checkout>"
```

The test adapter requires the pinned revision and reviewed file hashes.
No original process runs. The oracle changes storage and service dependencies,
not Clock.cpp algorithms. This is source-level validation, not a retail test.

### Tables read from the player's gta_sa.exe

The repository and the package hold no data copied out of `gta_sa.exe`. The
tables the core used to carry (sound distance attenuation, collision sounds,
cutscene tracks, radio tracks, ped speech, vehicle sounds and horn patterns,
script audio banks, CAnimManager's stock groups, the menu screens) are read
from the player's own executable when the game starts (`ExeTables.h`,
docs/adr/0134-exe-tables-at-runtime.ru.md). Only gta_sa.exe 1.0 US is
accepted (PE time stamp `0x427101CA`, image base `0x400000`).

- Headless: tests whose systems use the tables read the executable named by
  the cache option `SA_GAME_EXE` (`cmake/ExeTables.cmake`, passed in their
  environment). With it empty the build still succeeds and those tests print
  `SKIP:` and are reported as skipped.

  ```powershell
  cmake -S . -B build/headless -A x64 "-DSA_GAME_EXE=<game folder>/gta_sa.exe"
  ```

  A new test that needs the tables calls `sa_test::LoadExeTablesOrSkip()`
  (`tests/ExeTablesForTests.h`) at the start of `main` and adds its name to
  `sa_exe_tables_tests` in `cmake/ExeTables.cmake`.
- Unreal: nothing is generated at build time. When the module starts
  (`SaExeTables.cpp`), the host reads `<-SaGameDir=>/gta_sa.exe`, by default
  the folder that holds `-SaContentRoot=` (`gta_sa.exe` next to `content`).
  The log says `Exe tables: read from ...`; an error names the reason, and the
  sounds, stock animation groups and menu screens are then missing.

### Executable oracles are build steps

A `SA_<FEATURE>_EXE` option (with its content option, if any) enables the
comparison; an empty one skips it, as before. The fixture is not written when
CMake configures: `sa_add_oracle` (cmake/Oracles.cmake) makes
`tools/prepare_<feature>_oracle.py` a custom command of the target
`<feature>_oracle_fixture`, and the comparison test's executable depends on that
target. `cmake --build` reruns a script only when one of its inputs is newer
than the fixture:

- the script and every `tools/` module it imports, directly or through another
  module (found from its import lines when CMake configures);
- the executable and the content files the CMake block names (water.dat,
  nodes*.dat, handling.cfg, weapon.dat and the like).

Editing `CMakeLists.txt` reconfigures in seconds and runs no oracle. Not
tracked: whole content directories (collision, maps, vehicles), the pinned
gta-reversed checkout behind `--upstream` (each script checks its revision) and
the installed Python packages (Unicorn, Capstone). After such a change remove
the fixture (the OUTPUT of its `sa_add_oracle`, usually
`build/headless/<feature>_oracle/`) and build again, one oracle or all of them:

```powershell
Remove-Item -Recurse build/headless/<feature>_oracle
cmake --build build/headless --config Release --target <feature>_oracle_fixture
cmake --build build/headless --config Release --target oracle_fixtures
```

A new import becomes a dependency at the next configure; until then the build
reruns the script anyway, because the script itself changed. Measured with the
coordinator's set of options (50 fixtures): configure from scratch 9 s; the
first build, oracles in parallel with the compilation, 10 min; a comment in
`CMakeLists.txt` 19 s with no oracle; one touched script reruns only its own
fixture (and the fixtures of the scripts that import it).

## Unreal Editor

The editor modules built successfully with UE 5.8.4, changelist 58902052,
MSVC 14.44.35229 and Windows SDK 10.0.26100.0. The target rules use UE 5.8
build settings V7 and its include order. The engine is a separate installation.

The Windows editor build also needs .NET Framework SDK 4.6 or newer for
SwarmInterface, even when baked lighting is not used by this prototype.
The usual installation is Visual Studio Installer > Build Tools > Individual
components > .NET Framework 4.8 SDK (`Microsoft.Net.Component.4.8.SDK`).
See [Microsoft's component list](https://learn.microsoft.com/visualstudio/install/workload-component-id-vs-build-tools).

On the development workstation this prerequisite was supplied by extracting
the official Microsoft SDK MSI/CAB payload into a per-user SDK layout and
registering its real path under HKCU. Payload SHA-256 and the Microsoft MSI
signature were verified; the local evidence is in references/dependencies.
No engine source changes were needed for SDK detection.

```powershell
./tools/build-editor.ps1 -UnrealRoot "<UE installation>"
& "<UE installation>/Engine/Binaries/Win64/UnrealEditor.exe" "$PWD/SaUnreal.uproject"
```

The build script records Build.version only after a successful UBT build.
Other engine versions require review before asset cooking.
DX11 is the initial tested Windows profile; other RHIs need their own checks.
The configured startup map is generated locally by the probe scene script.

The native GameMode drives the portable clock and spawns a spectator pawn.
It does not provide
GTA character movement, a world, mission logic or performance evidence.

## Static GLB import probe

```powershell
python tools/probe_manifest.py --content "<converted content>" --asset "objects/dynamic2/CJ_FIREBIN_(L0).glb" --output references/probe-assets.json
```

Open the project, then run `tools/ue_import_probe.py` from the Unreal Python
console using `exec(open(r"<absolute script path>", encoding="utf-8").read())`.
The Python Script and Editor Scripting Utilities plugins are enabled for Editor.
The editor importer requires glTF/GLB Interchange support in the chosen engine.

Commandlet execution is also supported. Use forward slashes in `-script`
paths because the Python commandlet interprets backslash escape sequences:

```powershell
& "<UE installation>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" "$PWD/SaUnreal.uproject" -run=pythonscript "-script=<project>/tools/ue_import_probe.py" -unattended -nop4 -NullRHI
```

The script verifies source hashes, imports into a new `/Game/ResourceProbe`
directory, and records imported object paths plus the engine version under
references. It refuses to overwrite an existing probe destination. It does
not alter source content. Inspect the mesh, bounds, materials, textures and
scale before marking P2 complete; a returned asset is not visual validation.

This probe rejects skins, animation, remote URIs and dependencies outside the
content root. Local texture/buffer dependencies are recorded and hash-checked.
It does not
interpret GTA extras, collision, external texture dictionaries, prelight or
world placements. Those remain explicit porting work. Derived Unreal content
is ignored and must not be distributed as original game assets.

## Probe scene and runtime checks

After import, run `tools/ue_probe_scene.py` through the same Python commandlet.
It saves `/Game/Maps/ResourceProbe` with the imported static mesh, simple
lighting, a camera and a spectator spawn. Existing maps are never replaced
automatically. Scene generation uses actor classes rather than asset-placement
factories so it also works inside a commandlet.

The runtime check below loads the native GameMode, advances its clock and exits:

```powershell
& "<UE installation>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" "$PWD/SaUnreal.uproject" /Game/Maps/ResourceProbe -game -NullRHI -unattended -nosound -SaBootstrapSmokeSeconds=3
```

For a render capture, replace `-NullRHI` with
`-RenderOffscreen -d3d11 -ResX=1280 -ResY=720 -windowed` and add
`-SaBootstrapCapture`. A successful capture writes
`Saved/Screenshots/ResourceProbe.png` before the smoke check exits.
`-SaCaptureHud` keeps the HUD (radar, blips, money) in that capture; without it the picture is
the 3D view only. The scenario `radar-blips` uses it for a frame of the radar with the blips the
scripts set after the intro (`Radar: … blip …` lines in the log, docs/notes/radar-blips.ru.md).
A scripted `FLASH_HUD_OBJECT` logs `HUD flash: item <n> starts` and `HUD flash: item <n> ends after
<frames> drawn frames, hidden in <frames>` (scenario `hud-flash-radar`: a new game with CJ on a BMX, the
help thread flashes the radar for 7 s; docs/notes/hud-flash.ru.md). With `-SaCaptureHud
-SaCaptureBurst=N` during the flash, `python tools/hud_radar_frames.py <Screenshots folder> <capture
name>` says in which burst frames the radar is drawn.
`-SaStoryPilot` is a test player for unattended story runs (docs/notes/story.ru.md): when a
mission keeps asking whether the player is in one of its cars, he is put beside it and the enter
button is pressed; when a player locate stays false for 5 s, he (or his car) is moved into the
smallest such area; a player in a script car more than 60 m from that area is first driven there
by the car's AI (TASK_CAR_DRIVE_TO_COORD, once per area) so that what the mission does on the way
happens. Each move logs `Story pilot: ...`. With `-SaLaunchMission=<id>@<ms>` it
drives one mission off screen.
`-SaPedWarpAt=<seconds>,x,y,z,heading[;...]` puts the player, on foot, at that point (feet height,
degrees) at that game time, as SET_CHAR_COORDINATES does (checks only); several warps separated by `;`
run in time order (the `teleport` route of `tools\perf_routes.ps1`). `-SaCollisionProbeAt=<seconds>:x,y[,top,bottom];...`
logs every collision entity a vertical line meets (`LogSaCollisionProbe`: kind, model, instance,
visibility, RW object, area, LOD) and the cars within 6 m; `-SaCollisionProbeGrid=<seconds>:x0,y0,x1,y1,step`
walks a grid of columns and logs only what no drawn building stands for, then
`Collision grid at <ms>: N columns, ...`. The entity the player stands on is logged once each as
`The player stands on ...` when it is a car, an object or a building without a drawn model
(bug 245, docs/notes/collision-probe.ru.md). A player in an open entry/exit's box without a
transition logs `Interiors: the player is in entry/exit NAME ... but no transition starts` once per marker.
`-SaScriptTrace=<script name>` logs every command that script runs with its address;
`-SaScriptTraceValues` adds CTheScripts::ScriptParams[0..5] as the previous command left them
(`params before: int/float ...`), which shows what a command read or stored.
Use a longer smoke duration on a cold shader cache, then inspect the image.
The probe geometry has no gameplay collision; lighting is illustrative.

The first local run imported CJ_FIREBIN_(L0), created the map, passed both
runtime checks and produced a 1280x720 screenshot. Bounds were approximately
75.21 x 71.64 x 120.39 cm with three material slots. The image was inspected:
geometry and textures were visible without checkerboard material placeholders.
Importer warnings reported degenerate strip triangles and unsupported
MSFT_texture_dds; ordinary PNG fallbacks were imported. Full GTA resource
semantics and a native DDS path are separate work.

## Engine references

- [Unreal modules](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-modules)
- [glTF format support](https://dev.epicgames.com/documentation/unreal-engine/gltf-file-format-support-in-unreal-engine)
- [Anti-aliasing and upscaling](https://dev.epicgames.com/documentation/en-us/unreal-engine/anti-aliasing-and-upscaling-in-unreal-engine)


## World crop probe (P3)

```powershell
python tools/world_manifest.py --content "<converted content>" --half-extent 300 --lod-half-extent 1000 --output references/grove-world.json
```

Then run `tools/ue_world_import.py` and `tools/ue_world_scene.py` through the
Python commandlet (forward slashes in `-script`, see above), and package with `tools/package-windows.ps1`. Launch the
packaged map from PowerShell, not Git Bash, which rewrites `/Game/...` paths:

```powershell
build/package-grove/Windows/SaUnreal.exe /Game/Maps/GroveProbe -RenderOffscreen -d3d11 -ResX=1280 -ResY=720 -windowed -nosound -SaBootstrapSmokeSeconds=10 -SaBootstrapCapture
```

`-SaCaptureEvery=<seconds>` (with `-SaBootstrapCapture`) saves a frame every that many seconds of
the run as `<name>_t<ms>.png`, for transitions longer than a burst; `tools\capture_series.ps1`
flies `-SaFlyRoute` into a place and takes such a series (bug 255: `-SaFlySpin=180` at the spot
turns the camera past a building 50 m away). With the streamed world the drawn camera, which the
renderer and the streamer read, follows the flythrough route (before bug 255 it kept the first
frame's view axis for the whole flight).

`-SaCamera=x,y,z` and `-SaLookAt=x,y,z` (GTA metres) move the spectator before
the first frame (not while the player drives: the follow camera wins; for a capture in a car use
`-SaCaptureBurst=N -SaCaptureEye=x,y,z -SaCaptureLookAt=x,y,z`, which draw the burst frames from
that place); `-SaDrawDistance=` sets `CRenderer::ms_lodDistScale` (the menu
draw distance, 1.2 by default). The smoke line reports `drawn`, `lods` and
`fading` entity counts from the ported CRenderer. `-SaFps` shows a frame rate
overlay averaged over half a second (mean FPS, mean and worst frame time).

The player's own settings come from the port's `sa_unreal.set` (the format of `gta_sa.set`) in
"Documents/SA-Unreal User Files" (see User files below; `-SaSettings=<file>` for another), read as CMenuManager::LoadSettings does (`MenuSettings`):
mouse sensitivity and vertical invert, the draw distance (`-SaDrawDistance=` overrides it), the
antialiasing level and widescreen. The picture is drawn as a
fullscreen RenderWare camera: horizontal FOV 70 over CDraw's aspect ratio (4:3, or 16:9 with
widescreen on), so 4:3 is stretched across a 16:9 screen as in the PC game. That projection is
`USaLocalPlayer`, which the editor that cooks cannot load (its module build needs the .NET
Framework SDK), so the class is set on the command line; `tools/Play.cmd` (copied next to the
packaged `Windows` folder) starts the game that way, fullscreen at the desktop resolution with
full rendering resolution:

```powershell
build/package-play/Play.cmd "<converted content>"
```

Usage: `Play.cmd ["<converted content>"] [options...]`. A first argument that starts with `-` is an
option, not the content folder, which then comes from `SA_CONTENT_ROOT` or `paths.json`
(`Play.cmd -SaSunLight`; PowerShell drops an empty `""`, so `Play.cmd "" -SaSunLight` arrives the
same way). Every option after it reaches the game as typed, any number of them, `=` included
(`-SaGfx=aa:smaa,bloom:soft`).

A development package of one area (docs/notes/dev-region.ru.md) cooks only the world models that
can be seen from there instead of the whole `/Game/WorldProbe`. In the main checkout:

```powershell
python tools/region_manifest.py --region grove
tools/package.ps1 -Region Grove
build/package-grove/Play.cmd "<converted content>"
```

`region_manifest.py` writes `Content/World/Regions/grove.txt` and `grove.json` and the cook
profile `Config/Custom/Grove/DefaultGame.ini` (not in Git); `package.ps1 -Region Grove` cooks
with `-CustomConfig=Grove` into `build/cook-grove`, stages into `build/stage-grove` and archives
into `build/package-grove`, leaving the whole-map package alone. Its `Play.cmd` adds
`-SaWorldRegion=grove`: the streamer keeps only the meshes of the models in
`Content/World/Regions/grove.txt` and requests no other package (a deviation: the others stream
and collide but draw nothing); the log says once how many models it skipped.

### Renderer: deferred only (ADR 0159)

The project renders deferred (`r.ForwardShading=False` in `Config/DefaultEngine.ini`; SSAO and
DBuffer decals off, as they change no pixel of this content): SM6 on D3D12, the default RHI, and
SM5 on D3D11 (`-d3d11`, `Play-D3D11.cmd`, the capture scripts). The forward renderer with MSAA
(ADR 0040) is retired: ADR 0156 measured the two as close (equal GPU time, a frame 2-8 % slower on
the render thread in deferred), and ray tracing, Lumen and the vendor upscalers need deferred.
There is one package, one cook and one PSO cache (SM6); the forward era's comparison is history
(docs/notes/deferred-vs-forward.ru.md). Each `-SaPerf` report has a `rendering` block (renderer,
RHI, feature level, AA method, screen percentage) and the video memory.

`tools\perf_aa.ps1` runs the package through `perf_routes.ps1` (routes lscentre, fastdrive,
flight, turn, crowd; one run each, ~12 min per configuration) for each anti-aliasing (TSR, TAA,
SMAA, none, DLAA with its plugin; `tsr200` is TSR with the engine's 200 % history) and render scale (`-Scales`, TSR and TAA's own upscale, or
`<s>spatial`), and writes `build\perf-routes\aa-report.md` (frame mean and p99, GPU and
render-thread p50/p99, draw calls, peak video memory, against TSR, and a check that every run
rendered with its configuration).

### Shipping package, LTO and PGO (docs/notes/shipping.ru.md)

`build\package-play` stays Development: scenarios and tools read its logs. The Shipping package
lives in `build\package-ship` (the user's shortcut "SA-Unreal Shipping" starts its `Play.cmd`):

```powershell
tools\package.ps1 -Shipping
tools\pgo.ps1
build\package-ship\Play.cmd "<converted content>"
```

`package.ps1 -Shipping` compiles the Shipping target with link-time code generation (UnrealBuildTool
`-LTCG`; `-NoLTO` without it) and stages the main checkout's existing cook into a pak straight in
`build\package-ship` (`-SkipPak` keeps the staged pak: code only). From a worktree it builds the
worktree's code against the main checkout's cook and copies the plain files of `Content/World`.
It queues on `tools\build_branch.ps1`'s lock. `tools\pgo.ps1` then builds an instrumented binary
(`-PGOProfile`), runs it over the routes of `tools\perf_routes.ps1` (each run writes a `.pgc`
when it exits), keeps the profile in `Build\Windows\PGO` (ignored by Git; UnrealBuildTool reads a
copy in `Platforms\Windows\Build\PGO`) and builds the optimised binary (`-PGOOptimize`);
`tools\pgo.ps1 -Step optimize` rebuilds with the kept profile. After code changes run the whole
loop again.

Shipping has no logs, no console, no `stat` and no CSV profiler, saves to
`%LOCALAPPDATA%\SaUnreal\Saved`, and ignores `-ini:` overrides and the map on the command line.
The port covers the last two: `-SaLocalPlayer` sets `USaLocalPlayer` in any build (the Shipping
`Play.cmd` passes it), and a Shipping build makes the command line's map the default map.
`-SaStatusFile=<file>` appends the start's facts (map, post process volumes, timecycle, player
class) to a file in any build. `python tools\shipping_log_audit.py` lists `UE_LOG` calls whose
arguments change state (Shipping drops them with the log).

Frame times in any configuration: `tools\perf_routes.ps1 -Game <exe> -Label <name>` runs the
routes fly, park, drive, gunfight, crowd, cutscene off screen with `-SaPerf` and `-SaPerfFrames`
(every frame to `Saved/Perf/<name>.csv`); `tools\ship_compare.ps1 -Variants a=<exe>,b=<exe>`
alternates several binaries over them and `python tools\perf_routes_report.py <folders>` tabulates
p50/p95/p99/max, frames over 8 and 16.7 ms and the game and render threads.

The streamed world streams generously by default (a deviation, bug 151, docs/notes/streaming.ru.md):
HD models draw up to 1500 m away instead of the executable's 300 m (`-SaHdDistance=<metres>`, 300
for the exe's reach; 800 before bug 188), and every model drawn within its draw radius + 50 m is loaded in a 1550 m
ring (the HD reach + 50 m) around the camera in
every direction, a 400 m ring around the point the player's car reaches in 4 s, the LODs within
the far plane all around, at any height; the draw distance of every model and LOD is x3 the
menu's (x1.5 before bug 188: `-SaDrawBoost=1.5 -SaHdDistance=800` is the old default); the streaming budget is 768 MB instead of the exe's 50 MB, so models stay loaded. The
scene loads that ring behind the loading screen. `-SaStreamExe` restores the executable's
distances, budget and requests for comparisons; `-SaDrawBoost=<x>` and
`-SaStreamPreload=<metres>` set the factor and the ring (0 turns the preload off);
`-SaStreamMemory=<KB>` still sets the budget. Instances that leave the view keep their fade
until the renderer sees them again (`-SaHideOffScreen` hides them as before, diagnostic). A
model component none of whose instances is drawn is hidden, so it costs no draw call
(`-SaKeepHiddenComponents` keeps it, diagnostic); the `Streaming: ...` smoke line counts the
components and the hidden ones.

Diagnostics for "what is this on screen" (bug 351): `-SaHeldLog` logs every 5 s the entities the
far proxies hold (bug 291) that are drawn in view beyond their own radius, with position, bound
sphere, fade, instance set and base materials; `-SaDrawnLog` logs every drawn instance that way;
`-SaHideModels=name1,name2` does not draw those IDE models. With a narrow `-SaFov=4` and the
positions projected onto the frame, they name an object in a few runs.

The streamed world reads its requests visible and near first (a deviation, docs/notes/streaming.ru.md,
bugs 83 and 91): a read takes up to 16 models in that order, wherever they lie in the IMG, and
both channels are serviced every step. The log line `Streaming: ...` says which streaming and
order run; `-SaStreamExeOrder` keeps the executable's CD order (with `-SaStreamExe`, the
executable's streaming as a whole). The smoke log line `Pop-in: ...` counts HD models appearing
where the camera already looked, within 50 and 100 m, and the LODs drawn within 120 m per frame.
`tools\run_streaming_routes.ps1` measures them with frame times off screen on the routes of
`tools/road_route.py` (Grove Street to the Santa Maria pier at 25 m/s, the Los Santos freeway at
45 m/s; `-SaFlythrough` with `-SaFlyRoute`, `-SaFlyAsCar` hands the camera's speed to the
streamer as the player's car) and a camera turning 360 degrees a second at Grove Street
(`-SaFlySpin=<degrees per second>`), a quick look aside at the place of bug 293 (route `look`:
`-SaFlyLook=<degrees>,<seconds away>,<period>,<start>`), both streamings; `tools/streaming_popin_probe.py` gives the
same table headless. The smoke line `LOD swaps: ...` (docs/plan-streaming.ru.md, stage 0) counts LOD <-> HD
swaps between drawn frames without a transition (the HD or the LOD drawn at once at full alpha)
within 100 m / 300 m / at any distance, those with a transition, and repeats of one entity within
1 s; the CSV profiler gets `SaUnreal/LodSwapsInstant` per frame and the timer
`SaUnreal/SyncReadWait`. With the generous streaming every entity fades by itself (a deviation,
docs/plan-streaming.ru.md stage 1): an HD model fades in over its LOD even when another entity of
its model is drawn already, and an entity the renderer drops while it is in view fades out over its
LOD (drawn opaque at once) instead of vanishing; `-SaLodFadeExe` keeps the executable's fade per
model (the `Streaming: ...` line says which). An entity the camera looked away from keeps its fade
for `-SaFadeHold=<seconds>` (5; 0 fades it in again over its LOD when the camera looks back, bug 293,
docs/adr/0114-entity-fade-hold.ru.md). The smoke line `World pops: ...` counts entities
appearing or vanishing in view at more than half alpha in one frame, no part of a LOD swap, within
100 m / 300 m / at any distance. `-SaDriveRoute=x,y,z;...` (with `-SaVehicle=<car>`, `-SaVehicleAt=` at
the route's start, `-SaDrive`) drives the player's car along a road route with the analogue pad
and the follow camera at `-SaDriveSpeed=<m/s>` (25), a measurement harness: it slows before
bends, and a car that stands for 3 s or leaves the route by 12 m is put back on it (logged as
`Drive route: reset`); `Drive route finished` ends the smoke run two seconds later.
`tools\run_streaming_routes.ps1` runs the routes `grove-santa-maria`, `freeway`, `spin` and
`drive-<route>`, captures a CSV profile per run and reports it with
`tools/streaming_route_report.py` (frame time, frames over 16.7 / 33.3 ms, hitches over twice the
median by cause, draw calls per pass) and `tools/streaming_route_table.py` (the tables);
`-WeakPc` adds a weak-PC approximation (4 physical cores by affinity, `-corelimit=4`,
`scalability 0`), which does not emulate a weak GPU. `-SaStreamTrace` logs twice a second the LODs
drawn within 120 m of the camera, the HD entities drawn, the streaming memory, the request list,
the models deleted and the reads, and a line `near LODs a -> b` with the names whenever the near
LODs jump by more than four in one frame. The headless tool
`streaming_turn_probe <content> <Content/World> spin|drive|route ... exe|near|generous` runs the
same streamer and renderer over a turning camera, a drive through Los Santos or a road route
(`PROBE_ROUTE`, `PROBE_SPEED`) with a simulated read latency (`PROBE_MEMORY_KB` sets another
budget, `PROBE_POP_LOG=<m>` names the pop-ins nearer than that).

Antialiasing: the renderer is deferred only (ADR 0159), which has no MSAA. The method is the
graphics settings' **Anti-aliasing** (`aa`, ADR 0209). The modern menu offers DLAA (NVIDIA's
plugin and an RTX card; the default where both are there), TSR (the default elsewhere,
`kModernAa` in `GraphicsSettings.h`; its history at the output resolution,
`r.TSR.History.ScreenPercentage 100`, `-SaTsrHistory200` keeps the engine's 200 %), TAA, SMAA and
Off; `-SaGfx=aa:dlaa|tsr|taa|smaa|off`. The log says `the modern anti-aliasing default is ...` once.
A saved `aa=FXAA` loads as SMAA and a saved modern `aa=Game menu` as the default, each with a
warning. **Game menu** (`-SaGfx=aa:gamemenu`) is the Original mode's alone: the original Display menu's level, off for none and any level for SMAA, the method that
like RenderWare's multisampling smooths edges within one frame. The menu itself is the
executable's: by default SilentPatch's levels, `OFF, 2x, 4x, 8x` (a deviation, as the user plays the
original: docs/notes/seams-aa.ru.md), level n meaning `1 << (n - 1)` samples; `-SaExeAntialiasing`
gives the executable's own levels, `OFF, 1, 2, 3`, where the level is the `D3DMULTISAMPLE_TYPE`
itself (1 is off, n is n samples; RwD3D9ChangeMultiSamplingLevels 0x7F8A90). Either way a count
the device rejects steps down to the next one it accepts (`sa::MultiSampleCount`, 2, 4 or 8); the
log says which method the level gives (`Antialiasing level n (kx in the executable): F10's "Game
menu" anti-aliasing draws SMAA`). The game is per-monitor DPI aware (the exe
manifest via `bForceHighDPIInGameMode`, and Slate via `bAllowHighDPIInGameMode`): otherwise at 125%
Windows scaling it renders at 2048x1152 and that is stretched onto a 2560x1440 panel, which blurs
and widens every edge step. The manifest matters because Unreal reads the desktop size for the
fullscreen window before Slate turns DPI awareness on.

Ped shadows (docs/notes/ped-shadows.ru.md, log `LogSaPedShadows`): with the menu's effects quality
High (the default) CJ gets the real-time shadow and other peds the `shad_ped` blob; Very high gives
every ped within 15 m a real-time one. They need the materials of `tools/ue_ped_shadow_materials.py`
(run once in the main checkout, like the other `tools/ue_*.py`); without them the log says so once
and no ped shadow is drawn.

Alpha materials of draw-last models (IDE flag `drawLast` without `noZBufferWrite`) pass the alpha
test at 100/255 as CVisibilityPlugins::RenderEntity sets it, and SA then blends the passing pixels
by their alpha, which softens palm fronds and wires. A UE translucent material writes no depth,
so these instances use the masked parent `M_GtaWorld_AlphaTest`
(`tools/ue_world_blend_modes.py`). Deviation: a passing pixel is opaque instead of being blended,
and the anti-aliasing smooths the cut-out edges (the forward era's alpha to coverage, a passing
pixel covering about alpha of the MSAA samples, went with forward, ADR 0159). Alpha materials of models that are neither draw-last nor additive are drawn by the exe in
the opaque lists (CRenderer::RenderEverythingBarRoads): z writes on and alpha test 140/255
outside interiors; they use the masked parent `M_GtaWorld_AlphaTestOpaque` at 140/255 (bug 183,
the lattice of the Watts towers). Models with `noZBufferWrite` stay translucent (blended without
depth writes). The coordinator runs `tools/ue_world_blend_modes.py` once to reparent the
imported instances.

`-SaPed[=<model>]` (default `cj`, needs `-SaContentRoot=`) puts a player-controlled ped
at the level origin. `cj` is the player dressed by the ported CClothesBuilder in the new
game's clothes (vest, jeans, sneakers; fat and muscle 0): the host reads `content/clothes`
(models and texture folders), rebuilds the body and textures with `ClothesState`, and
skins it on the CPU each frame with the exe's skin matrices on a procedural mesh; as in
CPed::PreRenderAfterTest for the player model, the breast bones (301, 302), which carry much
of the shoulder's weight, first take the upper arm's matrix with half its turn about the
clavicle (CPed::ShoulderBoneRotation). Any
other name is an imported ped model (`tools/ue_ped_import.py`). Everything runs through the ported core: the PC keyboard as CPad
(W/A/S/D move — a full deflection runs, as in the game; Left Alt walks, Space sprints,
Left Shift jumps), `PlayerControl` (PlayerControlZelda, SetRealMoveAnim, sprint
energy, heading turn), `AnimManager` with the whole `ped` block of `anims/ped.glb` and
`data/animgrp.dat` (motion group 54 "player"), the animation clump, `PedPhysics` against the
level's buildings (ground, steps, slopes, walls), and `FollowCamera` (Process_FollowPed_SA,
mouse look). Left Shift jumps through the ported CTaskComplexJump (launch, glide, land) and climbs
ledges, fences and objects as the exe does (CTaskSimpleClimb, with its camera hooks). Walking off an edge or a long jump falls and gets up as in the exe
(CPedIntelligence's in-air event, CTaskSimpleFall, CTaskSimpleGetUp); fall damage is logged,
health is not ported. `-SaPedAutoWalk` holds forward and `-SaPedAutoJump`
presses jump every two seconds, for unattended captures. Import other models first with `tools/ue_ped_import.py` (`SA_PED_MODELS`, default
`player,fam1`). The camera pulls in against buildings and objects
(CameraConeCastVsWorldCollision). Placements whose model has a `data/object.dat` row are objects (621 in the Grove
level): the ped collides with them, stands on them and uproots light ones as in the exe; the
objects themselves do not move or break yet, and since CPopulation::ManageDummy's distance
and visibility tests are not ported, all of them are objects from the start. Cars (the `-SaVehicle` one, the
traffic and the scripts' cars) are in the peds' collision world: CJ stops at a parked car, stands
on its roof and is pushed by a car that drives into him through the ped's side of the exe's
collision (docs/notes/ped-vehicles.ru.md); a car's own side (knocking peds down) is not ported.
`-SaPedAt=x,y,heading[,height]` (GTA metres, degrees) starts the ped elsewhere, optionally
above the ground. In water the log has `Swim: state <old> -> <new> at z <z>, breath <air>` at each change of
CTaskSimpleSwim's state (-1 not swimming, 0 tread, 3 dive, 4 under water; scenario `swim-dive`). A car in water floats, fills and sinks (CAutomobile::ProcessBuoyancy, docs/notes/vehicle-water.ru.md): the log has `VehicleWater: the car goes under at ...` when it is submerged, and with `-SaVehicleWaterLog` one line a second while the player is in a vehicle (position, `z`, the water level, touching, submerged, drowning, engine, buoyancy constant, the player's breath and health; scenario `car-beach-sink`). For captures, `-SaPedCameraTurn=<counts>` adds mouse x counts every 1/30 s (a frame
of the exe at 30 FPS, so the turn is the same at any `-SaSimHz`) for the first 30 such frames of game time, not of real time (a step or a drawn frame takes its share; bug 208); `-SaPedCameraPitch=<counts>` does the same
for the mouse y (down is positive) and `-SaPedCameraSpin=<counts>` adds x counts all the time, and `-SaCjBindPose` draws CJ's body in its bind pose (the log lists vertices
far from their bone in that pose). `-SaPedSideCamera=<metres>` draws the picture from the ped's
right side at that distance (negative: the left) without touching the game's camera, for captures
of a pose (the aiming and firing gun: `-SaWeapons=31:150 -SaWeaponSlot=5 -SaPedAim -SaPedFire`).
Alpha-textured weapon parts other than the gunflash (the brass knuckles, the flowers) are drawn
with the ped's vertex light by `M_GtaPedVertex_AlphaTest` (masked at 20/255 with alpha to coverage,
ADR 0133); `-SaWeaponAlphaBlend` uses the translucent `M_GtaPedVertex_Alpha` instead (scenarios
`weapon-knuckles`, `weapon-knuckles-blend`, `-SaWeapons=1:1 -SaWeaponSlot=0 -SaPedSideCamera=1.2`).
The weapon in the hand chooses CJ's motion group (CPlayerPed::ProcessAnimGroups); each change logs
`Weapon anims: motion group <old> (<name>) -> <new> (<name>), weapon object <type>, <n> move clips
replaced` (scenario `weapon-anims`: `-SaPedAutoWalk -SaWeapons=5:1,22:100,31:200,35:5
-SaKeyPress=10:32:7000,12:E,...`; the bat's group differs from `player` only in the sprint clip, so
the scenario holds sprint, key 32, over the bat's two changes).
Thrown, area-effect and first-person weapons (docs/notes/projectiles.ru.md, area-effect.ru.md,
sniper-camera.ru.md) use the same switches: `-SaWeapons=16:3 -SaWeaponSlot=8 -SaPedFire` throws a
grenade while the fire button is held, `-SaWeapons=37:500 -SaWeaponSlot=7 -SaPedAim -SaPedFire`
fires the flamethrower, `-SaWeapons=34:50 -SaWeaponSlot=6 -SaPedAim` enters the sniper scope;
`-SaSniperZoomIn` / `-SaSniperZoomOut` hold the zoom key there. The log category is
`LogSaWeaponEffects` (`Weapons: GRENADE thrown`, `Weapons: FX flamethrower starts`,
`Camera: player weapon mode 7`, `Camera: first-person zoom FOV …`, logged at every multiple of 5 and
once at the clamped ends 15 (3 for the camera) and 70).
`-SaPedAimAtPed` (with `-SaPedAim`) turns the aim camera onto the nearest living ambient ped within
30 m (with a weapon aimed by the arm, standing, only a ped inside the gun task's arc around the
ped's heading, 115 degrees left and 130 right: the standing player does not turn to the aim camera
with such a weapon, and shots at a ped behind leave the idle hand), as a mouse would, correcting for the crosshair by the last shot's line (checks only; logs
`Aim at ped: ped <id> …` for each new target and the remaining error once a second). Scenarios
`shoot-passer-by` (pistol at the population in Pershing Square) and `punch-passer-by` (fists on the
test ped with the population on) expect the kill and the blood (`LogSaBlood`: `Blood: bullet at …`,
`Blood: melee at …`, `Blood: pool under ambient ped <id> … is down`; docs/notes/blood.ru.md).
`-SaPedWalkToBody` (checks only): once a shot ped's pool has grown for half a second the player stops
shooting and walks across the body to a point 3 m beyond it (`LogSaBodies`: `Walk to body: …` once a
second, `Footprints: the player stepped in the pool …`, `Footprints: player left a bloody … footprint`);
scenario `bloody-footprints`. `-SaPedAimAtDriver` (checks only, with `-SaPedAim`) aims at the head of
the nearest living traffic driver instead (`Aim at driver: traffic car <id> …`); scenario
`shoot-driver` shoots the driver of a test car (`-SaCarJackCarAt=…,simple,0.05`) and expects
`Occupant shot: …`, `Occupant death: …` (docs/notes/vehicle-occupant-shot.ru.md).
`-SaPedStopAtDeadDriver` (checks only) lets go of `-SaPedAim` / `-SaPedFire` for the rest of the run once a
shot traffic driver is dead in the seat (`Controls: -SaPedStopAtDeadDriver lets go …`); scenario
`dead-driver-jacked` kills a parked car's driver with a headshot, pulls the body out with `-SaKeyPress=50:F`
and expects `Car jack: population ped … was killed in the seat …` and a body without collision (bug 200).
`-SaPedAimAtHead` (checks only, with `-SaPedAimAtPed`) aims at the head bone instead of the chest.
With `-SaPedAimAtPed` or `-SaPedAimAtDriver`, `-SaPedFire` holds the fire button only while the aim is on
a target (both errors under 0.01 rad and the crosshair's offset known), as a player aims before firing: a shot
into the air before the camera has turned makes the peds around flee (`CEventGunShot`) before one is hit.
`shoot-passer-by` and `bloody-footprints` start facing south (`-SaPedAt=1480,-1700,180`), towards the
population of Pershing Square, so the pistol's arc reaches it.
In a first-person weapon camera the same switches steer the scope (`CCam::Process_M16_1stPerson`'s
mouse formula). The sniper rifle fires from the scope through `CWeapon::FireSniper` and
`CBulletInfo` (`LogSaSniper`: `Sniper: shot from …`, `Sniper: the bullet's line … meets entity …`,
`Sniper: the bullet hits ped …`; docs/notes/sniper-shot.ru.md); scenario `sniper-driver` kills a
test car's driver with a head shot. The ped under the mouse aim (`LogSaMouseTarget`:
`Mouse target: ped …`) gets the health triangle (docs/notes/mouse-target.ru.md); scenario
`mouse-target`. `-SaSpeedFx=<speed>` forces CPostEffects::SpeedFX's manual speed every frame
(`LogSaSpeedFx`: `SpeedFX: <n> copies`; needs `M_GtaSpeedFx` from `tools/ue_speedfx_material.py`;
docs/notes/speed-fx.ru.md); scenario `speed-fx`.
The sky beyond the gradient (CClouds::Render: moon with its phase, night stars, low clouds, rainbow, shooting
star; the cloud bottoms over a high camera; the volumetric clouds above 220 m) and the birds (CBirds) run with
the weather (docs/notes/sky.ru.md); `-SaNoSky` switches all off, `-SaNoBirds` and `-SaNoVolumetricClouds` the
two parts, `-SaMoonNoPhases` draws the full moon of the PC executable without SilentPatch, `-SaSkyLog` logs
(`LogSaSky`) every 2 s `Sky: <hh:mm> moon <n>, stars <n>, low clouds <n>, rainbow <n>, streak <n>, bottom puffs
<n>, layer quads <n>, volumetric vertices <n>, birds <n> (distance to water <m>)`. Uses `M_GtaCorona` and
`M_GtaFx_Alpha`; no new Content script. Scenarios `sky-night`, `sky-birds-beach`.
The visible weather (rain streaks, splashes, rain haze, sandstorm dust, rain grain, heat haze, SF moving
fog, wet-road corona reflections) and the procedural grass run with the weather (docs/notes/weather-fx.ru.md,
plants.ru.md); `-SaNoWeatherFx` and `-SaNoPlants` switch them off, `-SaWeatherFxLog` logs (`LogSaWeatherFx`)
`Weather FX: <n> streak lines, <n> fog quads, grain <a>, heat haze <n> quads …`, `Weather FX: AddRain added
<n> particles` and `Plants: <n> triangles, <n> plants near …`. The grain and heat haze need `M_GtaWeatherPost`
(`tools/ue_weather_materials.py`). Rain streaks are height / 480 pixels wide (ADR 0194;
`-SaRainStreaksExeWidth`: one pixel as the executable, `-SaRainStreakPixels=<n>`: a fixed width) and drawn
over the finished frame after the upscaler (`-SaRainStreaksInScene`: in the scene under TSR, as before); with
`-SaWeatherFxLog` a line `Weather FX: rain … (frame …), streak strength …` every 60 frames of 30 FPS. The last `-SaWeather=N` on the command line counts (a scenario's overrides
the common one). Scenarios `weather-rain`, `weather-fog-sf`, `weather-sandstorm`, `weather-heat-haze`, `plants-grass`.
The grass is drawn further than in the executable by default (a deviation, docs/notes/plants.ru.md, the
graphics option `grass` "Far": full to 150 m, gone at 170 m, triangles within 190 m, a pool of 2048, each new
triangle fading in over 16 frames, fewer plants beyond 60 m, each fading by its own distance; ADR 0026, 0168); `-SaPlantsExe` restores the executable's 60/80/100 m and 256
triangles drawn at once, `-SaPlantsFar=<m>`, `-SaPlantsPool=<n>` and `-SaPlantsThin=<m>` change the distance
(triangles within it + 40 m), the pool and where the thinning starts (0: none). `-SaPlantsPopLog` logs every
300 steps `Plants pop: <n> triangles appeared (mean <d> m away, <n> inside the full-alpha distance), <n> at half their alpha or more (<n> in view); pool most
<n> of <n>, full in <n> of <n> steps.`: a triangle first drawn at half its plants.dat alpha or more popped in.
With it, `Plants seen: <n> plants in view a step (alpha-weighted), mean <d> m, 90 % within <d> m, 99 % within <d> m;
per 10 m ring: ...` measures how far the drawn grass is seen: the plants of every bucket inside the drawn camera's
frustum, each weighted by its alpha (bug 195). The plants of triangles outside the view are not generated
(`CPlantMgr::Render`'s `IsSphereVisible`): the drawn camera's frustum widened by `-SaPlantsCullMargin=<deg>` (25) a
side; `-SaPlantsNoCull` draws every triangle near the camera, as before. The plants are built and uploaded once per
30 FPS frame, as the executable draws them (ADR 0169); `-SaPlantsEveryStep` builds them at every simulation step.
`USaImmediateMeshComponent` (the grass, the weather mesh) writes a section that fits its GPU buffers into them in
place; `-SaImmediateMeshRecreate` makes new buffers of the exact size at every update, as before.
The plant buckets share one bounds box and draw in a fixed order (bug 312); `-SaPlantsSortByDistance` sorts each by
its own box as before, and `-SaPlantsOrderLog` logs every 300 frames how often the buckets' sort order changed.
`tools\port_ab_frames.ps1 -Burst N [-Region x0,y0,x1,y1]` takes bursts of both sides and measures their flicker.
Plant patches farther than `-SaPlantsNear=<m>` (30) are regenerated and uploaded one bucket of
`-SaPlantsFarEvery=<n>` (4) a step, the near ones (and those fading in) every step (a deviation, docs/notes/plants.ru.md);
`-SaPlantsFarEvery=0` regenerates every patch every step. The heat haze samples the scene colour directly when its
pass writes the back buffer and copies the frame only in place; `-SaHeatHazeScale=<0.125..1>` makes that copy
smaller (a deviation, docs/notes/weather-fx.ru.md).
Traffic cars fade in after their creation and out before their removal (docs/notes/car-fade.ru.md); by default the
fade shows at every distance and the occupants take their car's alpha (deviations); `-SaCarFadeExe` is the
executable's (the fade only beyond the high-detail distance of ~99 m, occupants opaque). A car created out of view (the
38-45 m ring, mostly behind the player) is drawn whole within that distance, as the executable draws it, so a look back
shows no half-transparent car (bug 336); `-SaCarFadeOutOfView` fades it at every distance too, as before. `-SaCaptureCarFade`
photographs the first car that starts fading in in view at each alpha it is drawn with
(`<capture name>_carfade_NN.png`, `Traffic: fade capture NN: car <n> drawn at alpha <a>, <d> m from the camera.`). `LogSaTraffic` says `Traffic: car <n> starts fading in <d> m
from the camera, in view|out of view.`, the smoke log `Traffic fade: ...`. Scenario `traffic-fade`. `python tools/frame_flicker.py <Screenshots folder> <capture name> [--region x0,y0,x1,y1]` measures
flicker in a `-SaCaptureBurst` series from a fixed `-SaCaptureEye`/`-SaCaptureLookAt` (pixels changing and
flipping back between frames, a heat map); `-SaCaptureEyeStep=dx,dy,dz` moves that eye and the point looked
at by the step (GTA metres) more for each burst frame, a slow pan for the shimmer of minified textures. `-SaWeatherFxSameSort` (diagnostic) gives the weather's streaks and
fog the grass's translucency sort priority again (they are drawn over it, as in the executable).
A fatal hit that takes a body part off logs `Body part: ambient ped <id> loses node <n> (head removed
<0|1>)` or `Body part: ped <id> in car <car> loses node …`; a headless ped bleeds from the neck
(`Blood: headless at …`) until it is dead. Scenarios `headshot-driver` (Desert Eagle) and
`headshot-ped` (shotgun) (docs/notes/headshot.ru.md). `-SaBodyLog` (checks only) writes twice a second
where each dead ambient ped's body is (`Body: ped <id> at …, speed …, standing <0|1> on <entity>,
collision <0|1>`); `-SaTestPedAt=x,y,heading,z` puts the test ped at that height (a car's roof). `-SaTestPedAfter=ms` holds it back until that
CTimer time (a script's CLEAR_AREA at the start would remove it). When that time comes and no ped mesh has
finished reading, the game waits for one being read, so the test ped stands there at the same game time
however busy the disk is (several games at once).
The melee log (`LogSaFight`) writes `Fight: pad command <c> (target button <t>), fight task <0|1>` for
each fire (1) or enter (4) edge, `Fight: task starts, …, pad command <c> …` and `Fight: attack combo
<s> move <m>, clip <a> of group <g>, <n> ped targets in reach list` for each new attack; scenarios
`fight-kick` (target button and enter, as the executable's kick command 12) and `fight-air` (no peds).
With `-SaAudioLog` every melee sound handed to the sound manager is logged as `Audio: melee event
0x<e> on a ped|an entity, slot <s> sound <n>, volume <v> dB: playing|refused by the sound manager`
(bug 268: the ground kick is event 0x40, sound 82 of slot 5); scenario `ground-kick`.

The keyboard and mouse reach the game through the executable's action table
(CControllerConfigManager, docs/notes/controls.ru.md): its default keys and mouse buttons, then the
key table of the player's `sa_unreal.set` (the log line `Controls:` names the source and the main
bindings). `-SaControlsDefault` ignores the file's table. `-SaKeyPress=s:key[:ms][,...]` holds a key
from `s` seconds of host time for `ms` milliseconds (100 by default) for unattended checks; `key` is
a character (`E`, `F`), an RsKeyCodes number (`1045` is Enter) or `LMB`, `MMB`, `RMB`, `WHEELUP`,
`WHEELDOWN`. `tools
un_plus_c.ps1 -Name <log> -Keys <-SaKeyPress list> [-Extra <options>]` runs the
packaged game off screen with the Desert Eagle aimed and prints the shots (`Weapons: shot time=`) and
crouch transitions from the log: the "+C" check through the real keys (docs/notes/duck.ru.md).
Enter (F) on foot takes the car EvaluateCarPosition scores best within 10 m among the
`-SaVehicle` car, the scripts' parked cars and the traffic's cars; the log says `<model> is the
player's vehicle.` when that changes the car, and `Car task 1` when the walk to the door starts.
`-SaSeatLog` writes once a second while the player drives a car (`Seat: speed ..., the drawn driver at
x, y, z in the drawn car (seat ...)`): where the drawn ped sits in the drawn car's frame, which
CPed::SetPedPositionInCar keeps at the mirrored front seat at any speed (docs/notes/vehicle-ingame.ru.md).
Leaving a car by its speed logs `Car exit: trying / leave task / get out / jump out at <v> m/s`,
`out of the car at ...` and `getting up` (docs/notes/leave-car.ru.md). `-SaLeaveCarLog` writes a line for
every drawn frame from the exit button until ten frames after CJ is up (`Leave car frame: ... task <n> in
<0|1> ped x, y, z ... local ... clips <anim>:<blend>/<delta>@<time>...`). `-SaEnterCarLog` writes the same lines (`Enter car frame: ...`, with `root x, y, z`: BONE_ROOT in
the drawn car's frame) from the align until about 120 frames after CJ sits, cars and bikes (bugs 271, 272;
docs/notes/car-line-up.ru.md). `-SaVehicleDoorOpen` opens both front doors of the `-SaVehicle` car
(`... the front doors are open.`); entering then logs `Car task: door <n> is already open`. A frame series of
one scenario: `tools\capture_scenario_series.ps1 -Package <package> -Scenario <name> -Every 0.033 -Seconds <s>`. An unattended exit at a speed:
`-SaDrive -SaVehicleAt=1450,-2493,270,14 -SaVehiclePushAt=10,<v per step> -SaKeyPress=10.3:F:8000`
(the LS airport runway). `-SaVehicleUpsideDown` turns the `-SaVehicle` car onto its roof where it is placed
(`Vehicle <name> turned onto its roof at ...`): F then crawls out of it (`Car exit: the car is upside down
(up.z ...); crawl out.`, CAR_crawloutRHS, bug 193; docs/notes/car-line-up.ru.md). The walk to a door the car
itself blocks logs `Car door walk: route round the car to door <n>, <k> points.` and `Car door walk: straight
to the door from ...` (bug 35).
A shot tyre logs `Tyres: <model> piece <13..16> burst wheel <n>` (`LogSaVehicleTyres`,
docs/notes/car-tyres.ru.md).
`-SaBmxPedalsLog` writes each step of a bicycle (bmx, bike, mtbike) its crank and pedal angles and the
chainset frame's forward axis (`LogSaBmxPedals`: `BMX pedals <model>: crank ..., pedal +0x824 ...,
+0x828 ..., pedals 2, chainset forward (...), speed ...`; docs/notes/bmx-pedals.ru.md).
player's vehicle.` when that changes the car, and `Car task 1` when the walk to the door starts. CJ runs
to the door under the ported CTaskSimpleGoToPoint (sprint with the sprint key); `-SaCarDoorWalkLog` writes
CJ's position, heading, desired heading, move state and blend ratio and the door each step of the walk
(`Car door walk: step ...`). When the car's own spheres are in the way, the exe's route round the car is
not ported: the log says `Car door walk: the car is in the way ...` and CJ goes straight.
A traffic car is taken with its occupants: the door comes from CCarEnterExit::GetNearestCarDoor, the
driver (or passenger 0 at the right door) is pulled out and flees, the other passengers decide whether to
get out (log category `LogSaCarJack`, lines `Car jack: ...`; docs/notes/carjack.ru.md).
`-SaCarJackCarAt=x,y,heading[,simple]` parks one traffic car with its crew there once a civilian car model
(not a law enforcement one) and the collision are in, for unattended checks; `simple` keeps it on rails (STATUS_SIMPLE, standing like a traffic
car at a light). While CJ walks to the door or opens it, the movement keys pointing away from his way (or from
the car at the door) and, once the door opens, the fire key break off entering as in
CCarEnterExit::IsPlayerToQuitCarEnter (log `Car task quit (...)`).
A script car's peds are jacked the same way (bug 309): `-SaScriptJackCarAt=ms:x,y,heading[,passenger]` (with
the scripts running) makes at that CTimer time a mission GREENWOO with a BALLAS1 driver and, with `passenger`,
a BALLAS2 in seat 0, on the ground at x, y (log `Scripts: -SaScriptJackCarAt: ...`; scenarios
`carjack-script-left` and `carjack-script-right`). With `,passenger,driveby` the passenger gets INTRO1's
Ballas set-up (`GIVE_WEAPON_TO_CHAR 28 30000`, `SET_CHAR_ACCURACY 25`) and `TASK_DRIVE_BY` at the player
(bug 319; scenario `script-driveby-player`, log `LogSaBulletTraces` for the shot traces).

`-SaPickupAt=type,model,x,y,z[,ammo]` (several separated by `;`; GTA metres, `z` of -100 or lower is the
ground) creates pickups at start through the ported CPickups (docs/notes/pickups.ru.md): for example
`-SaPickupAt=2,1240,2495,-1668,-100;3,355,2497,-1668,-100,60` puts a health pickup and an AK-47 with 60
rounds on Grove Street. The log lines `Pickups:` report the objects drawn and what was collected.

The follow cameras (on foot, aiming, in a car) run once per drawn frame with that frame's time
step and mouse, on the target where the frame draws it, as `CGame::Process` runs `CCamera::Process`
each frame (docs/notes/frame-camera.ru.md); the 30 Hz steps read the view the last frame left.
Above 50 FPS the executable divides the turn behind the target (without mouse look) by 1 instead of
the time step (0x52381D, 0x524FD7), so at 450 FPS the car camera swings back behind a turning car far
slower than at 30 FPS (bug 47). By default the port divides by the frame's time step at any rate, as
HighFpsFixes' `followCameraRate` does (a deviation: the camera of the executable at 30 FPS);
`-SaCameraFollowRateExe` keeps the executable's divisor (`-SaCameraFollowRateFix` is now the default
and ignored). The test `follow_car_frame_rate` prints the camera's lag behind a turning car at 30 and
450 FPS with and without it. `-SaCameraWallCheck` (a check, bug 12) casts a line of sight from the
player's vehicle to the drawn camera every car camera frame and logs every 300 frames how many had
a wall between them (`Camera wall check: N frames, M behind a wall (L of K looking behind or aside),
deepest D m past it; J from the camera's look-at.`, J counting the same line from the camera's own
look-at, and a `deepest frame` line with the hit, the cast fraction and the col vars row); the
scenario `train-tunnel-camera` runs it in the tunnel of train track 0. A camera a few centimetres
past a low ceiling is the executable's: the cone cast (0x41B000) never goes below the row's
minimum fraction.
The smoothing of the camera's
target (0x5274B3, always on while aiming) is skipped by the executable below a time step of 0.2 and
divides its speed by max(1, step), so above 50 FPS it lags a moving ped and, with frame times around
4 ms, switches on and off from frame to frame; `-SaSmoothAimStrafe` runs it at any step, dividing by
the step itself (a deviation, the executable's formula at 50 FPS or fewer; on in `Play.cmd`). The
aim camera reads the ped's right as each frame's world would leave it (bug 49, a port error, fixed
without an option; docs/notes/frame-camera.ru.md). The camera's clock is the
executable's: each frame adds its milliseconds truncated (`CTimer::Update`), so above ~100 FPS it
falls behind real time and a camera transition lasts longer (400 ms takes ~550 ms at 360 FPS).
`-SaCameraSmoothClock` gives the camera the game clock of the drawn moment instead (a deviation,
off by default): transitions last their time at any frame rate.

An instant jump of the drawn camera is a camera cut for Unreal (bug 336, ADR 0173): the look behind
or aside and its release, `RestoreWithJumpCut`, and any drawn view that turned over 30 degrees or
moved over 20 m since the last one. On that frame the last frame's occlusion and TSR history are
ignored. `-SaNoCameraCut` turns it off (Unreal still resets past 45 degrees for occlusion, 75 degrees
or 100 m for TSR), `-SaCameraCutDegrees=<d>` and `-SaCameraCutMetres=<m>` set the thresholds,
`-SaCameraCutLog` writes `Camera cut <n> (<why>): frame <f>, turned <a> degrees, moved <m> m.`

`-SaSimHz=<n>` sets the game's fixed steps per second: 60 by default, 30 for comparisons with
the executable at its own rate, 120 or any other rate works the same way. Whenever the rate is
not 30 the executable's per-frame code (factors, random rolls, frame counters, truncated
milliseconds applied once a frame) is turned into each step's share of a 30 FPS frame, and the
scripts, pickups, audio service, stats and the interface run once per 30 FPS frame: a deliberate
deviation, docs/notes/sim-rate.ru.md. `-SaSimRateExe` keeps the executable's per-frame code at
any rate, `-SaSimRateScaled` turns the scaling on at 30 Hz too. A frame runs at most 5 steps at
30 Hz and 8 above it.

Weapon tick rate (a deliberate deviation, on by default; docs/notes/weapon-tick-rate.ru.md,
docs/adr/0223-weapon-tick-rate.ru.md): while CJ is on foot with a gun, his step (control, gun task,
`CWeapon::Update`, animation, collision) runs as sub-steps of exactly 1/`-SaWeaponTickHz=<n>` s
(500 by default) inside each fixed step, each with `CTimer`'s values of the executable at that
frame rate, and the aim walk (`CTaskSimpleUseGun::ControlGunMove`, `SetMoveAnim`) runs once a
frame of 1/`-SaAimMoveHz=<n>` s (100) with SA-MP 0.3.7's step of three times the time step.
Rates are whole milliseconds a frame (100, 125, 200, 250, 500, 1000; others go to the nearest),
the aim walk's frame holds whole sub-steps, and a rate under `-SaSimHz` turns the sub-steps off.
`-SaAimMoveSamp=0` uses the stock `ControlGunMove` step (the executable cannot aim-walk above
~35 FPS), `-SaWeaponTickExe` switches the deviation off (one ped step per fixed step), and
`-SaWeaponTickLog` writes once a game second (`LogSaWeaponTick`) `Weapon tick cost: <sub-steps|fixed
step>, <n> steps, <n> ped steps (<a step>), <ms> ms a ped step, <ms> ms a step, <ms> ms a second.`
Scenario `weapon-tick-strafe`.

`-SaLatencyProbe=<walk|run|sprint|mouse|aim>` gives that key or a mouse move at known times
(`-SaLatencyProbeSettle=<ms>` 6000, `-SaLatencyProbePeriod=<ms>` 3007, `-SaLatencyProbeCount=<n>`
8, `-SaLatencyProbeCounts=<mouse counts>` 40) and logs (`LogSaLatency`) how many drawn frames
and milliseconds pass until the drawn ped and camera first change; `-SaLatencyProbeExit` quits
after the last one. `tools\measure_input_latency.ps1 [-Kinds ...] [-MaxFps n]` runs it off screen.

`-SaInputLatencyLog` logs (`LogSaInputLatency`) input-to-present time per frame through the engine's latency
markers (docs/adr/0171-input-latency.ru.md): input->present p50/p99/max over the mouse moves read, in which frame
the game mode read each move (+0 is this frame's), sample->present, frame time, the message pump's length and raw
mouse moves a frame, every `-SaInputLatencyEvery=<frames>` (2000) and at the end of play, leaving out the first
`-SaInputLatencySkip=<s>` (20). Off screen there is no mouse: `-SaInputLatencyInject=<frames>` (11 off screen, 0
with a window) gives the player controller a one-count move right after the pump. `-SaRawMouseLoad=<Hz>` gives
Slate that many raw moves a second one by one (Unreal's game-thread raw input of a fast mouse) and logs their cost.
`tools\measure_frame_latency.ps1 [-Cases off,60,144,240] [-Extra ...]` runs it off screen. The game mode reads input
after the player controller's tick (`-SaInputBeforeController`: the engine's unordered ticks, a frame late); raw
mouse input is read on Unreal's worker thread (`WindowsApplication.UseWorkerThreadForRawInput`;
`-SaRawInputOnGameThread`: on the game thread).

A change of the camera mode (aiming with the right mouse button, entering or leaving a car) flies
the view to the new mode through the ported CCamera::StartTransition and the blend of
CCamera::Process (docs/notes/camera-transition.ru.md). `-SaCameraNoTransition` shows the new mode
at once, as the port did before, for comparison. `-SaCameraBetaLog` logs every drawn frame of the ped camera (`Camera beta: t=... mode ... beta ... ped heading ...`), to see where and when the camera turns. For unattended checks
`-SaCameraAimToggle=<ms>` holds the aim button every other period of that length; the log lines
`Camera transition: 4 -> 53 at ... ms, 400 ms (0.00/1.00), look-at 350 ms.` and
`Camera transition: finished at ... ms.` report each flight. The headless comparison with the
executable needs `-DSA_CAMERA_TRANSITION_EXE=<gta_sa.exe>` (test
`camera_transition_executable_comparison`); `tools/mutation_check.py` with
`tests/data/camera_transition_mutations.json` breaks the port on purpose and reports what the
comparison notices.

A reload plays the sounds of CAEWeaponAudioEntity::WeaponReload at the reload clip's sound times
(docs/notes/weapons.ru.md); each writes `Weapons: reload sound 0x92 of <weapon>: bank slot 5 sound
31 at <n> dB requested.` (0x93 for the second sound). The scenario `gun-reload` fires an AK-47 clip
empty and expects both lines. The headless comparison needs `-DSA_WEAPON_AUDIO_EXE=<gta_sa.exe>`
(test `weapon_audio_executable_comparison`, mutations in `tests/data/weapon_audio_mutations.json`).

The flamethrower, spraycan and extinguisher play their CAEWeaponAudioEntity loops while they fire,
and the flamethrower its idle gas loop while it is held on foot (docs/notes/area-effect.ru.md);
with `-SaAudioLog` the loop writes `Audio: flamethrower idle gas loop starts.` / `stops.`. The
headless comparison is `area_weapon_audio_executable_comparison` (same `-DSA_WEAPON_AUDIO_EXE`,
mutations in `tests/data/area_weapon_audio_mutations.json`).

Without `-SaCamera`, a windowed run has a free camera: mouse look, WASD, Q/E
down/up, Shift faster. `-SaFlythrough=60` instead flies a fixed route for 60 s
(two loops around the level origin, out to 600 m and back) and then exits.
`-SaPerf=<name>` records every frame and writes
`Saved/Perf/<name>.json` in the packaged game folder: frame, game, render and
RHI thread and GPU times, draw calls, peak RAM, as p50/p95/p99/p99.9/max for
the whole run (cold) and after `-SaPerfWarmup=` seconds (warm, default 5). The
log line `Perf <name>` repeats the frame-time summary. The first run right after
packaging is slower while packaging processes finish; compare alternating runs.

`-SaProfileSystems[=grass,haze,...]` measures the frame's cost per system (bug 154): exclusive game thread time of
streaming, HLOD, grass, haze, weather, stencil and ped shadows, coronas, peds, traffic, water, sky, scripts and audio
(the audio entities, `CAudioEngine::Service` and the mix hand-over on the game thread; bug 275), and `hud` (the
interface's canvas items: built every frame, not submitted while hidden; ADR 0170),
and, after `-SaProfileSystemsWarmup=` seconds (8), windows of `-SaProfileSystemsWindow=` seconds (1.5) that hide
one drawable system in turn between windows with everything drawn; the drop of the frame, render thread and GPU
medians against the neighbouring windows is that system's whole cost. Only drawing is hidden; the simulation runs
on (HLOD hidden leaves its cells' entities missing). At the end of the run (`-SaBootstrapSmokeSeconds`,
`-SaFlythrough`) it logs one `Systems <system>: game thread mean … ms, p99 … ms; hidden in <n> windows: frame -… ms,
render thread -… ms, GPU -… ms.` line per system and writes `Saved/Perf/<-SaPerf name or systems>-systems.json`.
`-SaProfileSystemsNoToggle` keeps only the game thread scopes. Scenarios `profile-systems-park` (Glen Park, grass,
heat haze weather) and `profile-systems-fly` (the default flythrough).

`-SaConsoleAt=<s>:<command>[;<s>:<command>...]` (bug 254, `docs/notes/frame-budget.ru.md`) runs console commands
at the given seconds of drawn frames since the start, for unattended measurements (`ProfileGPU`, `stat` dumps, a
cvar switched mid-run): quote the value when a command has spaces, `-SaConsoleAt="40:ProfileGPU;45:r.X 0"`.
`tools\run_frame_profile.ps1 -Insights` and `tools\perf_routes.ps1 -Insights` add an Unreal Insights trace
and per-thread timer statistics (`tools\insights_export.ps1` exports them from any `.utrace`; UnrealInsights needs
`-nullrhi` to export without its UI). The statistics' thread filter lets GPU timers through: for one thread's own
time, export its timing events and read them as a call tree with `tools/insights_tree.py` (ADR 0165).

World preload (bug 280, `docs/notes/frame-physics-pools.ru.md`): with the front end the world's meshes and far
proxies load from the title screen on, and the loading screen after the menu holds a full splash until they are
in (`Preload: … loaded in … s; process memory …` in the log); CStreaming still requests and deletes models as
before, its reads just find them loaded. `-SaNoPreload` turns it off; `-SaPreload` preloads and waits at start in a
run without the front end (measurements).

Loading warm-up (`docs/notes/loading-warmup.ru.md`): after the main menu the loading screen's chunks follow the
warm-up's progress (the world preload, then the PSO compiles; the bar shows it, splashes change every 5 s as in the
exe) and the game's first frame comes when it is done, at most `-SaLoadingWarmupMax=<s>` (120) seconds later
(`Loading warm-up: …` lines with the measured times). `-SaNoLoadingWarmup` queues every chunk at once as before
(the screen then holds a full splash for the preload only). `-SaWarmupLog[=<s>]` logs one line a second for `<s>`
(360) seconds from the game's first frame: frames, mean and longest frame, game, render, RHI and GPU times, the
preload, async packages, PSO compiles and the host's streaming; `tools\run_warmup.ps1` runs it off screen with
Play.cmd's options and a save loaded from the menu, `tools/warmup_report.py` sums it into minute windows.

`-SaPedFarPoseRate=<n>` (deviation, off by default; bug 280) poses the bones of ambient peds farther than
`-SaPedFarPoseDistance=<m>` (50) from the camera on every n-th drawn frame only (staggered by ped id); their
position and heading follow every frame and the game's state is untouched (Unreal's update rate optimisation).

`-SaHitchLog[=<ms>]` (bugs 20, 168; `docs/notes/frame-hitches.ru.md`) logs every drawn frame longer than `<ms>`
(8 by default) as `Hitch at <s> s: frame … ms (game thread …, render thread …, GPU …), steps …, components …, gc …
(… ms), async packages …, textures wanting …; <system> <ms>, …, other game thread … ms.` with the systems' exclusive
game thread times of that frame (the `-SaProfileSystems` scopes, on while it runs; no windows are hidden), and writes
every such frame to `Saved/Perf/<-SaPerf name or hitches>-hitches.csv`. Render thread and GPU are the latest
completed values (up to a frame behind). `-SaHitchLogWarmup=<s>` (0) skips the start, `-SaHitchLogMax=<n>` (200)
caps the log lines. At the end of a timed run, and when the player quits, `Hitches: <n> of <m> frames over …` names
how many hitches each system topped. Works in Play.cmd: `Play.cmd "<content>" -SaHitchLog=6`. Scenario
`hitch-log-fly`.

With `-SaHitchLog` a sampler thread also records **call stacks** of the long frames (`SaHitchStacks.cpp`;
`docs/notes/hitch-detector.ru.md`, ADR 0161): once a frame (one `OnBeginFrame` to the next) runs past
`-SaHitchStacksFrom=<ms>` (half the threshold, at least 1) it captures the stacks of the game, render, `RHIThread`
and `RHISubmissionThread` every `-SaHitchStacksEvery=<ms>` (1) until the frame ends, with the innermost
`SA_SYSTEM_SCOPE` of the game thread and the PSO precompiles in flight. A frame the log keeps keeps its samples; the
function names are resolved once at the end (from the `.pdb` beside the executable) into
`Saved/Perf/<name>-hitchstacks.json`, and `Hitches: …; stacks: …` says what sampling cost (captures, µs mean and
max per capture, each capture suspends one thread). The CSV gains `pso_precompiles,stack_samples`.
`-SaHitchLogNoStacks` turns the sampler off. `python tools\hitch_report.py <json or folder> [--stacks N]` ranks
the causes: per sampled moment the thread that held the frame (the game thread, else the render thread it waits
for, else the RHI threads, else the GPU), its category (PSO compile, shader creation, GC, async loading, texture
streaming, component registration, memory, GPU resource creation, port code, engine) and function, with the port's
function it came from; per cause hitches, total and worst frame ms. `tools\hitch_route.ps1 -Game <exe> -Route
flight [-Ms 12] [-Stacks 2]` runs a `perf_routes.ps1` route off screen with the log at 12 ms and prints that report
(`build\perf-routes\hitch\hitch-<route>-report.md`). Route `sfdrive` (bug 335): CJ drives a Premier at 20 m/s
through downtown San Fierro among the ambient peds and traffic.

Bug 335 (ADR 0190): the sound banks are read on a worker thread, as CdStream reads them (`-SaAudioSyncReads`: on the game thread, as before); the effect textures load with the FX project behind the loading screen (`-SaFxLazyTextures`: on first use); the glb list of breakable models is scanned on a worker from load; the game streams no textures (`r.TextureStreaming=0` in the Windows device profile; `-dpcvars=r.TextureStreaming=1` streams). Each `tools\perf_routes.ps1` run line ends with the CPU other processes used during it (`other processes N cores (...)`): another session's compile shows as render-thread waits. `python tools\perf_routes_table.py build\perf-routes\<label> ...` prints p50/p99/p99.9/max and frames over 16.7/33.3 ms per run and per route.

**F9, the hitch mark** (bug 335, `SaHitchMark.cpp`, ADR 0175): while playing (Play.cmd, any run outside Shipping),
press F9 right after a stutter. The game writes the last 10 s to `Saved\Hitches\<date>_<time>.txt` (in the package:
`build\package-play\Windows\SaUnreal\Saved\Hitches`): every frame's time, each frame over 33 ms with the port's
system times (`SA_SYSTEM_SCOPE`) and the call stacks the sampler above took of the game, render and RHI threads
(the three most frequent per thread, with the port function they came from), where CJ, the camera and the car
were, how many ambient peds and ped models were loaded and loading, and the game's log lines of those seconds
(`LogSa*` and warnings: which peds, cars and objects were created, what streamed). Beside it `<date>_<time>.json`
in the layout `python tools\hitch_report.py <json>` reads. The log says `Hitch mark (F9): writing …` and
`Hitch mark: <path>: …`; a notice at the top of the screen names the file for six seconds. The names come from the
`.pdb` beside the exe; the first report of a run loads it (a few seconds, on a worker thread, the game runs on).
The console command `sa.HitchMark` does the same, `-SaHitchMarkAt=<s>[,<s>…]` marks at those seconds of drawn
frames (unattended checks). F9 is free in the game's controls (the defaults bind only F5 among the function keys;
F10 opens the graphics options); a player who binds F9 to an action gets both. `-SaHitchMarkMs=<ms>` (33) is the
long frame, `-SaHitchMarkFrom=<ms>` (25, at most 3/4 of the threshold) when the sampler starts capturing in a
frame. The call stacks need `-SaHitchMarkStacks`: by default the sampler does not run, because suspending
the game's threads every millisecond of a slow frame made that frame slower still and could hold a
slow run at ~24 FPS. Cost while not pressed: one row of figures per drawn frame, the `SA_SYSTEM_SCOPE`
timers and one copy per game log line.
Each long frame also says where its wall time went (bug 345, `SaFrameCpu.cpp`): the CPU time the process and its
game, render and RHI threads ran in that frame (exact cycle counts), the engine's waits (game thread, render thread,
RHI, present), garbage collection, synchronous loads and async-loading flushes, how many of the machine's cores were
busy and how many other processes held, and a verdict: the game thread ran, a thread waited, or the process was not
scheduled. The header gives the average load of the ten seconds; frame numbers match the log lines' numbers.
`-SaNoHitchMark` turns all of it off; in Shipping it is off unless `-SaHitchMark`. With `-SaHitchLog` the mark gets
the stacks of the frames the hitch log keeps (its threshold and sampling start).

Host budgets against bursts (bugs 20, 168; costs of Unreal the executable does not have, so no deviation of the
game): `-SaComponentBudgetMs=<ms>` (1.0; 0 = no limit) is the game thread time per drawn frame for new instanced
components of the streamed world; an entity whose model has no component yet waits for a later frame (LoadScene
creates everything at once). `-SaHlodCreatesPerFrame=<n>` (2; 0 = no limit) far proxy components per frame. The
smoke end logs `Component budget: … ms a frame; <n> instances waited, at most <k> at once`.

The LOD chain (`docs/notes/world-slod.ru.md`, a visual deviation, on by default): SA's LOD models are not
drawn; HD models are drawn until their LOD cell (the far proxies, from 300 m with the chain) is opaque, and
SLOD1 (500 m cells) and SLOD2 (1000 m cells) from `tools/ue_world_slod.py` replace the LOD cells farther out.
`-SaOriginalLods` draws SA's LOD models as the executable (LOD cells from 400 m, no SLODs);
`-SaSlodDistance1=<m>` (650) / `-SaSlodDistance2=<m>` (1300) and `-SaSlodBand1=<m>` (75) / `-SaSlodBand2=<m>`
(100) set where the levels fade in. The smoke end logs `LOD chain: on, <n> of <m> SLOD cells drawn, ...`.
Each HD model with an SA LOD that no LOD cell holds is logged once (`LOD chain gap: <name> (<id>) at (x, y, z)`):
without SA's LOD models nothing draws it beyond its own distance. Without them in the content, `-SaOriginalLods`
logs a warning and keeps the chain.
`tools\slod_frames.ps1` takes A/B frames and the cost of both modes in a build slot's editor (`-game`).
`tools\slod_generate_all.ps1` builds the SLOD cells of the whole map on the main checkout's `Content/` in a loop of
editor runs (12 cells each, `-SaSlodResume=1`: the cells already built are skipped, so a stopped run is continued
by running it again; it stops below 5 GB free on the drive).

`-SaInteriorAlphaTest` keeps the alpha test at 100/255 of draw-last world models in interiors too (bug 324, diagnostic): by default, as `CVisibilityPlugins::RenderEntity` (0x732B40) does while `CGame::currArea` is not 0, their alpha-tested materials take M_GtaWorld_AlphaDither there (`tools/ue_world_interior_alpha.py`: the alpha dithered against the temporal noise, with depth; without it the test stays) (`docs/notes/world-render-bugs.ru.md`, "Баг 324").

Render-state churn (bug 280, `docs/notes/frame-evenness.ru.md`; host only, the picture is the same):
`-SaHideComponentDelay=<s>` (2; 0 = at once, the former way) hides a world component none of whose instances is
drawn only after that many seconds without one (showing is immediate); `-SaHlodFadeRenderState` sends the far
proxies' fade by rebuilding the proxy, the former way (by default it goes as instance custom data).
`-SaComponentDrainMs=<ms>` (100; 0 = the budget only) drains the entities waiting for the component budget within
about that time: each frame creates at least the queue's share of it over the budget (docs/adr/0130-component-queue-drain.ru.md).
`-SaComponentQueueMax=<n>` (0 = no bound, the default since bug 280; it was 256) bounds their count: those beyond
are created over the budget in one frame. A model's blended (fading) component is made with its drawn one, inside
the budget (`-SaNoFadingPrecreate`: on its first fade, outside it). 30 drawn frames after the first `LoadScene` the
game trims memory once (`Streaming: memory trimmed after the first scene in ...`, docs/adr/0129-trim-after-first-scene.ru.md;
`-SaNoSceneTrim`: at the first garbage collection, a 45-100 ms frame a minute in). `-SaConsoleAt=<s>:sa.memtrim`
logs what `FMemory::Trim` costs at that moment (`Memory trim: ...`). The graphics screen's "Frame limit" (`t.MaxFPS`, off by default) waits on a fixed grid of frame starts with a
high-resolution timer (`-SaEngineFrameLimiter`: the engine's wait); "VSync" sets `r.VSync`; `-SaGfx=framelimit:120`. "Low latency" (`lowlatency`: Off, On, On + boost) enables
Unreal's NVIDIA Reflex plugin, which then paces the frames instead (ADR 0171); unavailable without an NVIDIA GPU.
`tools\run_play_routes.ps1 -Name <run>` measures frame evenness along walk, drive (Grove Street to downtown), spin,
cutscene and gunfight routes on D3D12 (`build\play-routes\<run>`, `tools/frame_evenness.py`: p50/p95/p99/max,
frames over 8 ms, frame-to-frame change, each long frame's cause); `-Insights` adds a trace, and
`tools/insights_waits.py` on an Insights event export shows what the other threads did during a thread's long waits.

The cost of the core streaming step (bug 280, `docs/notes/streaming-step-cost.ru.md`): every `CStreaming::Update`
fills `sa::StreamingStepProfile` (requests, preload rings, loading, IPL loads and removals, purge, and the host's
callbacks inside them), which goes to the CSV profile as `SaUnreal/StreamCore<Part>` (ms summed over the frame's
steps) with `StreamCoreTotal`, `StreamCoreScanned`, `StreamCoreEntitiesAdded`/`Removed`.
`-SaStreamStepLog=<ms>` logs each step longer than that: `Stream step <ms> ms: <part> <ms> …; requests …, next file
…, scanned …, converted …, removed …, IPLs +a -r, entities +a -r, RW objects ….`
`python tools/streaming_step_stats.py <route>.csv …` gives frame p50/p99/max, frames over 8 ms, `StepStreaming`
p99/max and each part's p99/max per profile. Headless: `PROBE_PROFILE=1 streaming_turn_probe … route … generous`
prints the same parts per step, and `PROBE_STATE_LOG=<file>` writes a digest of the streamer's state after every
step and render list, so two builds of the core can be compared step by step (`fc /b`).

Cutscene scene (bug 235, a deviation, `docs/notes/cutscene-scene.ru.md`): from a cutscene's load to CLEAR_CUTSCENE
every render list loads what it requests at once and is built again, reads block, the two budgets above are lifted
and entities draw without their time fades, so each shot is whole in its first frame (`Streaming: cutscene scene
on/off`). `-SaCutsceneStreamExe` keeps the executable's streaming during cutscenes. With `-SaCutsceneShots=` each shot
also logs `Cutscene <name> shot world: scene instant, <n> instances waiting, …`. Scenario `cutscene-scene-instant`.
Each shot also logs `Cutscene <name> shot screen: fade value <0-255> (steady|fading), area <n>, <n> drawn entities`
(bug 203: a black shot from a fade left at the fade colour or a wrong area); scenario `intro1a-story-photo` checks it
on intro1a in the story flow.

Shaders (bug 168): the game loads every material of `/Game/SaMaterials` before the loading screen and, with
`r.CreateShadersOnLoad=1`, creates shaders when a material loads instead of at its first draw (`Shader warm-up: …`);
`-SaNoShaderWarmup` skips the loading (diagnostic). The log line `Shaders: RHI …; PSO file cache …` says what the RHI
supports: D3D11 has no PSO cache. `Play.cmd` runs on D3D12 by default since bug 254 (`DefaultGraphicsRHI_DX12`;
`Play-D3D11.cmd`, written by `tools\package.ps1`, sets `SA_RHI=d3d11` for the former default; the measurement
scripts still pass `-d3d11` unless given `-Rhi d3d12`, docs/notes/frame-budget.ru.md). D3D12 runs the SM6 shaders (D3D11 the SM5 ones, ADR 0159) with Unreal's PSO precaching and the bundled PSO cache, precompiled in
the fast mode under the loading screen and in the background after it. `-logPSO` records the PSOs a D3D12 run binds,
saved at the end of the run to `Saved/CollectedPSOs`; `tools\record_pso.ps1` runs the package that way along the fly
and play paths and expands the recordings with the cook's stable shader keys into
`Build\Windows\PipelineCaches\PSO_SaUnreal_PCD3D_SM6.spc` (ignored by Git; it deletes the forward era's SM5 file),
which the next `tools\package.ps1 -Full` bundles; the package script reports `PSO cache bundled: …`.

### A branch's binary in a package without packaging

`tools\branch_package.ps1 [-Branch <branch>] [-Remove]` mirrors `build\package-play` by hard links
(no copy; `Saved` folders left out) into one of four fixed folders `build\package-branch1..4` and
copies over the game binary the branch's build slot holds (`tools\build_branch.ps1`). Off-screen
runs of a feature branch (`colour_survey.ps1 -Package`, scenarios) then use main's cooked content
with the branch's code; a branch that changes `Content/` or `Config/` needs a real package. The
folder belongs to the branch (its `branch.txt`) until `-Remove`, or until the branch is merged and
no folder is free; the script prints which folder it used. The paths are fixed because the
development game listens on TCP 1985 (Unreal Trace's control socket) and Windows Firewall asks about
every new exe path (docs/notes/network-listen.ru.md). `-Name <name>` still makes
`build\package-<name>`, a new path. `tools\check_listen.ps1 [-Package <dir>]` lists what a package's
game listens on.

### Frame time spikes (CSV profile)

`tools\run_frame_profile.ps1 -Name <name> [-Path fly|trace|play] [-Seconds 240]` runs the
packaged game off screen (2560x1440, `-RenderOffscreen`, no window, BelowNormal, no sound)
with Unreal's CSV profiler from the first frame (`-csvCaptureFrames= -csvGpuStats`; the game
mode ends the capture and waits for the file before it exits) and writes
`build\frame-profile\<name>\` (`profile.csv`, `game.log`, `report.txt`, `report.json`).
`-UseBuild` first copies this checkout's `Binaries\Win64\SaUnreal.exe` into
`build\package-trace` (the main package's paks with this checkout's binary);
`-Compare <name>` adds a before/after table; `-Extra` passes more options. The paths: `fly`
is `-SaFlythrough` over the default `-SaFlyRoute` with scripts, population and traffic
(`-SaFlyAboveGround=<m>` keeps the camera that high over the collision ground under each route
point, the route's z being where the search starts: a street-level route like a car's camera,
with the grass and peds a drive meets);
`trace` replays `-Trace <file>` rows `-From..-To` with `-SaTraceInput`; `play` is Play.cmd's
start untouched. Off-screen times differ from the fullscreen game and from one run to the
next with the machine's load: compare runs of one session, alternating.

`tools/frame_profile_report.py <profile.csv>` prints frame, game, render, RHI thread and GPU
percentiles (50/99/99.9, max), the frames with and without a 30 Hz game step, and for each
frame over the threshold (default max(3 x median, median + 4 ms), `--threshold`) the bound
thread, the engine `Exclusive/` and `GPU/` columns and the port's `SaUnreal/` scopes that
exceeded their median most. `tools/frame_profile_timeline.py <profile.csv> --window 2` prints
the same per window of seconds (FPS, mean and p99 of each thread, draw calls, the columns that
grew most over their run median), for a frame rate that drops for seconds rather than one
slow frame. `tools/frame_profile_scopes.py <profile.csv>...` gives the cost
of a traffic car and an ambient ped creation per scope (`SaProfile.h`). Diagnostic options
that keep the old paths for such comparisons: `-SaCarProceduralMeshes` (each car builds its
own procedural meshes), `-SaFadeRenderState` (a fade change rebuilds the instanced
component's render state), `-SaPlantsProceduralMesh` (the grass is a procedural mesh recreated
whenever the step's plant list changes, as before bug 152), and `-SaFadeAlpha` / `-SaFadeDither` (ADR 0162: by default a fading world model keeps its own material, which dithers the fade by a noise moving with the temporal jitter, whenever `r.AntiAliasingMethod` is temporal (TSR, TAA; DLAA and the vendor upscalers run on TSR's), and draws alpha-blended as the executable does otherwise (SMAA, FXAA, none), switching live with the `aa` option; `-SaFadeAlpha`, which the `lodfade` values Original and Per object blended add, always blends; `-SaFadeDither` always dithers. Models with an alpha-tested material dither only once `tools/ue_world_alphatest_dither.py` made their parent dither its clip, else they fade blended; the log says `World fade: dithered (...)` or `blended (...)` at each change. `toolsade_dither_bench.ps1` measures the two, CPU-bound and at render scale 200 %). A world instance the renderer leaves out of
its lists keeps its place in the component with a zero scale, so no pass draws it (bugs 79, 87,
93); `-SaHiddenInstancesKeepScale` keeps the old way, where only the fade mask hid it and the depth
prepass still wrote its depth. The `-SaCaptureBurst` log lines also list the entities drawn
together with their LOD (`N drawn with their LOD: child:fade/lod:fade`). docs/notes/frame-time.ru.md has the method and the numbers.

Interchange creates glTF material instances whose base material is plugin
content without Instanced Static Mesh usage, so cooked builds rendered world
batches with the default material (`missing usage flag InstancedStaticMeshes`).
The importer reparents imported instances to project materials in
`/Game/SaMaterials/World`: `M_GtaWorld` for opaque and `M_GtaWorld_Alpha`
(translucent) for glTF BLEND (draw-last models: `M_GtaWorld_AlphaTest`, see above), both unlit and with that usage. They keep the
glTF parameter names `BaseColorTexture` and `BaseColorFactor` and blend day
(`COLOR_0`) and night (`TEXCOORD_1/2`, written by GLB preparation) prelight
with `MPC_GtaWorld.DNBalance`. The IDE flag `disableBackfaceCulling` sets
two-sided. World textures get `TF_Default` (the World group's anisotropic filter) and, for
`mipmaps: false` hints, Unreal's mip chain (`tools/ue_world_texture_mips.py`, which also updates an
existing import; `-SaWorldMips=source` keeps single-level textures). The host sets
`r.MaxAnisotropy` from the menu's effects quality (16 above medium, else 1), as
RwTextureGtaStreamRead does (docs/notes/world-render-bugs.ru.md, bug 32). The same script covers the
peds and the other imported roots (`-SaMipRoots=/Game/A,/Game/B` limits a run). The textures the host
makes at run time (vehicles, CJ's clothes, cutscene models, weapons, pickups, script and breakable
objects, markers, water, the plants' txgrass) get a full mip chain built on the CPU when they are
made (`SaRuntimeTexture.h`, the core's `TextureMips.h`) and the World group's sampler;
`-SaRuntimeMips=off` makes them one level with their own filter again. HUD sprites and fonts keep one
level. The console command `sa.RuntimeTextureMips` logs how many each source made;
`python tools/runtime_texture_report.py` lists the call sites (docs/notes/texture-mips.ru.md).

Delete stale `Content/WorldProbe`, `Content/SaMaterials`,
`references/world-import-cache` and the GroveProbe map before reimporting with
a changed importer: existing world materials are reused, and the scene script
refuses to replace an existing map. A changed preparation profile also needs a
fresh `references/grove-world-sources` directory.

Timecycle captures from the packaged build (the timecycle reads the
user's converted content and never copies it):

```powershell
build/package-grove/Windows/SaUnreal.exe /Game/Maps/GroveProbe -RenderOffscreen -d3d11 -ResX=1280 -ResY=720 -windowed -nosound -SaBootstrapSmokeSeconds=6 -SaBootstrapCapture -SaCaptureName=Grove2200 -SaClock=22:00 -SaWeather=0 "-SaContentRoot=<converted content>"
```

Without `-SaWeather=N` the weather follows CWeather: the start weather is the
first entry of the camera region's list (`EXTRASUNNY_SMOG_LA` at Grove Street)
and the list advances once per game hour. `-SaWeather=N` behaves like a script
`ForceWeatherNow(N)`. The smoke log line reports the old and new weather, the
interpolation, region, rain and foggyness.

`-SaDNBalance=<0..1>` overrides the day/night balance. The scene script tags
the post-process volume with `SaGtaOrigin=x,y,z` (the manifest origin) so the
game mode can pass GTA camera coordinates to the timecycle. `M_GtaSky` and
`M_GtaColourFilter` read `MPC_GtaWorld`; without `-SaContentRoot` the sky and
colour filter stay black/off.

To run the timecycle tests against the stock file:

```powershell
$env:SA_TIMECYC = "<converted content>/data/timecyc.dat"; ctest --test-dir build/headless -C Release
```

## Start-up: the main menu

By default the game opens as the original does (WinMain's states 6 and 7, `CMenuManager` with
`m_bGameNotLoaded`): the world is loaded behind the front end, nothing runs, and the main menu
(Start Game, Options, Quit Game) is shown. Start Game leads to New Game, Load Game and Delete
Game. New Game starts `main.scm` (and so the intro) at once, without the question the pause
menu asks; Load Game lists the eight slots `GTASAsf1.b` .. `GTASAsf8.b` of
`Documents\SA-Unreal User Files` with their names and dates and loads the chosen one
(the slot is checked first; a slot that fails gives the original's message screen); Delete Game
deletes a slot after its question; Quit Game asks and exits. Escape goes back but never closes
the main menu. From the pause menu during a game, Start New Game and Load Game reopen the level
and start the new or loaded game directly (the exe shows no loading screen there either).

The loading screens (`CLoadingScreen`, docs/notes/loading-screen.ru.md) run as WinMain runs them:
at start-up the title (`title_pc_US`) fades in from black and the six `loadscN` splashes are
chosen at random; leaving the main menu (New Game or a load) shows the title and fades it out,
then the game's 140 loading chunks change the splash every 5 seconds (5.5 after the title) with a
fade and fill the bar from the first splash on; the last chunk fades to black. The exe draws these
frames itself and waits for the vertical blank after each, so they are shown one per refresh and
the game waits until the last one. Leaving the menu starts the loading tune
(`CAudioEngine::StartLoadingTune`, faded by the screen's frames); main.scm loads and runs its first
`CTheScripts::Process` behind the last (black) frame, so a new game's first frame is under its
`DO_FADE`; the HUD is drawn only from then on (WinMain's state 9), and frames before it that show
neither the screen nor the menu are black. `LogSaInterface` reports `Interface: the first drawn
frame is ...` and `Interface: the first game frame, fade N; before it ...`. `LogSaLoadingScreen` reports
`Loading screen: init (rand seed S), splashes ...`, `Loading screen: title fade out (...), N
chunks, M frames queued`, `Loading screen: splash N, bar P%` and `Loading screen: shown`.

- `-SaNoLoadingScreen` leaves the screens out (the menu goes straight to the game).
- `-SaLoadingScreenHz=<rate>` is the refresh the frames are shown at (by default the display's current refresh rate, 60 when unknown).

- `-SaSkipFrontend` starts the game directly, as before. So do `-SaBootstrapSmokeSeconds=`,
  `-SaLoadFile=`, `-SaNoScripts`, `-SaMenu=` and a run without `-SaContentRoot=`; every
  scenario of `tools/scenarios.json` therefore starts without the menu.
- `-SaFrontend=<what>` keeps the main menu in any of those runs and drives it, one step per
  menu frame with a drawn frame in between: `newgame` (New Game), `load:<1..8>` (Load Game, the
  slot, Yes), `quit` (Quit Game, Yes) or `menu` (leave it open).
- `-SaSaveDir=<directory>` lists, loads, deletes and writes the slots there instead of the
  user files.

User files (`SaUserFiles.h`, docs/notes/user-files.ru.md): the port keeps its settings as
`sa_unreal.set` (the format of `gta_sa.set`, under its own name) and the slots in
`Documents\SA-Unreal User Files`, not in the original game's `Documents\GTA San Andreas User Files`,
so that nothing the port saves or deletes reaches the original's files and no port file carries
the original's settings name (a deviation from `CFileMgr::SetDirMyDocuments`). The first start
creates the folder and copies the original's `GTASAsf1..8.b` into it; while the folder has no
`sa_unreal.set`, the port's own `gta_sa.set` of earlier versions is renamed to it, or else the
original's `gta_sa.set` is copied. Nothing is copied back. Every file the port writes or deletes,
including those named by `-SaSettings=`, `-SaSaveDir=`, `-SaTrace=` and the other log options, is
refused with a `LogSaUserFiles` warning when it lies in the original's user files or under a
directory that holds a `gta_sa.exe`. To take newer saves of the original, delete the folder or
copy them in.

The log category `LogSaFrontend` reports `Frontend: main menu opened`, `Frontend: new game.`,
`Frontend: loading slot <n> (<file>)` and `Frontend: skipped, ...`. Details and what is not
ported: `docs/notes/frontend-menu.ru.md`.

## HUD, radar and pause menu

With `-SaContentRoot=` the game draws the original interface on Unreal's canvas (`ASaHud`,
`FSaInterface`): CHud's on-foot block (clock, money, fist icon, health bar; armour above 1 and
breath while it refills or the ped swims, both from values the host passes), CRadar (the 3x3
map tiles around the player clipped to the disc, the north marker, the player arrow) and the
pause menu (CMenuManager). The layout is the 640x448 virtual screen stretched over the window,
as the PC game draws it whatever the widescreen setting (that only changes the 3D aspect).
Textures come from `content/ui` (fonts, hud, radar tiles, frontend backgrounds, cursor), the
character widths from `data/fonts.dat`, the text from `text/american.gxt`, and the map page's
place names and unvisited-area fog from `data/map.zon` and `data/info.zon` (CTheZones).

Escape opens the pause menu and pauses the game (CTimer's user pause): Resume (taken on the
Enter key's release, as in the exe), Start New Game (the Yes on its confirmation restarts the
level), Map, Stats, Brief, Options, Quit Game (asks, then exits). Arrow keys and Enter move and
choose, Escape goes back, the mouse hovers and clicks. The map page scrolls with the arrows or
the left button, zooms with PgUp/PgDn or the wheel (300..1100), shows the overview while Z is
held, toggles the legend with L and sets or clears the waypoint with T or the right button.
Display Setup changes radar mode, HUD, legend and the rest; the menu's save request writes them
to the port's `sa_unreal.set`, never to the original's `gta_sa.set`. `-SaMenu=<screen>` opens the menu at a screen on the first frame for captures
(41 pause menu, 5 map, 4 display setup). `-SaMenuKeys=up,down,enter,...` presses those keys in
the open menu, one per menu frame (`-SaMenu=6 -SaMenuKeys=down,enter`: Start New Game from the
pause menu, scenario `pause-newgame`); both apply to the first level only, not to the level a
new game reopens.
`-SaMenuAt=<seconds>` delays the `-SaMenu=` screen until the game clock (CTimer) passes that time
(scenario `pause-newgame-interior`: New Game from inside CJ's house with peds alive). `-SaLeakDump`
logs, after every garbage collection, the objects of a world marked as garbage that survived it
with their flags (`LogSaLeaks`, `Leak dump: ...`), to find what keeps an old world alive when a
level reopens (bug 207).

The player's death (`docs/notes/player-death.ru.md`): CGameLogic wastes CJ a step after his
`CEventDeath`, shows WASTED, fades to black after 3 s and resurrects him at the closest hospital the
scripts added (without scripts: where he died). Log category `LogSaPlayerDeath` (`Death: ...`);
scenarios `wasted-fall` (a 150 m drop, no scripts) and `wasted-hospital`.

Not ported, so their parts of the interface stay empty: weapons (only the fist icon, no ammo),
wanted level (no stars), health damage and armour pickups (full health, no armour), money
(always $00000000), missions and scripts (no contact or mission blips, no help or mission
text, no zone/vehicle names on screen), stats and briefs (their pages show only the menu),
audio (no radio preview on the audio page, radio settings have no effect),
control redefinition, the blips menu on the map page (Space) and mission packs.

## The game menu (`-SaClassicMenu` for the original's)

The port's own menu replaces the original front end (docs/notes/game-menu.ru.md, ADR 0166): tabs
Game (Resume, New Game, Load, Delete, Quit; the save menu a script opens), Map, Stats, Brief,
Controls (mouse, joypad, key and mouse-button redefinition), Audio, Display (with resolution and
window mode), Graphics (the screen below) and Language; before a game only Game and the option tabs.
It is drawn with the game's fonts and frontend art and used with the mouse (hover, click, the
"<" ">" arrows, slider drag, wheel, right button back; on the map the right button sets the
waypoint), the keyboard (arrows, Enter, Esc, Q/E or Tab for tabs, PgUp/PgDn for graphics
categories, Space apply, Backspace revert or clear a key, Delete clear) or a pad (D-pad/stick, A,
B, LB/RB, LT/RT, X, Y, Start). Options whose back end is not ported are shown disabled with the
reason and logged once (`Menu: the option <id> is shown disabled`). Settings and the key table are
saved to `SaUnrealSettings.ini` beside `sa_unreal.set` (imported from it once).

- `-SaMenu=<screen>` takes the original's screen numbers and opens the matching tab (0 stats,
  2 brief, 5 map, 3 audio, 4/27 display, 36 controls, 38 key redefinition, 28 language, 41 game,
  6/9/10/35 the game tab with that question or list, 16 the save menu).
- `-SaMenuKeys=` steps, one per menu frame: `up`, `down`, `left`, `right`, `enter`, `back`, `next`,
  `prev`, `pageup`, `pagedown`, `apply`, `revert`, `clear`; `click:<row id>` and `tab:<tab>`
  directly; `mouse:<row id>`, `mousetab:<tab>` and `rclick` through the pointer and hit testing
  (logged as `Menu: mouse click on <id> released; ...`). Row ids are in `GameMenu.cpp`.
  `hovertab:<tab>` puts the pointer over a tab without a click; `shot:<name>` saves a frame of the
  menu as it is to `Saved\Screenshots\<-SaCaptureName>_<name>.png` (`Menu: frame ... requested`).
  `tools\capture_menu_tabs.ps1 -Package <...> -Name <...> -ResX 2560 -ResY 1440 [-Wav]` takes a
  frame of every tab and the hover state (`-ForceRes` keeps sizes larger than the desktop); with
  `-Wav` it also records fast navigation to `<package>\<name>.wav` to listen to.
- `-SaClassicMenu` runs the original front end as before (`sa::ui::FrontendMenu`), with its
  `GRAPHICS: ORIGINAL / MODERN` entry; there is no graphics screen then.
- Scenarios: `game-menu-*` (frames of each page; `game-menu-mouse` and `game-menu-keys` logic).

## Debug menu (F8)

**F8** opens a small debug overlay in the game (docs/notes/debug-menu.ru.md): the time of day
(hour, ten-minute steps, presets, freezing the clock as `-SaFreezeClock`), any weather 0..22 forced
as `-SaWeather=` and released back to the cycle, "no haze" (a debug deviation: no timecycle fog
short of the far clip, no heat haze, no Unreal height fog) and teleports on foot to the map's
waypoint or a few places. Arrows choose and change, Enter applies, F8 or Esc closes; the game keeps
running and does not read its keys while the menu is open. `-SaNoDebugMenu` turns it off.

## Graphics settings: Original / Modern, the graphics screen (F10)

Not in the original game (docs/notes/graphics-settings.ru.md, ADR 0154). Every graphics option
of the port is registered once (`Source/SaGameCore/Private/GraphicsSettingsCatalog.cpp`): the
Unreal post effects (anti-aliasing method, bloom, lens flares, motion blur, sharpen, filmic tone
curve, vivid colours, vignette, film grain, chromatic aberration; docs/notes/ue-graphics.ru.md),
render scale, upscaler and frame generation (ADR 0153), frame limit and VSync, and the visual
deviations from the executable that are otherwise launch switches (detail distance, LOD fade,
traffic fade-in, grass distance, smooth sky gradients, texture debanding, smooth lights, weapon
edges, HD interface textures) plus two performance options (far city proxies, far ped animation
rate).

- **Graphics: Original** gives every look option its original value: no Unreal post effect, 100 %
  render scale, and the executable's behaviour for every visual deviation. SilentPatch fixes and
  widescreen are not graphics options and stay as they are. **Modern** uses the player's modern
  profile; switching never loses it.
- The graphics screen is the game menu's **Graphics** tab; **F10** opens the menu there. Its
  categories (Display, Quality, Upscaling & frame generation, Effects, View distance, Performance)
  are a second row of tabs (a click, or PgUp / PgDn / LT / RT), the mode and a preset (Low, Medium,
  High, Ultra, Custom; High is the default) head every category, the selected option's description
  is on the right, Apply / Revert / Defaults are buttons at the bottom right (Space / X apply,
  Backspace / Y revert). Leaving the tab with changes not applied asks first. Options marked
  "restart" (the visual deviations) take effect at the next start.
- With `-SaClassicMenu` the Options page of the original menu has a port-only entry under
  Language, `GRAPHICS: ORIGINAL` / `GRAPHICS: MODERN`: Left/Right switch (applied and saved at
  once). `-SaNoGraphicsEntry` leaves the page as the executable's table has it.
- The choice is saved in `SaUnrealGraphics.ini` in the port's user files (`mode=`, `[shared]`,
  `[modern]`; the older flat F10 file is read as the modern profile); `-SaGfxSettings=<file>`
  names another. Restart options reach their systems as switches appended to `SaCommandLine()`
  (log: `Graphics settings: ... switches ...`); a switch typed on the command line applies anyway.
- `-SaGfx=<id>:<value>,...` sets options for one run without saving (`-SaGfx=bloom:strong,aa:tsr`,
  `scale:67`, an index works too; `mode:original`, `preset:low`). `-SaGfxMenu` opens the screen at
  start (`-SaGfxMenuAt=<seconds>` that much later, once the scene is loaded; with
  `-SaCaptureHud` for a capture), `-SaGfxKeys=<keys>` presses the tab's keys one per
  menu frame after it opens (up, down, left, right, enter, back, next and prev for the categories,
  apply, revert; the game menu's other steps too).
  `-SaGfxBench[=<seconds>]` (`-SaGfxBenchRounds=`, `-SaGfxBenchWarmup=`) measures each effect's
  value against the all-off states around it and writes `Saved/SaGfxBench.txt`. Log categories
  `LogSaGraphics`, `LogSaGraphicsSettings`.

For weaker GPUs the graphics screen's Upscaling & frame generation tab has **Render scale** (`scale`: 100, 85, 77, 67, 58, 50 % via
`r.ScreenPercentage`, or Auto 60/120 FPS via dynamic resolution between 50 and 100 %),
**Upscaler** (`upscaler`: Auto = the anti-aliasing's own upscale for TSR, TAA and DLAA, TSR for
SMAA, Off and the game menu's; Spatial = TAA and a spatial upscale after it, `r.TemporalAA.Upsampling 0`;
TSR; and DLSS, FSR or XeSS when their plugin is installed) and **Frame generation** (`framegen`: vendor plugins
only, Direct3D 12). `-SaGfx=scale:67,upscaler:tsr` runs one test. The HUD and menus stay at the output
resolution. Vendor plugins are never in the repository: a developer puts one under the
git-ignored `Plugins/Vendor/` and the targets enable it (`SaVendorPlugins` in
`Source/SaUnreal.Target.cs`); such a build must not be published (docs/notes/upscalers.ru.md,
docs/adr/0153-render-scale.ru.md).

## Occluders (COcclusion, docs/notes/occlusion.ru.md)

The `occl` boxes of the level IPLs hide the map entities behind them from the renderer's lists, as
in the executable (`sa::Occlusion`, log `LogSaOcclusion`: `Occluders: 962 in the open, 33 in
interiors ...` at start); a hidden entity's instance is not drawn. On by default (it is the
executable's behaviour, docs/adr/0157-occlusion.ru.md).

- `-SaNoOcclusion` nothing is occluded (the port before COcclusion; for comparisons).
- `-SaOcclusionLog` every two seconds: the camera, the active occluders and how many entities the
  last list hid.
- `-SaInstanceOcclusion=0|1` Unreal's own per-instance occlusion of the world instances on the GPU
  (`r.InstanceCulling.OcclusionCull`, the previous frame's depth pyramid); not set by default, so
  the engine keeps it off. The per-instance frustum test (`r.CullInstances`) is always on.

The oracle: `-DSA_OCCLUSION_EXE=<gta_sa.exe>` and, for the real occl lines, `-DSA_OCCLUSION_CONTENT=<content>`;
`ctest -R occlusion`.

## Ped combat (peds that fight back)

An ambient ped the player punches answers through its decision maker (`data/decision/allowed`):
it does nothing, flees (`CTaskComplexSmartFleeEntity`) or fights (`CTaskComplexKillPedOnFoot`
with its melee task, a run to the player and a `CTaskSimpleFight` steered by
`CTaskSimpleFightingControl`), and its hits damage the player through the player's damage code.
The log category is `LogSaPedCombat` (the decision, the start of the fight, each attack and hit,
tasks that are not ported); `LogSaPedReactions` logs the response and the task.

- `-SaPlayerGroupRecruit` (checks): the nearest ambient ped within 10 m becomes the mouse target until one is in the player's group, then the target is let go; `-SaPlayerGroupKey=<forward|back>@<s>[:<held s>][,...]` holds the group keys (0.1 s by default) at those game times (docs/notes/player-group.ru.md).
- `-SaPlayerGroupAttackAt=<s>` (checks): once at that game time, with followers, the nearest living ambient ped outside the group within 30 m becomes the mouse target and the fire button counts as just pressed, which gives the group's attack order (docs/notes/player_command_attack.ru.md).
- `-SaNoPedGroupMembership` leaves the ped groups' membership as the scripts and orders set it: without it every step runs `CPedGroups::Process`'s membership (dead members and followers beyond 60 m leave, `LogSaPedGroupMembership`); `-SaAccidentLog` logs every accident a dead ambient ped reports and the nearest free one (`LogSaAccidents`), `-SaNoAccidents` reports none; `-SaSimpleCarGearLog` logs the first 40 gear changes of traffic cars on rails (`LogSaSimpleCarGear`), `-SaNoSimpleCarGear` keeps their gear (docs/notes/core-host-usage.ru.md).
- `-SaNoPoliceHeli` makes no police helicopter: without it `CHeli::UpdateHelis` asks for one at the wanted levels `CWanted::NumOfHelisRequired` gives, the host makes the police Maverick with `GenerateHeli` and flies it each step with the ported heli AI until it flies away and goes (`LogSaPoliceHelis`, docs/notes/police.ru.md).
- `-SaNoRoadBlocks` puts up no police road blocks: without it, while the player is wanted in a car, `CRoadBlocks::GenerateRoadBlocks` picks ROADBLOX.DAT nodes and the host builds each block's cars, barriers and cops (`LogSaRoadBlocks`); `-SaRoadBlockChance=<0-127>` (checks) replaces the wanted level's road block chance (docs/notes/police.ru.md).
- `-SaNoUpsideDownCarCheck` answers "upright" for every script car in `CUpsideDownCarCheck::UpdateTimers` (`IS_CAR_STUCK_ON_ROOF` stays false); without it the scripts' checked cars (`ADD_UPSIDEDOWN_CAR_CHECK`) count their time on the roof from the vehicle's real state and each change of what `IS_CAR_STUCK_ON_ROOF` answers is logged (`LogSaUpsideDownCars`). `-SaUpsideDownCarAt=ms:x,y,heading` (with the scripts running) makes a mission GREENWOO at that CTimer time, turns it onto its roof and adds it to the check (scenario `upsidedown-car-check`).
- `-SaStuckCarAt=ms:x,y,heading[,warp]` (with the scripts running) makes a mission GREENWOO with a random driver at that CTimer time and adds it to `CTheScripts::StuckCars` as `ADD_STUCK_CAR_CHECK` (2 m, 2000 ms) does, or as `ADD_STUCK_CAR_CHECK_WITH_WARP` (stuck flag, 3 nodes) with `,warp`; each change of what `IS_CAR_STUCK` answers and each warp is logged (`LogSaStuckCars`, scenario `stuck-car-check`).
- `-SaTaskRecordLog` logs every `CPedScriptedTaskRecord` as it is set, takes its task, changes stage or is flushed (`LogSaScriptTaskRecords`, scenario `script-task-records-vending`).
- `-SaNoIkLookAt` turns down every look-at request (CJ's look where the camera stick turns the view and at his aim, the ambient peds' look past the ped they step round); without it the head turns through the ported `CTaskSimpleIKLookAt` and IK chain. `-SaIkLookAtLog` logs the first 40 requests and chains; the run's end logs the counts and the largest head turn (`LogSaIkLookAt`; scenarios `ik-look-at-aim`, `ik-look-at-crowd`; docs/notes/core-host-usage.ru.md).
- `-SaTestPedDecisionMaker=<n>` gives the test ped of `-SaTestPedAt` the decision maker slot `n`
  (2 R_Norm, 3 R_Tough, 4 R_Weak) instead of its pedstats one. With `-SaPedFight` the player
  punches it: with 3 it always fights back, with 4 it always flees.
- `-SaFightAnimTrace` (checks): every step with an attack clip of the player's fight task, its
  blend, blend delta and time and the strongest other whole-body clip (`Fight anim: ...` in
  `LogSaFight`): whether something else fades the swing out. Scenario `fight-air-stance`
  (target button and F with nothing in reach, bug 256; docs/notes/melee.ru.md).

Details and what is not ported: `docs/notes/ped-combat.ru.md`.

- `-SaPhoneCall=<start s>,<stop s>` (checks): TASK_USE_MOBILE_PHONE 1 and 0 on the player at
  those seconds of the game clock (`LogSaPhone`, scenario `phone-call`, docs/notes/mobile-phone.ru.md).
- The camera weapon's photographs go to `<user files>\Gallery\galleryN.jpg` when "store photos"
  is on (`LogSaPhoto`, scenario `camera-photo`, docs/notes/photograph.ru.md).

## Peds walking round cars

A wandering ambient ped scans for the nearest car every 500 ms; a car in its way raises
`CEventPotentialWalkIntoVehicle`, and the ped walks round the car's box corner by corner
(`CTaskComplexWalkRoundCar`) before its wander goes on. The log category is `LogSaPedAvoidance`
(each walk round: the car, the corners, the side; and how it ended); the smoke log counts them
(`Peds round cars:`).

- `-SaTestCrowd=x,y,count` puts `count` (at most 60) wandering ambient peds on two rings 4 and 6 m
  round `x, y`, of the loaded ped models in turn: with `-SaVehicle=... -SaVehicleAt=x,y,...` they
  walk into a parked car (scenario `peds-round-car`); without one it is a crowd for
  `tools\run_frame_profile.ps1`.
- `-SaFxQuality=<0..3>` sets the menu's effects quality for one run (not saved): 2 High, 3 Very high,
  as FrameCapture's `fx=` in the original (ped shadow frames, docs/notes/ped-shadows.ru.md).
- `-SaShadowCaptureSeparate` renders each real-time ped shadow's capture with its own scene
  renderer, as before `bRenderInMainRenderer`, for A/B frame profiles.
- Stencil shadows of cars and of objects with a COL3 shadow mesh (lamp posts, traffic lights, some
  buildings; docs/notes/stencil-shadows.ru.md) log `LogSaStencilShadows` every 5 s (`Stencil shadows:
  fx 2, N objects and M cars in the pool, V volume vertices, alpha A ...`); `-SaNoStencilShadows`
  turns them off for an A/B frame. Scenarios: `stencil-shadows-car`, `stencil-shadows-pole`.
  The volumes' vertices and screen bounds are made in the passes' lambdas, off the render thread (ADR 0165);
  `-SaStencilShadowsSetupOnRenderThread` makes them on the render thread as before (A/B runs).
  The mask and reach passes draw straight into the soft-shadow material's targets when the view
  starts at the corner and the targets have the scene's size, and the reach pass draws only where
  the stencil counts a volume (bug 254, ADR 0195); `-SaStencilShadowScreensCopied` draws into
  scene-sized screens and copies them as before, `-SaStencilReachEverywhere` draws the reach on
  every pixel the volumes cover (A/B runs).
- The real-time ped shadow's resample, blur and gradient (bug 254, ADR 0195) run on the render
  thread (`SaPedShadowBlur.cpp`); `-SaPedShadowMaterialBlur` draws them with `M_GtaPedShadow_Blur`
  through DrawMaterialToRenderTarget as before. Diagnostics: `-SaPedShadowBlurDump` logs the
  rasters' ranges and sums of one capture (`LogSaPedShadowBlur`),
  `-SaPedShadowDiag=noblur,nocapture,nomark` skips parts of the chain to measure their cost.
- Overlapping shadows (bug 248, ADR 0168; graphics option `shadowstack`): by default a ped's shadow
  inside a stencil shadow darkens only beyond it (the volumes' screen is copied into a mask the ped
  shadow materials read); `-SaShadowsStack` darkens twice, as the executable does. Ped shadows never
  fall on cars (as `CastShadowSectorList` casts them on buildings only): the cars a ped shadow's box
  reaches are marked in the custom stencil while it does.
- Soft shadows (bug 322, ADR 0179; graphics option `softshadows`): by default the stencil shadows'
  edges are softened by `M_GtaStencilShadow_Soft` (`tools/ue_stencil_shadow_materials.py`), a
  penumbra that widens with the distance from the caster; `-SaStencilShadowsHard` keeps the
  executable's hard edges, `-SaSoftShadowPenumbra=<base m>,<m per m>,<max px at 1080>` tunes it.
  Without the material the log says so once and the edges stay hard. Shadow darkness (`shadowtone`):
  by default a ped's real-time shadow darkens no more than the stencil shadows;
  `-SaPedShadowExeDarkness` keeps the executable's darker one.
- The Modern sun (off by default; docs/notes/sun-light.ru.md, ADR 0155): `-SaSunLight` (or
  `-SaGfx=light:sun`) adds one movable directional light with cascaded shadow maps, driven by the
  timecycle, and draws the world, peds and cars with the lit copies of their materials that
  `tools/ue_lit_materials.py` makes; the stencil shadows and the ped shadows are off while it is on.
  `-SaSunShare=<0..1>` (0.4) is the lit share of the executable's colour, `-SaSunDirection=sky` takes
  the visible sun above 10 degrees instead of the stencil shadow direction, `-SaSunShadowDistance=<m>`
  (120) and `-SaSunCascades=<n>` (3) set the cascades, `-SaSunKeepExeShadows` keeps the
  executable's shadows too (diagnostic). World models with IDE flag 0x80 (the executable casts no
  shadow onto them: every street tree and palm) and the tree and palm types (0x2000, 0x4000:
  the Flint County pines) keep their unlit materials (bug 350);
  `-SaSunShadowsOnAll` gives them the lit copies too. `-SaSunRayTraced` (or `-SaGfx=light:sunrt`, the "Sun RT"
  value) traces the sun's shadows instead of the cascades on a run that can trace rays (D3D12, a DXR
  card; ADR 0180, docs/notes/ray-tracing.ru.md): it turns `r.RayTracing.Enable` on (0 otherwise),
  `-SaSunRtDistance=<m>` (300) is their reach and `-SaSunAngle=<degrees>` (0.5357) the sun's size
  for the penumbra; elsewhere the cascades and one line `ray-traced shadows need ...`.
  `LogSaSunLight` logs the options at start and every 5 s
  `Sun light: travel x y z (stencil|sky), intensity, shadow, share; N of M tracked components lit,
  ...; exe shadows off`. Scenario: `sun-light-grove`.
- `-SaReflections` (or `-SaGfx=reflections:rt`, the "RT" value of the graphics option "Reflections")
  turns on ray-traced reflections (ADR 0184, docs/notes/ray-tracing.ru.md stage 2): Lumen's
  hardware ray-traced reflections with hit lighting and without Lumen GI, on the sun's lit materials
  only, so it needs `-SaSunLight` (or `light:sun` / `light:sunrt`) and a run that can trace rays;
  otherwise one line `Reflections: ray-traced reflections are off: <why>` and nothing changes.
  Wet roads reflect by `CWeather::WetRoads` (road textures by name), cars reflect in place of their
  env map. `-SaReflectionsWet=<0..1>` sets the roads' wetness for the drawing only (a wet road at any
  weather), `-SaReflectionsNoRoads` / `-SaReflectionsNoCars` leave one of them out. With it the
  host sets `r.ReflectionMethod=1` and `r.Lumen.Reflections.MaxRoughnessToTrace=0.4` and asks for
  `r.RayTracing.Enable` (`LogSaRayTracing`: `Ray tracing: asked for reflections`); `LogSaReflections`
  logs every 5 s `Reflections: on; wet roads W (specular, roughness), N road copies, M car
  materials.` A check: `-SaGfx=light:sun,reflections:rt -SaWeather=8 -SaClock=23:00` (rain at night)
  (rain in San Fierro weather; CWeather::WetRoads grows over minutes of rain, so `-SaReflectionsWet=1`
  is the quick check, also at noon). Car glass and the water reflect too (stage 3b, ADR 0197): with
  the reflections the blended car materials take `M_GtaCarVertex_Alpha_Lit` and the water surface
  `M_GtaWater_Lit` (lit translucent copies, `tools/ue_rt_translucent_materials.py`), and the host
  sets `r.Lumen.TranslucencyReflections.FrontLayer.Enable=1`; without the copies one line
  `Reflections: ... is not cooked ...` and both keep the executable's look.
  `-SaReflectionsNoGlass` / `-SaReflectionsNoWater` leave one of them out (`-SaReflectionsNoCars`
  leaves out the glass as well). The 5 s line ends `(G of them glass); water reflects|as the
  executable`. The blended world materials (`M_GtaWorld_Alpha`) are not ported (one line).
  The glass reflects as glass by default (ADR 0198): F0 0.04 rising to about 0.9 at grazing angles,
  on the premultiplied copy `M_GtaCarVertex_Alpha_Fresnel_Lit`, so its opacity does not scale the
  reflection down; `-SaReflectionsGlassExe` gives the executable's env map strength on
  `M_GtaCarVertex_Alpha_Lit` (ADR 0197's faint look). The "asked for" line says which (`car glass
  on, glass's Fresnel`); without the Fresnel copy it falls back to the other and says so once.
  The pane is composed in linear light by default (ADR 0200): `M_GtaCarVertex_Alpha_Linear_Lit`
  samples the front-layer reflection itself and writes `encode(F decode(R) + (1 - F)
  decode(lerp(B, C, A)))`, so a bright sky reads on dark glass as on real glass (`car glass on,
  glass's Fresnel composed in linear light`). `-SaReflectionsGlassDisplay` keeps ADR 0198's
  composition in display values; without the linear copy the host falls back to it and says so
  once. `tools\glass_reflection.ps1` takes the frames and `tools/glass_reflection.py` measures the
  reflection's contribution over the glass pixels.
- `-SaLocalShadows` (or `-SaGfx=localshadows:rt`, the "RT" value of the graphics option "Street lamp
  and headlight shadows") turns the step's CPointLights list (lamps, headlights, brake lights,
  fires, explosions) into Unreal point and spot lights with hardware ray-traced shadows (ADR 0197,
  docs/notes/ray-tracing.ru.md stage 3b). Like the reflections it needs the sun and a run that can
  trace rays, else one line `Local shadows: ray-traced local lights are off: <why>`. The budget:
  `-SaLocalShadowsMax=<0..16>` lights (8), `-SaLocalShadowsRadius=<metres>` (60, at most 200: how
  near the camera a light's lit sphere must come; the nearest come first). A headlight's light,
  at the car's centre in the executable, moves `-SaLocalShadowsHeadlightOffset=<metres>` (3) ahead
  so the car does not shadow it; `-SaLocalShadowsIntensity=<scale>` scales the lights (1: the
  sun's normalisation, BaseColor x colour at full strength). `LogSaLocalShadows` logs every 5 s
  `Local shadows: on; P point and S spot lights drawn of C candidates (B beyond R m), at most M so
  far.`; `-SaLocalShadowsLog` lists the drawn lights once a second. A check:
  `-SaGfx=light:sun,localshadows:rt -SaClock=23:00` on a street with traffic.
- `-SaGlobalIllumination` (or `-SaGfx=gi:rt`, the "RT" value of the graphics option "Global
  illumination") turns on Lumen's hardware ray-traced GI and `-SaAmbientOcclusion` (`-SaGfx=ao:rt`,
  "Ambient occlusion") ray-traced AO (ADR 0196, docs/notes/ray-tracing.ru.md stage 3a): RTAO on the whole
  colour without GI, Lumen's short-range AO on the bounced light with it. Both fall on the sun's lit
  materials only, so they need `-SaSunLight` (or `light:sun` / `light:sunrt`) and a run that can trace
  rays; otherwise one line `Global illumination: GI is off: <why>` (or `ambient occlusion is off`).
  Under GI the sun's share of the colour is 0.42 and its direct light x 0.97 (the balance against the
  prelight); `-SaGiShare=<0..1>` and `-SaGiSunScale=<0..1>` override them for a calibration with
  `tools/gi_balance.py`. `LogSaGlobalIllumination` logs the choice and every variable it sets
  (`r.DynamicGlobalIlluminationMethod`, `r.Lumen.HardwareRayTracing.LightingMode` 2 with the
  reflections, the short-range AO, `r.RayTracing.AmbientOcclusion`, `r.AmbientOcclusionStaticFraction`);
  `LogSaRayTracing`: `Ray tracing: asked for GI and AO`. Frames of an option off and on:
  `tools\port_ab_frames.ps1 -Rhi d3d12 -On '-SaGfx=light:sun,gi:rt' -Off '-SaGfx=light:sun' ...` (`-On`
  adds a switch to the "on" runs only), then `python tools/gi_balance.py exe.png sun.png gi.png`.

Details and what is not ported: `docs/notes/ped-avoidance.ru.md`.

## Traffic sounds (engines and horns)

Every traffic car has its `CAEVehicleAudioEntity`: each 30 Hz step starts with its dummy engine
(idle and cruise loops from the car's dummy engine bank, ten banks resident at once) and its
horn, which the AI sounds while it slows down behind a car or a ped (not at a traffic light).
There are no options; the evidence is in the logs:

- `LogSaAudio`: `Audio: traffic car (model N) sounds its horn, pattern P.` for the first 20 honks;
  with `-SaAudioLog` the per-second line ends with `traffic N cars: engines idle I cruise C off O,
  no bank slot S, horns H (started K)`.
- `LogSaBootstrap` with the smoke summary: `Traffic audio: K AI horns started, traffic ...`.
- `LogSaTraffic`: once, that a driver's complaint (`CTX_GLOBAL_BLOCKED`) is not spoken.

The oracle of the core: configure with
`"-DSA_TRAFFIC_AUDIO_EXE=%SA_GAME_DIR%/gta_sa.exe"` and run the test
`traffic_audio_executable_comparison`. Details: `docs/notes/traffic-audio.ru.md`.

## Thrown off a bike

A collision of the player's bike runs `CBike::VehicleDamage` (its health, the side stand, the
burning flag) and `CBike::DamageKnockOffRider`; turning too fast or rolling back too fast throws
the rider off in `CBike::ProcessRiderAnims`. Either `CEventKnockOffBike` is answered as the exe
answers it: WEAPON_FALL damage, a place by the bike out of the world's collision, the rider set
out of the bike (which becomes abandoned and falls) with the event's push, then
`CTaskComplexFallAndGetUp` with the knock-down animation. The rider's skill is `STAT_BIKE_SKILL`.
`LogSaKnockOffBike` reports `Knock off bike (collision|rider anims): type ..., anim ..., task ...`
or `no safe position by the bike ...; the rider stays on`; `LogSaVehicleDamage` reports
`Bike <name>: collision I takes D, health ...`. `-SaNoKnockOffBike` keeps the rider on (other
bike checks). Details: docs/notes/knock-off-bike.ru.md.

## Game icon

UnrealBuildTool embeds the icon into `SaUnreal.exe` (the exe's, the window's and the taskbar's
icon). `Source/SaUnreal.Target.cs` sets `WindowsPlatform.ApplicationIcon` to
`Build/Windows/Application.local.ico` of the project being built when that file exists; otherwise
the tracked `Build/Windows/Application.ico` is used: the project icon, a black square with a white
"SA", drawn by `tools/make_icon.py` (the same picture as the Discord server and the progress site).
The local file is git-ignored and is never committed: it is a user's own icon and may hold the
original game's artwork, which the repository must not carry. To use one, copy it into the main
checkout (and into a build slot, which does not copy `Build/`):

```powershell
Copy-Item "<your icon>.ico" Build\Windows\Application.local.ico
```

Replacing or deleting the local icon recompiles the resource and relinks the exe on the next
build or `tools\package.ps1` (code-only packaging is enough): `SaUnreal.Build.cs` lists it in
`ExternalDependencies`. UnrealBuildTool does not notice a file appearing, so after copying the
icon in for the first time touch the target rules once:

```powershell
(Get-Item Source\SaUnreal.Target.cs).LastWriteTime = Get-Date
```

## Jetpack

`CTaskSimpleJetPack` (docs/notes/jetpack.ru.md) starts from the Jetpack cheat (`YECGAA`,
`ROCKETMAN`), the jetpack pickup, or `-SaJetPack` at the first on-foot step. The task runs
in the ped's step (thrust, hover, steering, the dying spin, the drop on the exit button when
standing); the model sits on the spine with its jetballs turned, two `jetpack` FX systems burn
on the jetballs, and a held weapon aimed with the arm still fires. `LogSaJetPack` reports
`JetPack: requested (<why>)`, `JetPack: on at x, y, z`, once a second `JetPack: flying, H m
above the start, speed z V, thrust T, strafe S`, and `JetPack: off at ...`; the dropped pickup
is `Pickups: dropped jetpack at ...`. What is not ported is logged once as
`JetPack: <what> is not ported.` The three jetpack loops play on CJ's ped audio entity:
`LogSaAudio` prints `Audio: jetpack on, N of 3 loops ...` and `Audio: jetpack off.`, and with
`-SaAudioLog` every 30 steps `Audio: jetpack loops N, thrust T, volumes ... dB, speeds ...`.
Scenarios: `jetpack-cheat-fly`, `jetpack-drop-pickup`, `jetpack-sound-nozzles` (frames and a WAV).

## Collision sounds and the bicycle

The vehicle physics reports its contacts to `CAECollisionAudioEntity` as the executable does
(`CPhysical::ApplyCollisionAlt` against buildings and fixed entities, `ApplyCollision` between two
bodies: vehicles, objects, peds): a one-shot hit picked by the two sound surfaces and the impulse,
then a looped scrape while the same pair keeps touching. A bicycle (BMX, bike, mountain bike) has
its rolling sound, the freewheel tick, the chain clang and the bell (the horn key, `H`).

- `LogSaAudio`: `Audio: collision vehicle (model N) with building (model -1), surfaces A/B,
  impulse I: K sounds at x, y, z; L in the list (reports R, sounds S).` for the first 60 reports
  that made sounds; `Audio: bicycle (model N): rolling|freewheel tick|chain clang|bell.` the first
  time each starts.
- `LogSaCollisionAudio`: the four model indices the sound choice names, once.
- `-SaCollisionAudioOff` leaves the reports out (to compare with and without).
- At a step rate above 30 Hz the reports of every step are kept until the 30 FPS frame tick; there
  each pair of entities sounds with the reports of the last step of the frame that had it.

The oracles of the core: configure with
`"-DSA_COLLISION_AUDIO_EXE=%SA_GAME_DIR%/gta_sa.exe"` and
`"-DSA_BICYCLE_AUDIO_EXE=..."` and run `collision_audio_executable_comparison` and
`bicycle_audio_executable_comparison`. Details: `docs/notes/collision-audio.ru.md`.

## Cutscene dialogue track

Every cutscene but "finale" preloads its stream track (`FindCutsceneAudioTrackId`,
`AUDIO\STREAMS\CUTSCENE`) when it loads, waiting until the stream is ready, starts it on the step
that starts the cutscene and stops it, waiting, when the cutscene is cleared. This holds for script cutscenes
(`LOAD_CUTSCENE` ... `CLEAR_CUTSCENE`, the intro) and for `-SaCutscene=`. `LogSaCutsceneAudio`:

- `Cutscene track N preloaded: ready in T ms.` (a warning when the stream was not ready);
- `Cutscene track N: play requested (ready).`, then `Cutscene track N: ready -> playing at
  cutscene time T ms.` after the next `CAudioEngine::Service`;
- `Cutscene track N stopped: playing -> off.` at the clear;
- once, a warning when there is no audio engine (`-SaNoAudio`).

`-SaCutsceneAudioSync` adds every 5 s of real time while the track plays
`Cutscene track N sync: track T ms, cutscene C ms, track - cutscene D ms.` The cutscene clock is
never set from the track (as in the executable); the line measures the drift. Off-screen runs
need `-SaAudioWav=<file>`, which pulls the mix in real time (`-nosound` has no device). The
oracle of the core: configure with `"-DSA_CUTSCENE_AUDIO_EXE=%SA_GAME_DIR%/gta_sa.exe"`
and run `cutscene_audio_executable_comparison`. Details:
`docs/notes/cutscene-audio.ru.md`.

## Car radio

The radio follows the player's `gta_sa.set` radio volume (0..64); at 0 it is silent, as in the
original. `-SaRadioVolume=N` / `-SaSfxVolume=N` override the volumes in memory only (the file is
never written). `-SaRadioNextAt=s[,s...]` presses "next station" for one step at these seconds of
host time while the player is in a car; the radio sees the station buttons once a 30 FPS frame and logs
`Radio pad: next station released at T s (frame F).` for each press it takes. `-SaWheelNotchesAt=s:n[,s:n...]` turns the mouse wheel n whole notches (up positive) at s
seconds of host time (bugs 252, 274): each notch on the station buttons is a retune of its own, logged as
`Radio pad: N wheel notch(es) at T s (frame F).` (scenario `radio-wheel-notches`). Every change of the radio's station, track or mode writes
`Radio: station S (FEA_Rn), mode M, track T (type K), next N, position P ms of L, requested R, in a
car C.`; the station name is drawn as `CAERadioTrackManager::DisplayRadioStationName` draws it.
The scenario `radio` enters a Greenwood with F and switches stations three times
(docs/notes/radio.ru.md).

User tracks (station 12, "User Track Player"): the radio plays the tracks a scan of the original
listed in `sa-utrax.dat` / `sa-ufiles.dat`, read from the port's user files or, when it has none,
from the original's "GTA San Andreas User Files" (read only; the scan is not ported). OGG and WAV
tracks play; WMA and MP3/AAC/M4A/MOV tracks are skipped with one warning. The log says
`Audio: N user tracks listed in <dir> (the scan is not ported).` `-SaUserTracksDir=<directory>`
names another folder holding the two files. The play mode and the last track come from the
menu's radio mode and user track index in `gta_sa.set`; the track skip key (F5) skips a track.

## Step trace (comparison with the original)

`-SaTrace=<file>` writes one record per simulation step: the step's timer, the pad state and
mouse that drove it, the player ped, the vehicle the player is in and the camera, in the text
format of docs/notes/trace-recorder.ru.md. The original game writes the same record through
the ASI plugin in `tools/trace-recorder` (`build.ps1` builds it into `build\trace-recorder`;
it is installed and used only by hand, see the note).

`-SaTraceInput=<file>` drives the steps from such a trace instead of the keyboard and mouse:
each row after the start gives a step its milliseconds and time step, the pad state and the
mouse counts. When the rows end the port closes the `-SaTrace=` file and exits.
`-SaTraceStart=<steps>` delays both the first record and the first replayed row by that many
steps (the ped is held at the start meanwhile, so the world streams in around it). The state
recorded after step `-SaTraceFrom=<step>` (default 0) is the start: the ped's position,
heading and speed, and from a version 2 trace its health, weapon and ammo and the mouse
sensitivity (in place of `gta_sa.set` and `-SaMouseUniform`), and the follow camera continues
the recorded one. `-SaTraceTo=<step>` is the last row replayed; the port's records carry the
rows' step numbers. `-SaTraceMouseAccel=<horizontal>[,<vertical>]` sets the sensitivity for a
version 1 trace. The log category is `LogSaTrace`.

`-SaTraceResample` replays the rows by game time instead of one row a step, so one trace drives
`-SaSimHz=30`, `60` and `120` alike: a step takes the pad of the row its start falls in and the
rows' mouse counts in proportion to the time it covers, and runs on the port's own step time;
`-SaTraceStart` then counts steps of 30 Hz. `tools/sim_rate_compare.py` compares such traces by
`time_ms` (docs/notes/sim-rate.ru.md).

`-SaTraceHighFpsAimWalk` is a deliberate deviation for traces recorded with HighFpsFixes'
`aimingRifleWalk`: the gun task's walk vector (`CTaskSimpleUseGun::ControlGunMove`, 0x61E0C0)
then steps 0.07 per 30 FPS frame, as that plugin's patch at 0x61E0CA does, instead of the
executable's 0.07 per time step unit (docs/notes/trace-parity.ru.md). `-SaStat=<id>:<value>[,...]`
sets player stats at the start of a new game, for example `-SaStat=71:999` for a pro Desert
Eagle (the weapon skills are stats 69..79), to match a trace recorded with another save.

`-SaTraceFrames=<file>` writes one record per run of the follow camera: every drawn frame in
play, every step in a replay (where a step is a frame of the original). It holds the frame's
time step, mouse, the target's place between the steps, the camera's alpha, beta and the view;
`python tools/trace_frames.py <file>` summarises it (time steps, view turn per mouse count, the
frames that turned without the mouse). `python tools/camera_shake_report.py <file>` reports per step
how fast the view turns, how often the turn reverses (a shake) and how fast the camera moves against
its target. `tools\run_one_offscreen.ps1 -Package <dir> -Log <file> -Seconds <s> -Args "<options>"`
runs one session off screen at BelowNormal (a copy of the package with a branch's executable, for
instance).

`tools\run_trace_replay.ps1 -Trace <file> -From <step> -To <step>` runs such a replay off
screen at BelowNormal priority. `tools/trace_summary.py` lists a trace's camera modes,
buttons, weapons and the mouse factor its follow camera used; the CMake target
`trace_follow_camera` replays a trace's follow camera through the core alone.

```powershell
python tools/trace_compare.py original.txt port.txt --tolerance 1e-4
python tools/trace_compare_check.py
```

`trace_compare.py` aligns two traces by step and reports, per field, the first step that differs
beyond the tolerance and the largest difference; it exits with 1 on a difference.
`trace_compare_check.py` checks it on crafted traces. No trace of the original has been
recorded yet, and the port has not been run with these options.

## Particles (FX)

The fire and explosion particles are the executable's FX systems (`docs/notes/fx.ru.md`). The game
reads `<content>/data/effects.fxp` and the textures of `<content>/textures/effects` at the first
explosion or fire; the log category `LogSaFx` names each system created (`FX: fire_car at ...:
played`) and, once each, what of FxManager is not ported. The scenario `fx-burning-car` burns the
`-SaVehicle` car with `-SaVehicleBurnAt=6` and expects the burning engine, the explosion and the
fires to create their systems. The particle materials come from `tools/ue_fx_materials.py` (run in
the main checkout, then a full package); without them the world materials are used and the time
cycle's ambient is added to the particles.

The vehicles' particles and skidmarks (docs/notes/vehicle-fx.ru.md, `SaBootstrapVehicleFx.cpp`) run
on every step after the FX update: tyre smoke, dust, sand, grass, mud and water off the wheels, the
exhaust, the overheating engine's smoke and the skidmarks (drawn with `textures/particle/particleskid`).
The log category `LogSaVehicleFx` prints every 5 s how many particles were added and how many
skidmarks and smoking engines there are, each overheat system created, and once each what is not
ported. `-SaVehicleHealth=h` sets the `-SaVehicle` car's health once it exists (400: the engine
smokes). Scenarios: `vehicle-fx-skid` (accelerate, steer, brake) and `vehicle-fx-damaged`.

The parts that come off a car (docs/notes/car-damage.ru.md, `SaBootstrapFlyingParts.cpp`, bug 288):
`CAutomobile::SpawnFlyingComponent` makes a temporary object with the part's collision model
(374..379) and copies of the frame's drawn meshes; the moving objects' physics throws it, and
`CPopulation::ManageObject` removes it (20 s, 10 s or 4 s after it came off, beyond 54.5 m, or
beyond 25 m off screen). The log says `Vehicle <name>: part <node> comes off as flying object model
<m> ...` and `Flying part: model <m> (node <n>) at ...`, then `... removed at ...`. The dented
bumpers bounce on their frames (`CBouncingPanel::ProcessPanel`). `-SaVehicleDoorDamage=b,o,lf,rf,lr,rr`
sets the `-SaVehicle` car's door damage states (0 intact, 1 swinging, 2 bashed, 3 bashed and
swinging, 4 missing; the bonnet first, then the boot) once it exists (`Vehicle <name>: door <d> set to
damage state <s>.`). Scenario `car-bonnet-flies`: a loose bonnet on the LS airport runway, the car
driven along it (`-SaDriveRoute`, 40 m/s); the bonnet tears off at about 0.4 per step (72 km/h) while the car speeds up.

The weapons' particles (docs/notes/weapon-fx.ru.md, `WeaponFx.h`): a shot's `gunsmoke` (and
`gunflash` for a weapon model without a gunflash frame) on the ped, a bullet's sparks, dust or
splinters where it hits, and the flamethrower's, spray can's and extinguisher's spray system.
`-SaFxProbe=blood,x,y,z,dx,dy,dz,count,brightness,every` calls `Fx_c::AddBlood` at a fixed place
every `every` 30 FPS frames; `tools/fx-probe` (`FxProbe.asi`, file `fx_probe.txt` with the same
numbers separated by spaces) makes the original game do the same, so frames of both can be compared
with `-SaCaptureEye` / `-SaCaptureLookAt`. `tools/contact_sheet.py` joins captured frames into one
picture. Scenarios: `gun-fx` (M4 at a wall), `vehicle-fx-skid`, `flamethrower`, `extinguisher`.

```powershell
cmake -S . -B build/headless -A x64 "-DSA_FX_EXE=%SA_GAME_DIR%/gta_sa.exe"
cmake --build build/headless --config Release --target fx_comparison
ctest --test-dir build/headless -C Release -R "^fx_" --output-on-failure
```

## Explosion push and vehicle extras

`-SaExplosionPushLog` logs (`LogSaExplosions`) the speeds every blast leaves its targets with:
`Explosion: entity N (type 2|3|4) moves at ...` for a vehicle, a ped or an object; a traffic car on
rails that the blast switches to real physics logs `leaves its rails`, an uprooted object `is
uprooted` (`docs/notes/explosions-fire.ru.md`). The scenarios `grenade-push` and
`grenade-traffic-push` throw one grenade next to a parked Mule and next to a traffic car on rails.

Every vehicle with extra components logs once which of them `CVehicleModelInfo::CreateInstance`
chose (`Vehicle mule: extras 2 and -1 of 4 (comprules 00000000)`); `-SaVehicleExtrasLog` logs the
extras each vehicle draws in every drawn frame (`docs/notes/vehicle-components.ru.md`, scenario
`vehicle-extras`).

`tools\run_scenarios.ps1 -Package build\package-test` runs the scenarios against another package,
for example a branch's `SaUnreal.exe` beside hard links to the main package's files.

## Scenario runs: serial, parallel, smoke, changed, nightly

Which run is for what, and the measured times: docs/notes/testing-flow.ru.md. Every scenario of
`tools/scenarios.json` has a `kind`: `perf` (timing or frame rate; runs alone), `visual` (saves or
compares frames) or `logic` (log expectations only). A logic scenario with `"nogpu": true` passed
with `-nullrhi` (no GPU, no drawing). `"smoke": true` puts it in the quick set; `covers` lists
path globs of the code it checks; `after` names a scenario it must follow (`frontend-load` reads
the slot `frontend-newgame` saves).

```powershell
tools\run_scenarios.ps1 -Smoke
tools\run_scenarios.ps1 -Changed
tools\run_scenarios.ps1 -Parallel 8
tools\run_scenarios.ps1
```

- `-Smoke`: the smoke set, in parallel. `-Changed [-Base main]`: the smoke set plus the scenarios
  that `tools/select_scenarios.py` picks for the files changed since `main` (and uncommitted), in
  parallel; `python tools/select_scenarios.py --why` shows the choice.
- `-Parallel <n>` (`-Gpu <m>`, default 4; `-Smoke` and `-Changed` take n = 8): the `perf`
  scenarios first, one at a time with the GPU lock held exclusively; then the rest together with the lock shared: up to `m` games that draw
  (`visual`, and `logic` without `nogpu`) beside up to `n` `nogpu` games started with `-nullrhi`,
  longest first, two seconds apart, while 4 GB of memory stay free.
- Without `-Parallel`, `-Smoke` or `-Changed`: one at a time, as before; the reference run.
- `-Sequence` / `-NoSequence` (the default): compatible scenarios share one launch of the game, or every
  scenario runs alone (see "Scenario sequences" below; which one is the default:
  docs/notes/testing-flow.ru.md).
- `-Kind perf|visual|logic` keeps one kind; `-NullRhi` runs every selected logic scenario with
  `-nullrhi` (to find which pass without the GPU); `-Logs <dir>` and `-Summary <file>` move the
  logs and the summary.
- Every game gets its own user files and save folder, `build\scenarios\run\<name>\user`
  (`-SaUserFiles=<directory>`, seeded with the player's `sa_unreal.set`), so that games running
  together do not share settings or slots and no run changes the player's files. Frames still go
  to the package's `Saved\Screenshots`, each under its scenario's name.
- The GPU lock (`tools\gpu_lock.ps1`) has two modes: exclusive (every other script) and shared
  (`$SaGpuLockMode = 'Shared'` or `Enter-SaGpuLock Shared`): shared holders run together, an
  exclusive holder excludes everyone. Both wait for a game the user started (a `SaUnreal` without
  `-RenderOffscreen`, or `gta_sa.exe`), and the runner calls `Wait-SaUserGame` before every start,
  so a run pauses while the user plays. `$env:SA_GPU_LOCK_FILE` names another lock file (to test
  the runner).

`-SaUserFiles=<directory>` (any run) keeps the port's user files (`sa_unreal.set`, the slots) in
that folder instead of `Documents\SA-Unreal User Files`.

The nightly run: `tools\nightly_regression.ps1` runs every scenario one at a time on the main
checkout's `build\package-play` at Normal priority and writes `build\scenarios\nightly-<date>.txt`
(logs in `build\scenarios\nightly\`). `tools\register_nightly.ps1` registers it as the scheduled task
`SA-Unreal nightly scenarios` (daily at 04:00, the current user while logged on, no window through
`conhost --headless`, priority Normal, a missed run starts later, a 12 h time limit as a backstop
only); `-Remove` deletes the task, `-Export` prints its definition and last result. The run keeps
its own budget (`-Hours 10`): no scenario starts after it and no wait for the GPU lock or the
user's game goes past it, and the summary then says `STOPPED: ...` and names what did not run.
The summary is rewritten after every scenario (`IN PROGRESS` in its header until the end), each
phase is logged with its time to `build\scenarios\nightly-<date>.log`, and a second run while one
is going exits with code 3. `-DryRun` checks paths, package, plan and locks without starting a
game. `tools\run_scenarios.ps1` has the same `-Deadline <time>` and `-DryRun`. How to read the
result: `docs/notes/testing-flow.ru.md`.

## Pieces of broken objects

A world object that `CObject::ObjectDamage` breaks (a lamp post hit by a car) falls apart into
the pieces of its breakable geometry (`docs/notes/break-objects.ru.md`); `LogSaBreak` logs each
break. `-SaLogBreakObjects` also logs, every simulation step while pieces exist, the speed of
the player's car and each piece's position, `at` axis, rest flag and timer. The scenario
`lamp-post-break` drives into the lamp post of `lamp-post` with it.

`-SaNoMonsterTruckAsCar` refuses the MONSTERMASH truck (VEHICLES.IDE class `mtruck`) as before; by
default it is made as a CAutomobile because CMonsterTruck is not ported (docs/notes/cheats.ru.md).
The HUD money rolls toward the player's money as CPlayerInfo::Process does (`HUD money: rolling ...`,
`HUD money: shows ...`). `-SaRamFrameLog` writes `Ram frame: ...` once per drawn frame while the
player drives: the step, alpha, the player car's drawn pose and physics position and speed, the drawn
camera and the nearest other car (drawn, physics, status), to look at a ram frame by frame.

## Water

CWaterLevel's drawing (docs/notes/water.ru.md, log `LogSaWater`): the surface of `data/water.dat`
with the 2 m wave grid near the camera, the open sea and the sea floor beyond the map edge and the
water fog layers, drawn every frame from the core's `WaterRenderer`. The textures come from
`textures/particle` of the converted content; the materials from `tools/ue_water_materials.py`
(run it in the main checkout after `tools/ue_fx_materials.py`; without them the FX material draws
the water and a warning says so). `-SaNoWater` draws no water; `-SaWaterLog` logs the batches,
vertices, fog boxes and the timecycle water colour once a second. Scenarios: `water-santa-maria`
and `water-canal` (noon; for a night picture add `-SaClock=23:00`: the last `-SaClock=` on the command line
counts, as for `-SaWeather=`).

```powershell
cmake -S . -B build/headless -A x64 "-DSA_WATER_EXE=%SA_GAME_DIR%/gta_sa.exe" "-DSA_WATER_DATA=%SA_GAME_DIR%/content/data"
cmake --build build/headless --config Release --target water_render_comparison water_render_behavior
ctest --test-dir build/headless -C Release -R "^water_render" --output-on-failure
```

## Coronas: sun, street lamps, vehicle lights

`SaBootstrapCoronas.cpp` (log `LogSaCoronas`, docs/notes/lights.ru.md) runs the core's CCoronas:
the sun of CCoronas::DoSunAndMoon, the 2dfx lights of the drawn buildings and objects (read from
the models' glbs by a worker at start, a few seconds) and CVehicle::DoVehicleLights for every
car, with the headlight beams. The sprites need the materials of `tools/ue_corona_materials.py`
(run after `tools/ue_fx_materials.py`); without them the fogged particle material draws them and
a warning is logged. `tools/ue_world_vertex_alpha.py` (environment `SA_CONTENT_ROOT`) blends the
draw-last models whose prelight carries alpha (the San Fierro floodlight beams, bug 92).

- `-SaNoCoronas`: no coronas, beams or LightsMult (lighting as before);
- `-SaCoronaLog`: once a second the active coronas, LightsMult, the sun's screen point, the cars
  with their lights on, whether the 2dfx index is ready, the 2dfx lights' pools stored in the step
  and the light pools drawn; then a line per car: `Coronas: car <id> model <m> at <d> m, engine <0|1>,
  lights <0|1>, render lights 0x<bits>.` (distance from the drawn camera; bits 0-1 the lit headlights,
  2-3 the tail lights), to read how far the headlights reach (bug 297);
- `-SaNoLampPools`: the 2dfx lights' pools on the ground (StoreStaticShadow of
  ProcessLightsForEntity) left out, for before/after measurements (docs/notes/lights.ru.md);
- `-SaNoTrafficLights`: the traffic lights' lamps, coronas, pools and pedestrian signs
  (CTrafficLights::DisplayActualLight) left out; `-SaTrafficLightsLog` logs once a second the
  traffic lights drawn, the lit lamps and signs (docs/notes/traffic-lights.ru.md);
- `-SaLightsStepped`: coronas and light pools drawn with the executable's stepped look: no
  brightness interpolation between 30 FPS frames, slow traffic cars' headlight pools as static
  shadows that move in 0.4 m steps (bugs 164, 182; the smooth drawing is the default deviation);
- `-SaNeonExe`: the anim-flash lamps' light pools (Ten Green Bottles' neon, bug 182) switch on and
  off as the executable's square wave (`AnimFlashLit`) evaluated at each drawn frame's game time,
  instead of the default soft fade toward that wave;
- `-SaCoronaZTestExe`: every corona sprite depth tested, as the executable forces at 0x6FB178. By
  default (SilentPatch's "PS2 sun", bug 230) the sun corona and the other coronas that check
  obstacles are drawn without the depth test, so the sun's glow lies over the trees in front;
- `-SaSunSizeExe`: the sun at 0.95 of the far clip, as the executable. By default (SilentPatch
  1.1.33.1's SunSizeHack, on in its default ini and in the reference original) at
  0.665 × min(far clip, 1500), 997.5 m instead of 1425 m, which makes it larger (bug 15, ADR 0126);
- `-SaVehicleLightsOn`: the `-SaVehicle` car's engine on and its lights forced on (m_nOverrideLights 2),
  like FrameCapture's `car=` scene in the original: a parked lit car for a free-camera (`-SaCamera`) shot,
  e.g. `tools\port_ab_frames.ps1 -Spectator -Extra '-SaNoScripts -SaNoPopulation -SaVehicle=admiral
  -SaVehicleAt=2480,-1666,270,14 -SaVehicleLightsOn'`. The car's headlights also lay their light pools
  on the road (docs/notes/lights.ru.md).

Headless comparison: configure with `-DSA_CORONAS_EXE=<gta_sa.exe>`, then
`ctest -R coronas` (tools/prepare_coronas_oracle.py writes the fixture when the build needs it).

## Point lights: lamps and headlights on peds and vehicles

`SaBootstrapPointLights.cpp` (log `LogSaPointLights`, docs/notes/point-lights.ru.md) keeps the
step's CPointLights list (fires, explosions, the lamps' 2dfx lights, headlights and brake lights)
and lights CJ, the vehicles and the other peds with the extra directional lights it gives them.
The vehicles need `tools/ue_car_vertex_material.py`, the other peds `tools/ue_ped_import.py` with
`SA_PED_MATERIALS_ONLY=1` (both then `tools/ue_display_space.py`); without them only CJ shows it.

- `-SaNoPointLights`: the list is made but lights nothing (a check, not the executable);
- `-SaPointLightLog`: once a second the lights by type, the extra light at Direct3D index 1 and
  the extra lights of CJ and the `-SaVehicle` car;
- `-SaExeDirectionalLight`: the directional light of peds and vehicles off, as the executable
  reads timecyc.dat (dirMult 0); by default the port has SilentPatch's fix (dirMult 1, the user's
  decision).

- `-SaExeDirectionalLight` also turns off SilentPatch's other light fixes (g_GameLight at Direct3D
  index 8, six extra lights outdoors) and its RAINY_COUNTRYSIDE line repair;
- `-SaHdRoot=<folder>`: the user's HD replacements (`tools/hd_overrides.py`, by default
  `build/hd-overrides`; `Play.cmd` passes it): a PNG under `ui/`, a weapon's
  `weapons/<model>/*icon.png` / `*crosshair.png` and `data/fonts.dat` there are read instead of
  the content's. `-SaNoHd` ignores the folder. Log category `LogSaHd`
  (docs/notes/hd-assets.ru.md).
- `-SaHdRadarNoMips`: the HD radar blips and tiles without mip maps, sampled bilinearly as before
  bug 308 (by default they get a mip chain and trilinear filtering, ADR 0172).
- `-SaOvalHud`: the executable's horizontal stretch for the radar, its blips, the gun crosshair
  and the sniper scope / camera viewfinder (ovals on a wide screen). By default they are round,
  as the user's sa-aspect-ratio-fixes draws them (a deviation, docs/notes/hd-assets.ru.md).
- `-SaExeTextPadding`: CFont::GetTextRect's 4-pixel padding as the executable; by default it scales
  with the resolution as SilentPatch does (the help box, bug 126);
- `-SaBrightnessInWindow`: the menu brightness's gamma ramp in any window (the executable's
  SetGammaRamp works only in exclusive fullscreen, so by default a window has no ramp);
- `-SaFreezeClock`: the clock stays at `-SaClock` (frames at a fixed time, as FrameCapture does);
- `-SaTimeCycleLog`: once a game second a `TimeCycle:` line with the clock (seconds to 65535), the
  weather blend `old->new@interpolation` and the step's sky, cloud, ambient and fog values (bug 347,
  scenario `cheat-midnight-held-sky`);
- `-SaWeathers=old,new`: the two weathers of the blend at the start, written once and not forced
  (the last `-SaWeather=` forcing is released), as FrameCapture's `weathers=o,n`;
- banding (bug 156, docs/notes/sky-dither.ru.md): `Config/DefaultEngine.ini` keeps the 10-bit back
  buffer (`r.DefaultBackBufferPixelFormat=4`; the log line `LogSaDisplay: Back buffer:` gives the
  value in effect) and the post process chain in half floats (`r.PostProcessing.PropagateAlpha=True`),
  and the colour filter ends with the one dither to 8 bits. The executable's look, piece by piece:
  `-dpcvars=r.PostProcessing.PropagateAlpha=0` (Unreal's R11G11B10 post process scene colour),
  `-SaNoOutputDither` (no final dither), `-SaSkyLinear` (the sky's linear ramps, not smoothstep),
  `-SaCoronaExeTextures` (corona and light pool textures without the small blur of their 8-bit
  steps), `-SaExeTextureSteps` (bug 184: the clouds', particles', moving fog's and ped blob
  shadows' textures with their 8-bit steps, not smoothed; implies `-SaCoronaExeTextures`; see
  `docs/notes/texture-deband.ru.md`, scenarios `deband-clouds(-exe)`, `deband-fog-sf(-exe)`).
  Per-pass measurement: `tools
un_pass_dump.ps1` (r.DumpGPU of one off-screen frame) and
  `python tools/pass_banding.py`;
- `-SaVehicleDirt=<0..15>`: the dirt level of every vehicle made (CVehicle::m_fDirtLevel; by
  default rand() % 15, with the dirt textures of CCarFXRenderer::InitialiseDirtTexture).

Headless comparison: `-DSA_POINT_LIGHTS_EXE=<gta_sa.exe>`, then `ctest -R "point_lights|car_dirt"`.

## Frames of the original and entity diagnostics

`tools/capture_original.ps1` takes frames of the clean original from the port's camera places with
the `FrameCapture.asi` plugin (`tools/frame-capture`), and dumps the original's render lists of
each frame (docs/notes/frame-capture.ru.md). On the port's side, `-SaEntityLog=<part of a model
name>` logs every two seconds the matching entities' fade, core load state and instance set, the
camera distance, whether the last ScanWorld visited the entity, its role in the render lists (0
none, 1 drawn, 2 kept off screen, 3 kept under opaque children), its alpha, the renderer's
on-screen test and the sector rect CEntity::Add used, and
`-SaWaterLog` also lists the water batches of the first frame (vertices, alphas, first colour).
`streaming_turn_probe place` runs the renderer and streamer headless at a fixed camera
(`PROBE_CAMERA`, `PROBE_FILTER`, `PROBE_START` for where LoadScene runs).

The clean original never touches the user's settings (bug 276). `FrameCapture.asi` points the
three calls of `CFileMgr::InitUserDirectories` (0x744FB0) at its own function, so the original
keeps `gta_sa.set`, saves, gallery and user tracks in `<game>\userfiles` instead of the shared
`Documents\GTA San Andreas User Files` that the user's own game reads; its log says
`User files: <game>\userfiles`. `tools/original_userfiles.ps1`, dot-sourced by
`capture_original.ps1`, `record_original_script.ps1` and `capture_bug_frames.ps1`, installs the
current plugin (also for the trace recorder), seeds `<game>\userfiles` once with copies of the
user's saves and `gta_sa.set`, stops only the `gta_sa.exe` of `<game>`, and as a second guard
backs up the user's `gta_sa.set` before the start and restores it (checking the SHA-256) if it
changed by the end while no other `gta_sa.exe` runs.


## Peds fading in, speaking and spawn placement (docs/notes/ped-appear.ru.md)

No new options. Ambient peds start at clump alpha 0 and fade in over 16 frames of 30 FPS; while
fading they draw with `/Game/SaMaterials/Peds/M_GtaPed_Alpha` (built by `tools/ue_ped_import.py`;
without it `Population: M_GtaPed_Alpha is missing` is logged once and they draw opaque). Map models
fade in over 16 frames of 30 FPS whatever the frame rate. Each ambient ped and test-crowd ped
gets its model's voice from `maps/PEDS.IDE`; with `-SaAudioLog` every line spoken is logged as
`Audio: ped N (type T voice V) says context 0xC (bank B sound S).` Scenario: `peds-speech`.
CJ's death sample (`CTaskComplexDie::SayDeathSample`, docs/notes/fall-death-audio.ru.md) logs as
`Audio: CJ says context 0x156 ...`; a fall death also logs `Audio: CJ death crunch, N sounds.`
Scenario: `wasted-fall-sounds`.

## Peds using seats, steps and shelters (docs/notes/ped-attractor-use.ru.md)

A ped the population makes at a seat or step attractor sits there (CTaskComplexSitDownThenIdleThenStandUp:
sit idle, then stand up after 15 to 60 s, or for good in 59 cases of 100) and one made at a shelter waits
while it rains (CTaskComplexWaitForDryWeather), then wanders on. `LogSaPedAttractorUse` logs the
first three sitting peds (`Attractor use: ped N sits on a seat at ...`) and their stages; the run's
closing statistics add `Attractor use: N sat (at most M at once), K sheltered (...), F finished, A aborted.`
`-SaNoAttractorUse` leaves those peds standing at the attractor until the wander moves them (the
port before). Scenario: `ped-attractor-use` (midday, rain).

## Gang wars (docs/notes/gang-wars.ru.md)

The headless oracle needs the executable and the content's `data` directory (map.zon, info.zon):

```
cmake -S . -B build/headless -A x64 "-DSA_GANG_WARS_EXE=<gta_sa.exe>" "-DSA_GANG_WARS_DATA=<content>/data"
```

Options for unattended runs, applied once the population zones load: `-SaGangWarsActive`
(SET_GANG_WARS_ACTIVE 1); `-SaGangWarsZone=LABEL:gang:strength[;...]` (SET_ZONE_GANG_STRENGTH,
gang 0 Ballas, 1 Grove, 2 Vagos); `-SaGangWarsAttackAt=<ms>` (the next attack on a Grove zone is
due at once); `-SaGangWarsProvokeAt=<ms>` (three Ballas kills: CDarkel is not ported). The log
category `LogSaGangWars` prints state changes ("Gang wars: state A -> B, attack C -> D"), the
messages and the number of territories on the radar. Scenarios: `gang-war-defend`,
`gang-war-provoke`, `gang-territories-radar`.

## Script brains and shop scripts (docs/notes/script-brains.ru.md)

Map objects made from CPopulation's dummies carry CObjectPool references and are offered to
CScriptsForBrains as CDummyObject::CreateObject does: gyms, vending machines and the other object
brains of main.scm start when the player comes within their radius. `LogSaBrains` reports
`Brains: object <ref> (model <m>) takes brain <i>, status <s>.`, defaults of the shop scripts'
commands the host does not have yet (`Brains: ShopScripts ...`), and `Brains: CJ's body rebuilt
from his clothes (CClothes::RebuildPlayer).` after BUILD_PLAYER_MODEL or a load.

- `-SaBrainsPlaceAt=ms:x,y,z,heading[;...]` places the player at those CTimer times (GTA metres,
  degrees) for unattended checks; each placement logs `Brains: -SaBrainsPlaceAt places the player
  at ...`.
- `-SaEntryExitOpenAt=ms:NAME[;...]` (checks only) runs `SWITCH_ENTRY_EXIT NAME 1` at those CTimer
  times: the new game's script closes the shops' entry/exits (AMMUN1 and others) until the story
  opens them. Logs `Brains: -SaEntryExitOpenAt opens NAME`.
- The scripts' own sprites and text (CTheScripts::IntroRectangles / IntroTextLines, the arcade
  games; docs/notes/script-drawing.ru.md) log `Script drawing: N rectangles (M sprites) and K text
  lines, dictionary D` when a script starts drawing them and `Script drawing: none` when it stops
  (scenario `arcade-space-monkey-306`: `-SaLaunchMission=4@180000`, then D and Space or W (the cross button: on foot or on the BMX) pick QUIT in
  the title menu).
  A missing sprite texture logs `Script sprite ui/script/... is missing: drawn untextured.`
- The player's scripted tasks of the vending machines (docs/notes/vending-arcade.ru.md) log
  `Scripts: the player performs a sequence of N task(s).`, `Scripts: the player slides to x y z
  playing ANIM of BLOCK`, `Scripts: the player's task 0x070A plays ANIM of BLOCK` and
  `Scripts: SET_CHAR_HEALTH of the player to N (max M).` (scenario `vending-sprunk-305`).
- Objects a script creates (docs/notes/script-objects.ru.md, the changing-room door of the clothes
  shops and wardrobes) log `Script objects: CREATE_OBJECT_NO_OFFSET <handle> (model <m>, <name>, <n>
  frames, <p> parts) at x y z, area 13.`, `Script objects: object <handle> plays <ANIM> of <BLOCK>
  (delta d, loop l, once o).` and `Script objects: DELETE_OBJECT <handle>.`; what is not ported
  logs `Script objects: not ported: ...` once (scenario `shop-binco-changing-room-door`).
- A script menu opening or closing logs `Shops: a script menu is open (N in use, entry exit NAME).`
  (scenario `shop-ammu-menu`: into the Market Ammu-Nation and to its counter).
- `-SaScriptWatch=name[,name...]` (checks only) logs every second of game time where those scripts
  stand, streamed ones too: `Scripts: watch amunat at 00093F (75000 ms).` (addresses inside a
  streamed script are its own offsets plus the streamed base the decoder shows).
- A weapon bought in a shop logs `Shops: bought weapon <type> with <ammo> ammo; money <left>.`
- A stat a shop item changes (food: calories 245, health 335) logs `Shops: stat <id> <change> ->
  <value>; health <h>, hours without food <n>.`

### Hunger and CJ's body (docs/notes/stats.ru.md)

- `-SaStatMessage=<id>:<+|->:<amount>[:<seconds>]` (checks only) calls
  `CStats::DisplayScriptStatUpdateMessage` once, that many seconds into the run (default at
  once), and logs `Stats: -SaStatMessage stat <id> <sign><amount>, value <v>.`: the stat update
  box for a frame (scenario `stat-box-327`, bug 327). The box reads the stat on every drawn frame,
  as `CHud::DrawHelpText` does (stat 0x150: the player group's members without the leader).
- `-SaHungerHours=<n>` (checks only) sets the hours without food of the new game
  (`CPlayerInfo::m_nNumHoursDidntEat`); above 48 the next game hour shows NOTEAT, each later hour
  takes 25 fat, then 25 muscle or 2 health. Every counted hour and every rumble logs
  `Stats: hunger hours=<n> hour=<h> rumble=<0|1> fat=<f> muscle=<m> health=<h>.`
- `CClothes::RebuildPlayerIfNeeded` after an entry/exit and after the resurrection logs
  `Stats: <caller>: CClothes::RebuildPlayerIfNeeded fat <old> -> <new> muscle <old> -> <new>.`
  when fat or muscle changed since the body was built (scenarios `stats-hunger`,
  `stats-hunger-respawn-body`).

## Colour survey (the original and the port from the same cameras)

`tools\colour_survey.ps1` (docs/notes/colour-survey.ru.md): the places of
`tools/colour_survey_places.txt` (heights above the ground) at noon, 20:00 and 23:00 in a clear
weather of the region. `-Original` takes the frames of the clean original with FrameCapture.asi
(its `ground` flag resolves the heights with `CWorld::FindGroundZForCoord` and the water level and
logs `Ground camera ...`; a borderless window, only when the user is not playing); `-Port` runs the
port once, off screen at 2560x1440, with `-SaSurvey=<shot file>`: the spectator moves to each
camera, the clock and weather are held as FrameCapture holds them, the HUD is hidden and after
`-SaSurveySeconds` (8) the frame is saved (`Saved/Screenshots/<-SaSurveyPrefix><name>.png`, log
`LogSaSurvey`: the timecycle values of each frame). `tools/colour_survey.py compare` writes
`build/survey/survey-<label>.html/.csv`: mean colour, luma and sharpness of the sky, middle and
ground bands and the road under the camera, the difference per channel and an
original | port | difference sheet per frame.

Diagnostics for its bisections: `-SaNoColourFilter` (no `CPostEffects::ColourFilter`; FrameCapture
`nofilter`), `-SaNoTimeCycleBoxes` (the timecycle boxes of the IPLs' `tcyc` sections not loaded).

```powershell
tools\colour_survey.ps1 -Original -Port -Label before
tools\colour_survey.ps1 -Port -Label after -Only 'grove|sm-apts'
tools\colour_survey.ps1 -Original -Port -Out build\survey-nofilter -Suffix -nofilter -Flags nofilter -Extra -SaNoColourFilter -Label nofilter -Only '^grove-noon'
```

## Interiors and mission audio (docs/notes/interiors.ru.md)

`LogSaInteriors` reports each entry/exit transition (`Interiors: entry/exit <name> started (spawn
<name>, warp|walk|vehicle or paired)` and `Interiors: entry/exit <name>: area <n> at x,y,z heading
<deg> (sky <n>)`) and, once each, the parts of the transition the host does not do. `-SaArea=N`
sets the starting `CGame::currArea`. Scenario `enter-cj-house` stands CJ in the CARLS marker
without scripts (the 0.5 s fade, the teleport into area 3 and a frame of the interior);
`cutscene-interior` plays intro1a in area 3 with frames at 3, 15 and 40 s (bug 203). The mission
audio commands log `Scripts: LOAD_MISSION_AUDIO <slot> <sound>.` and
`Scripts: PLAY_MISSION_AUDIO <slot> (event <id>).`

## Scenario sequences: several scenarios in one launch (docs/notes/scenario-sequence.ru.md)

`-SaScenarioSequence=<file>` runs the scenarios of the file one after another in one process. A
line of the file is `<name> TAB <seconds> TAB <the scenario's whole command line>` (the line a
single launch would have, without `-SaBootstrapSmokeSeconds=` and `-abslog=`; `#` starts a
comment). The process's own command line carries the engine's options (the same for every
scenario), `-SaContentRoot=`, the sequence and `-abslog=`. Between two scenarios the level is
opened again and the process-wide state returns to a fresh launch's; the host reads its options
through `SaCommandLine()`, the running scenario's line. The log marks each scenario with
`SaScenario: begin <name> (k of n, run g, s s): <line>` and `SaScenario: end <name> (<why>, ...)`;
a scenario the process cannot run (an engine option the process lacks, another
`-SaContentRoot=`/`-SaGameDir=`/`-SaHdRoot=`/`-SaNoHd`) is logged as refused, and the game exits
after the last one.

```
tools\run_scenarios.ps1 -Sequence                     compatible scenarios share launches (-SequenceSize 12)
tools\prove_scenario_sequence.ps1 -Alone              state-leak proof: each scenario twice in one
                                                      launch, then alone, compared
python tools\process_state_audit.py                   statics that a sequence would carry over
```

`run_scenarios.ps1 -Sequence` (serial or parallel) makes each launch a sequence of compatible
scenarios: the same `kind`, `nogpu` flag, engine options (every argument that is not `-Sa...`) and
content roots (`-SaContentRoot=`, `-SaGameDir=`, `-SaHdRoot=`, `-SaNoHd`). Per pool of games (the
`-Parallel` nogpu ones, the `-Gpu` drawing ones) a group goes into as many sequences as its share
of the pool's time, at most `-SequenceSize` scenarios each, longest first into the shortest. It
writes `build\scenarios\run\sequence-<k>\sequence.txt` (the sequence's own user files beside it),
splits `build\scenarios\sequence-<k>.log` into the scenarios' own logs (the lines after a
scenario's end, up to the next begin, are that scenario's) and checks them as before, with
`seq k` in the summary. `perf` scenarios, `"sequence": false` ones (with `"sequenceWhy"`), the ones
with `after` or that an `after` waits for, and refused ones run alone. When the game crashes or
hangs in a scenario, that one fails with `the sequence stopped in it` and the ones it did not reach
run again as a new sequence. `-NoSequence` runs every scenario alone.

## Garages and Pay'n'Spray (docs/notes/garages.ru.md)

`SaBootstrapGarages.cpp` loads the scene IPLs' `grge` lines at the first step, poses the garage door
objects and runs `CGarages::Update` after the pickups; the log category `LogSaGarages` writes the
door states (`Garages: <name> (type N) door A -> B, position, money, wanted`), the door objects
found (`door object N belongs to garage M (name)`), the respray colours and the messages. There
are no garage options. Scenario `payspray-idlewood`: the cheats give money and two stars, then the
car drives into the Idlewood Pay'n'Spray along `tools/routes/payspray.route`.

Vehicle upgrades (the mod shops, `SaVehicleUpgrades.cpp`): read at first use from
`maps/veh_mods/veh_mods.IDE`, `maps/VEHICLES.IDE` and `data/carmods.dat`, which the converter does
not write: the host reads `<content>/data/carmods.dat`, else `<-SaGameDir>/data/carmods.dat`, and
without it no model is an upgrade (a warning). The log category `LogSaVehicleUpgrades` writes each
upgrade added or removed (`Vehicle upgrades: <car> + <model> (replaced N), handling flags, nitro`)
and each part not ported, once. There are no options. Scenario `vehicle-upgrades-funhouse`: the
Funhouse cheat gives the new traffic cars hydraulics.

Motion evenness of the HUD and markers (bugs 307, 308): `-SaMarkerLog` logs every drawn frame's
blip cone (world position, its entity's, both projected to the screen, the alpha and the steps
since the markers' update), `-SaRadarLog` the radar's inputs (drawn player position, heading,
camera heading) and the centre of every radar blip sprite. `python tools/hud_motion_evenness.py
markers|radar <log> [--skip N] [--frames 60] [--sprite S] [--print]` fits a smooth curve through
60 frames and prints the jitter (RMS and largest residual) and the frames that repeat the one
before. Scenario `intro-marker-radar-log`.

The interface's draw cost (ADR 0170): the HUD, radar, text and menus are drawn as runs of triangles with one
texture each, one canvas item (one batch, one draw call) per run. CSV counters `HudBatches` and `HudTriangles`;
`-SaHudBatchLog` logs every 600 frames `HUD batches: <n> canvas batches (draw calls) a frame, <n> textures among
them, <n> triangles; most <n> batches in a frame`.


Event history (`docs/notes/ped_event_history.ru.md`): `IS_CHAR_RESPONDING_TO_EVENT`
(0x074F) queries the existing player or materialized ambient ped's core history.
Temporary events do not satisfy this query. A valid script ped without materialized
physics logs the unsupported history once in `LogSaScriptPeds` and returns false.
The quick-path check is `ctest --test-dir build/headless -C Release -R ped_event_history
--output-on-failure`; it does not compile or exercise the Unreal host forwarding.
