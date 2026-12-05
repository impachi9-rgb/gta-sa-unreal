# Standalone game rules

This is a standalone x64 game project, not an ASI plugin. The parent guide's
Win32, ASI packaging and plugin layout requirements do not apply here.
Preserve its rules for clear code, attribution and verified claims.

- Keep portable gameplay in `Source/SaGameCore`; it must build with CMake
  without Unreal, RenderWare, Windows headers or the original executable.
- Unreal presentation and platform integration belong in `Source/SaUnreal`.
- The CMake and Unreal builds compile the same gameplay source files.
- Keep original timing, integer widths and gameplay quirks until measured
  against an explicitly identified reference. Do not silently fix behavior.
- Preserve upstream attribution in adapted code. Do not assign third-party code a new license.
- Never ship original game assets. Read a user's content directory without
  modifying it; derived content and local manifests are ignored by Git.
- Tests for extracted gameplay cover behavior and edge cases. Distinguish
  headless checks from Unreal compilation, runtime and performance checks.
- Planning documents may describe future work, with explicit completion gates.
- Windows is first; avoid unnecessary dependencies blocking native Linux.

# Who this file is for

Everything up to "Maintainer and coordinator only" applies to every contributor and every agent:
an outside contributor's agent, a maintainer's feature session, the coordinator. The last section
is for the project owner's machine and sessions only. You are a maintainer session when your brief
says so or `git remote get-url origin` names `sonochiwa/sa-unreal`; otherwise you are an outside
contributor's agent: never run the steps of that section (GPU lock, build slots, nightly runs,
batches, publishing, Discord, merging), and never act as the coordinator. A newcomer's agent starts
with [`ONBOARDING.md`](ONBOARDING.md).

Code, comments, commit messages, issues and pull requests are in English; notes under `docs/` are
in Russian. Talk to your human in their language.

Where things are:

- `docs/bootstrap.md` — build and launch; `docs/notes/<system>.ru.md` — one note per ported
  system (addresses, what is ported, what is not, deviations); `docs/adr/` — decision records;
  `docs/setup-times.md` — measured setup times of both contributor paths; `docs/backlog.md` — how
  the GitHub Issues backlog is labelled and claimed.
- Local paths are named, not written: `%SA_GAME_DIR%`, `%SA_REFS_DIR%` and the others come from
  the environment or `~/.sa-unreal/paths.json`; `python tools/sa_paths.py` prints them
  (docs/bootstrap.md, "Local paths"). Never write a path of your machine into the repository.
- The executable: `gta_sa.exe` 1.0 US (SHA-256 `237dcd1b…e0e059`), the contributor's own copy,
  `%SA_GAME_DIR%\gta_sa.exe`. A virtual address in `.text` is at file offset `VA - 0x400C00`.
  The game folder and the converted content are read-only.
- **Start every port from gtasa-pc-matching** (https://github.com/Almamu/gtasa-pc-matching, GPL-3.0;
  a local clone is `%SA_REFS_DIR%\gtasa-pc-matching`; the owner's decision, 2026-12-03, ADR 0181).
  It is a byte-matching decompilation of GTA SA 1.0 PC: C++ sources that compile with the original
  compiler (VS.NET 2002) back into the executable byte for byte, every function (about 18 600,
  game and RenderWare) in the original file layout, with names for functions and data. That makes
  it stronger than gta-reversed: its code is the exe's own logic by construction, not a
  reimplementation, so read it first, and use it as the main source of names, structure and code
  to adapt. Its base is the 1.0 **compact** executable, made from our cracked 1.0 US `gta_sa.exe`
  with the same section layout, so its addresses are our 1.0 US addresses (500 functions the
  crack moved keep their entry and have their code in `.HOODLUM`). `tools/matching_source.py
  <address|name>` prints a function's source; `data/compact-to-us.txt` (`tools/compact_map.py`,
  docs/notes/gtasa-pc-matching.ru.md) has every name and source file. The port cites the 1.0 US
  address, as always.
- Use the other reverse-engineering work directly as well (ADR 0174):
  gta-reversed (https://github.com/gta-reversed/gta-reversed; a local clone is
  `%SA_REFS_DIR%\gta-reversed`), re3/reVC, plugin-sdk, MTA:SA, SilentPatch and the others in
  [`docs/sources.md`](docs/sources.md). Their code, structure and expressions may be read, adapted
  and copied into the port; start from them instead of re-deriving a function that is already
  reversed. No `THIRD_PARTY_NOTICES.md` entry is needed; keep any attribution the upstream code
  carries and do not give third-party code a new license. The executable stays the reference for behaviour: adapted code keeps the exe's
  widths and order of operations and is proven by the oracle like any other port; where upstream
  and the executable disagree, the executable wins and the note says so. Oracles that pin an
  upstream revision read the pinned checkout (`SA_GTA_REVERSED_ROOT`).
  `docs/references.ru.md` lists the other reference repositories and when each is worth opening.
- Reading the executable: the MCP server `sa-exe` (`tools/exe_mcp.py`, a Ghidra analysis)
  decompiles a function by address or name, lists references to it, disassembles and reads
  constants; structures are typed from plugin-sdk. `port_status` lists a function's callees and
  where the port already cites each. Without MCP but with its Ghidra data (`SA_TOOLS_DIR`):
  `tools/exe_mcp.py --call decompile 0x540390`, `tools/exe_names.py --find Name`,
  `tools/port_coverage.py --missing CClass`. With Capstone only (the quick path),
  `tools/exe_disasm.py <gta_sa.exe> 0x540390`.
- `Content/` is not in Git. It exists only after step 0 (`tools\setup_content.ps1`) in a main
  checkout; the editor scripts `tools/ue_*.py` change its assets in place. A git worktree has no
  `Content/` and cannot package.

# Porting a feature

The executable is the source of truth. Read the function in gtasa-pc-matching first (the
byte-matching decompilation, ADR 0181), then gta-reversed, re3/reVC and the other
reverse-engineered projects: they give you names, structure and code to adapt; when they
and the executable disagree, the executable wins and the note says so. Read the function in the executable before writing it: decompile it for
the structure, then confirm float widths, rounding and the order of operations
in the instructions. To find code nobody has named, go from a string or a
global to its references and from there to the function. Decompiler output is
a reading aid, never the proof; the oracle is.

The port is x64 and portable; the executable is 32-bit. Port what a function
computes, not its memory layout: no struct offsets, no pointers stored in
32-bit fields, no `this`-relative arithmetic. Where the executable keeps a
pointer or a pool handle in an integer (script variables, saves), the core
keeps an explicit fixed-width handle. Integer and float widths of the
arithmetic stay exactly as in the executable (`std::int32_t`, `float`), never
`int`, `long` or `size_t` where the width matters.

1. Core first. The logic goes into `Source/SaGameCore` as plain state and
   functions that take their inputs explicitly: per-ped or per-vehicle state, no
   singletons, no Unreal types. Keep the executable's order of operations,
   float widths and rounding; cite the address next to each ported function.
2. An oracle proves it. `tools/prepare_<feature>_oracle.py` runs the
   executable's own functions in Unicorn over generated cases and writes a
   fixture; `tests/<feature>_comparison.cpp` runs the port on the same cases and
   compares bit for bit. The path comes from a CMake cache option
   `SA_<FEATURE>_EXE`; with an empty path the test is skipped. Start a new set
   with `python tools/new_oracle.py <feature>`: it writes the script, the
   comparison and `cmake/<Feature>.cmake` after `money` (shared pieces in
   `tools/exe_oracle.py` and `tests/OracleFixture.h`, the x87 control word `0x7F`
   as the game runs it, `sa_add_oracle` from cmake/Oracles.cmake), and the module
   registers itself with a `# sa-feature` line (cmake/Features.cmake), so
   `CMakeLists.txt` is not edited. For bigger state, see `pickups` with
   `tests/pickups_behavior.cpp`. The fixture is a build step, never a configure
   step. Break the port on purpose in 3–5 places, each a different
   real risk (rounding, width, signedness, overflow, call order, aliasing,
   ownership; 5–8 for a risky port; a break that does not compile is no catch),
   confirm the oracle notices, and name each break in one line in the report.
3. Then the host. `Source/SaUnreal` feeds the core from the game and draws the
   result: one `SaBootstrap<Feature>.cpp` beside the others, a log category, and
   command-line options for unattended checks (`-Sa<Feature>...`), documented in
   `docs/bootstrap.md`.
4. The simulation runs at a fixed 30 Hz step and is drawn at any frame rate by
   interpolation; input, camera look, HUD and menus run in real time. Nothing
   may depend on the frame rate.
5. No silent workarounds. If something of the executable is not ported, the
   code logs it once and the note lists it. A deliberate difference from the
   executable exists only behind an explicit option and is written down as a
   deviation; "looks about right" is not a reason to change a formula.
6. Write `docs/notes/<feature>.ru.md`: addresses, what is ported, what is not,
   deviations, what was checked and what was not.
7. Record decisions: every deviation from the exe, optimization, new tool or rejected approach
   gets a record in `docs/adr/NNNN-<slug>.ru.md` (template `docs/adr/0000-template.ru.md`:
   context, decision, alternatives rejected and why, measured result, how to switch back, where
   the code is) and a line in `docs/adr/README.ru.md`. A port that follows the exe and an
   established pattern (host services, explicit handles) is no new decision: its note cites the
   earlier ADR. An outside contributor names a new ADR `docs/adr/new-<slug>.ru.md` and leaves the
   index alone; the number and index line are given at merge (ONBOARDING.md, section 4).
8. Attribute the model. Every commit names the model that wrote it in a trailer:
   `Co-Authored-By: <model> <noreply@...>` as Claude Code writes it (for example
   `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`), or `Model: <model>, <effort>`
   (for example `Model: GPT Sol, high`). The owner decides how carefully to review from it.

What a contributor checks, and what it does not:

- It builds the core (`cmake --build build/headless --config Release`) and runs its own oracle
  and tests (`ctest -R <feature>`). An outside contributor also runs the whole headless `ctest`
  once before the pull request. It does not package, and does not build Unreal or launch the game
  unless the task needs the engine and the contributor is on the full path (ONBOARDING.md).
- The editor target builds SaGameCore as a DLL (`SA_CORE_API` is `dllexport`), the game target
  links it statically, so an export error in a core header (a non-copyable member of an exported
  class, a `static constexpr a = 1, b = 2;` list) breaks only the editor. The headless build
  compiles the public headers as that DLL interface (`sa_core_dll_interface_check`,
  `cmake/CoreDllInterface.cmake`) and fails on both; give such a class deleted copy and defaulted
  move members, one declarator per static member. It does not link: a core type or function
  SaUnreal calls without `SA_CORE_API`, or an engine type Engine does not export, fails only the
  editor's link.
- Logic is checked in core tests first (seconds, `ctest`); a scenario is added only for what needs
  the engine (drawing, input, host wiring), with `kind` (`perf`/`visual`/`logic`), `nogpu` when it
  passes under `-nullrhi`, and `covers` (path globs of the systems it proves). See
  `docs/notes/testing-flow.ru.md`.
- An unattended launch of the game for a check is `-RenderOffscreen`: it never opens a window.
  To look at the game (frames of the port, a place, time and weather, frames of the original and
  comparing them), see [`docs/visual-checks.md`](docs/visual-checks.md).
- UnrealBuildTool allows one instance per machine. On `ConflictingInstance` wait and retry; it is
  not a code error.
- When the same approach has failed three times, stop and report what was tried instead of a
  fourth variation.
- A script worth running twice goes into `tools/`, not into a scratch folder.
- When you catch yourself working around a missing tool (computing by hand, judging by eye,
  guessing from data what could be measured), say so in the report and name the tool that would do
  it properly. The owner wants the tool built rather than the workaround repeated.

- Stay up to date with the project the careful way: fetch and read what changed, merge
  `upstream/main` into your branch only on a clean tree, never rebase or force-push an open
  PR's branch, stop on a conflict, and rerun your checks afterwards (ONBOARDING.md, section 6).
  Merge only when the update matters to the task (a conflict, files or headers it uses, build
  files, rules, CI); unrelated commits do not block a checked PR.

Finishing a piece of work:

- Commit everything to the branch, each commit with the model trailer (step 8 above).
- Do not merge into `main`. Do not edit `docs/status.ru.md`, `docs/bugs.ru.md` or
  `docs/changelog.ru.md`: the coordinator keeps them.
- Delete what you created outside the repository (scratch scripts, logs, test saves). Build output
  inside the worktree goes with the worktree.
- Report in a few lines: the commit hash, what the oracle and the builds showed, and what was not
  checked. Do not describe unverified behaviour as working.
- Publish completed work as a regular pull request (`gh pr create`, without `--draft`) after
  the required local checks pass. Publication means the author considers the PR ready to merge;
  CI must pass before merging. There is no separate human diff-reading or approval gate and no
  mandatory draft stage. Review happens during integration into `main` and may be done by an
  agent; a green check does not itself merge the PR.
- Fill `.github/pull_request_template.md`: what changed, the exe addresses, the oracle output
  and how many deliberate breaks it caught, what was not checked, `Closes #<issue>`, and the
  required **Model** line with the agent tool (ONBOARDING.md, step 5).

# Maintainer and coordinator only

Outside contributors: stop here. This section describes the owner's machine (its folders, its GPU,
its scheduled tasks, its Discord bot) and how the owner's sessions are organised. Running any of it
elsewhere fails or does harm.

How the owner's work is organised:

- The owner's sessions answer the user in Russian.
- One session is the coordinator: it talks to the user, keeps `docs/status.ru.md` and
  `docs/bugs.ru.md`, merges branches and builds the package. Every feature or non-trivial fix is
  done in its own session (or by Codex in a `codex/*` branch) that starts from a short brief plus
  this file, works in its own worktree on `agent/<name>`, reports a commit hash and is deleted
  after the merge. A maintainer session started with a brief for one feature is a feature session;
  a maintainer session without one is the coordinator.
- `docs/status.ru.md` — what is merged and how far it was checked; `docs/bugs.ru.md` — bugs the
  user reported and open work.
- The executable on this machine: `%SA_GAME_DIR%\gta_sa.exe` (1.0 US), with the converted content
  the game reads in `%SA_GAME_DIR%\content`. That whole installation is read-only.
- gta-reversed here is updated daily; the pinned checkout is `_refs\gta-reversed-pinned`.
- Do not deploy this project into the Resource System reference installation.

What a maintainer feature session checks, beyond the contributor rules:

- Only when its brief asks for it does it compile the Unreal target (`SaUnreal Win64 Development`)
  with `tools\build_branch.ps1` after `git merge main` and committing: it builds the branch
  incrementally in a build checkout of its own, `..\sa-unreal-builds\<branch>`, seeded from main's
  build (1-2 min instead of a full 10-min build in the worktree). For off-screen runs, use the exe
  it produces in that checkout's `Binaries\Win64`. After the merge the coordinator removes the
  slot with `tools\build_branch.ps1 -Remove <branch>`.
- Token budget (the user asked for it): a session writes the code, runs only its own core tests and
  oracle, builds the Unreal target once, and reports in 5-8 lines. No frames of the original
  unless the question cannot be settled otherwise; the coordinator merges a batch of branches,
  builds, packages and runs the scenarios once for all of them, and fixes what breaks on main in
  one small session.
- Write now, verify once (the user asked for it, 2026-11-24): a feature session writes the code,
  its core tests, oracle cases and new scenarios, builds the headless core and runs only its own
  core tests, and commits. It does NOT build the Unreal target, does not package and does not
  launch the game, not even its own scenarios, unless its brief says so. The coordinator merges
  branches as they report and does not build or test per batch: only after about 50 merged fixes
  since the last verification (or when the user asks) it builds Unreal (both targets:
  `tools\build_branch.ps1 main -Target SaUnreal,SaUnrealEditor`; only the editor sees the core
  as a DLL, and a fresh clone's developer flow needs it) and packages once, runs
  `ctest` and the scenarios once (`tools\run_scenarios.ps1 -Parallel 8`), and gives the
  regressions to one fix session that bisects them by builds. A package for the user to play is
  built only when the user asks for one.
- It does not run the full `ctest`, does not package and does not launch the game, unless its brief
  says so. Those are slow; the coordinator runs them in batches and asks the user first.
- Off-screen game runs take the GPU lock (`tools/gpu_lock.ps1`, dot-sourced by every run script
  before it starts the game): one game on the GPU at a time, also waiting for the user's game.
  A new script that starts the game dot-sources it too.
- Builds, cooks and off-screen runs use Normal priority (the user asked for it; never
  BelowNormal). Nothing may open a visible window: if a launch is allowed, it is
  `-RenderOffscreen` only.
- The coordinator adds the merged result to `docs/changelog.ru.md`, the user-facing story of what
  the port does better than the original.

## Coordinating

- A complaint from the user goes into `docs/bugs.ru.md` first, then into work.
  When it turns on "is it like this in the original", get a real frame of the
  original before concluding; reasoning from data alone has been wrong twice.
- Start each feature in a fresh session with its own worktree and a brief of a
  few lines: the task, the functions of the executable, what done looks like,
  and which files other running sessions are editing. The rules above are not
  repeated in the brief.
- When a session reports, look at its diff, merge the branch with `--no-ff`,
  compile, then delete the session with its worktree and remove any temporary
  files. Record the merge in `docs/status.ru.md`. After each batch of merges run
  `tools\cleanup_merged.ps1`: build slots and worktrees of merged branches take 2-5 GB each
  and once filled drive D. A conflict in
  `tools/scenarios.json` is resolved with `python tools/merge_scenarios.py`. ADRs: merge with
  `git merge --no-ff --no-commit <branch>`, run `python tools/merge_adr_index.py` (keeps both
  sides of a conflict in `docs/adr/README.ru.md`, reports numbers used twice, and gives each
  `docs/adr/new-<slug>.ru.md` the next free number, its title, links and index row through
  `tools/adr_numbering.py`; `--dry-run` shows the plan), check `git diff --cached`, commit.
- After each batch of merges refresh the local wiring list, `python tools/core_host_usage.py
  --write docs/wiring.ru.md` (what is ported but not called by the game), and the backlog's
  **In game** lines, `python tools/sync_backlog.py` (open and closed issues; closed ones stay
  closed). Wiring work is not filed as claimable issues: it stays in that list.
- The progress site and its Discord post need nothing from the coordinator: every push to `main`
  recounts and deploys them on GitHub (`.github/workflows/pages.yml`, ADR 0160).
  `tools\preview_progress.ps1` shows locally what the next push would publish. After the
  sa-exe Ghidra analysis changes, refresh `data/exe-functions.txt` with
  `python tools/export_exe_functions.py` and commit it (docs/bootstrap.md).
- Development happens in the public repository `sonochiwa/gta-sa-unreal` (`origin`, since
  2026-12-02): run `python tools/public_audit.py --tree` before each push (CI runs it too,
  `.github/workflows/audit.yml`), then push `main` (`git push origin main`). Commits in this
  checkout are signed with the owner's GitHub noreply address (`git config user.email`); never
  commit with a personal address. Session branches are not pushed: they are merged locally.
  Outside contributors' pull requests are merged on GitHub or locally with `--no-ff`; pull `main`
  before each batch. The private `sonochiwa/sa-unreal` (`archive`, local branch `archive-main`)
  keeps the history up to 2026-12-02 and is not pushed to any more; `tools\publish_public.ps1` is
  obsolete. `Content/` and packages are not in Git.
- Never merge while a build is running: the build fails. After a merge that
  changes headers, delete `Intermediate\Build\Win64\UnrealGame\Inc\SaUnreal\UHT`
  before building.
- Package with `tools\package.ps1`: code only (`-skipcook -skippak`, 1-2 min)
  by default, `-Full` (cook and pak, 7-10 min) after changes in `Content/`,
  `Config/` or the plugins.
- Packaging (`BuildCookRun` into `build\package-play`), the full `ctest` and
  off-screen game runs are done per batch of merges, without asking (the user
  allowed it); list in `docs/status.ru.md` what a batch left unchecked. Per batch the
  coordinator runs `tools\run_scenarios.ps1 -Changed -Base <main before the batch>` (parallel,
  minutes); the full set runs every night at 04:00 (scheduled task "SA-Unreal nightly
  scenarios", `tools\nightly_regression.ps1`, summary `build\scenarios\nightly-<date>.txt`), and
  the coordinator reads that summary at the start of a session instead of running the full set
  itself. A full run by hand (`tools\run_scenarios.ps1 -Parallel 8`, ~17 min; without
  `-Parallel` it is the serial reference run, ~95 min, which is the nightly one) only
  after changes that touch everything (engine config, streaming, the GameMode step). The user
  launches the game with `build\package-play\Play.cmd`.
- Frames of the original are kept: a session saves them under the main checkout's
  `build\original-frames\<bug>\` (git-ignored), never only in its worktree, which is deleted
  after the merge.
- To compare with the original on screen, launch the clean original
  `%SA_ORIGINAL_DIR%` (borderless window), only when the user is not
  playing something else. It is ours to configure: plugins, limiters, cheat menu.
- Run at most 3-4 feature sessions at once.
- Pull requests from outside contributors: read the diff, weigh the **Model** line and the
  trailers, rerun the oracle and the whole `ctest` on this machine, merge with `--no-ff` like a
  session's branch.
- `docs/setup-times.md` holds the measured setup times quoted by `ONBOARDING.md`, `README.md` and
  the Discord posts: when step 0 or the headless build gets faster, update that file, not the
  copies.
