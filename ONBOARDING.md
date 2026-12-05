# Onboarding: for the agent

This file is written for you, the AI agent (Claude Code, Codex or another agent with a terminal
and file access). A human has asked you something like "Read ONBOARDING.md and help me
contribute". Walk them through the steps below in order. Talk to the human in their language;
everything you write into the repository (code, comments, commits, the PR) is in English,
except the notes under `docs/`, which are in Russian (`AGENTS.md`; an English note is accepted).

Ground rules while you do it:

- Never ask for, copy, upload or commit game files. The human's `gta_sa.exe` and game folder are
  read only. Nothing converted from the game goes into Git, an issue, a PR or a chat.
- Installers that need administrator rights (Visual Studio Build Tools) show a UAC prompt: tell the
  human before you start one, and let them approve it. Sign-ins (`gh auth login`) are the human's.
- Report what you measured, not what you expect. If a step fails three times the same way, stop
  and tell the human what you tried.
- Everything in [`AGENTS.md`](AGENTS.md) up to the section "Maintainer and coordinator only"
  applies to you. That last section is for the project owner's machine; never run its steps
  (GPU lock, nightly runs, publishing, Discord, merging, packaging for players).

## 1. Ask which path

Ask the human one question, and explain the difference in two lines:

| | Quick path (no Unreal) | Full path (the game) |
| --- | --- | --- |
| What you can work on | Gameplay ported from `gta_sa.exe` into the portable core, proven by oracles and core tests | Everything, including the Unreal host, rendering, audio output, input and in-game behaviour |
| Needs | Windows, own GTA SA 1.0 US (`gta_sa.exe` only), Git, Python 3.11+, CMake, VS 2022 Build Tools (C++) | All of the quick path, plus Unreal Engine 5.8.4, the .NET Framework 4.8 Developer Pack and a whole GTA SA 1.0 US installation |
| One-time setup | About 30 min, mostly the Visual Studio download | About 1 hour on a fast 8-core PC, 2–3 hours or more on a slower one: step 0 converts, imports and cooks the game |
| Disk | About 10 GB (Build Tools ~8 GB, build ~2 GB) | About 31 GB for the project, plus Unreal (~60 GB) and the quick path |

The measured times, and the machine they were measured on, are in
[`docs/setup-times.md`](docs/setup-times.md). Quote them from there; do not guess new ones. Most
people should start with the quick path: most open tasks are core ports, and the full path can be
added later on the same clone.

## 2. Set up the machine

### Both paths: the clone

1. Git and the GitHub CLI: `git --version`, `gh --version`. Missing ones:
   `winget install --id Git.Git -e` and `winget install --id GitHub.cli -e`. Then the human runs
   `gh auth login` themselves.
2. Fork and clone: `gh repo fork sonochiwa/gta-sa-unreal --clone --remote`. This makes `origin`
   the human's fork and `upstream` the project. Work in that folder from now on.
3. The game: ask the human for the folder of their GTA San Andreas **1.0 US** installation. Check
   the executable, read only:

   ```powershell
   (Get-FileHash "<game folder>\gta_sa.exe" -Algorithm SHA256).Hash
   ```

   It must be `237DCD1B36CB3B552F8B9968FD3E6478C6B6F724A71BD4F70DF409ED2EF0E059` (1.0 US,
   14 383 616 bytes). Every oracle is pinned to this file. Any other hash (1.01, 2.0, Steam,
   the Definitive Edition, a cracked or patched 1.0) will not work; tell the human so and stop
   there. Do not help find another copy.
4. Record the path once, so every tool finds it: create `%USERPROFILE%\.sa-unreal\paths.json`
   (start from `tools/sa_paths.example.json`) with at least

   ```json
   { "SA_GAME_DIR": "<game folder, forward slashes>" }
   ```

   `python tools/sa_paths.py` prints what the tools now resolve.

### Quick path

1. Python 3.11 or newer: `python --version`. Missing: `winget install --id Python.Python.3.13 -e`
   (about 30 MB, a minute or two). Then
   `python -m pip install -r tools/requirements.txt` (Unicorn and Capstone, about 20 MB).
2. Visual Studio 2022 Build Tools with the C++ workload. Check first: if
   `& "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`
   prints a path, it is installed. Otherwise, after telling the human about the UAC prompt and the
   download:

   ```powershell
   winget install --id Microsoft.VisualStudio.2022.BuildTools -e --override "--quiet --wait --norestart --add Microsoft.VisualStudio.Workload.VCTools --add Microsoft.VisualStudio.Component.Windows11SDK.26100 --includeRecommended"
   ```

   Roughly 2–3 GB to download and 7–9 GB on disk; 15–40 minutes depending on the connection and
   the disk. The full Visual Studio 2022 with "Desktop development with C++" works as well.
3. CMake 3.24 or newer: `cmake --version`. The Build Tools above include one (open a new terminal
   after installing them), or `winget install --id Kitware.CMake -e`.
4. Configure, point the oracles at the game, build, test:

   ```powershell
   cmake -S . -B build/headless -G "Visual Studio 17 2022" -A x64
   tools\configure_oracles.ps1 -Game "<game folder>"
   cmake --build build/headless --config Release --parallel
   ctest --test-dir build/headless -C Release -j 8
   ```

   `configure_oracles.ps1` sets every `SA_<FEATURE>_EXE` option to the human's `gta_sa.exe`.
   Without converted content it leaves empty the comparisons that also read game data
   (collision, paths, vehicles, animations and the like, and a few that look for `content\`
   next to the executable), and without the game's `audio\` folder the audio data checks; those
   tests are not built or are reported as skipped, and the script lists them. The first build
   also produces every oracle fixture by running the executable's functions in Unicorn, so it
   takes longer than the later ones (about 5.5 minutes on 16 threads; see `docs/setup-times.md`).
5. Verified when `ctest` reports no failure. With `gta_sa.exe` alone that was 284 tests, 277
   passed, 7 skipped, 105 executable comparisons run (the numbers grow as ports land). Tell
   the human how many tests passed, how many were skipped, and how long the build took.

Optional, for reading the executable comfortably:

- `python tools/exe_disasm.py "<game folder>\gta_sa.exe" 0x540390 40` disassembles with Capstone
  and needs nothing else. A virtual address in `.text` is at file offset `VA - 0x400C00`.
- The `sa-exe` MCP server (`tools/exe_mcp.py`, configured in `.mcp.json`) decompiles by address or
  name, lists references and reads constants. It needs Ghidra 12.2, a JDK 25, a Python venv with
  pyghidra and a one-time analysis of the executable (about ten minutes); about 1.5 GB and 30–45
  minutes in all. Its docstring and `docs/references.ru.md` describe the setup. Offer it, do not
  require it.

What the quick path cannot check: anything that needs Unreal (the host in `Source/SaUnreal`,
scenarios, drawing, input, sounds playing) and the comparisons that read converted content. To run
those comparisons without Unreal, convert the game once (step 0 without the import and the
package, about 15 minutes, 3 GB; it builds the converter with the same Build Tools):

```powershell
tools\setup_content.ps1 -Game "<game folder>" -SkipImport -SkipPackage
tools\configure_oracles.ps1 -Game "<game folder>" -Content "<repository>\..\sa-content\content"
```

and add `"SA_CONTENT_ROOT": "<that content folder>"` to `paths.json`.

### Full path

Do the quick path first; then:

1. Unreal Engine **5.8.4** from the Epic Games Launcher, installed under
   `C:\Program Files\Epic Games\UE_5.8` (several scripts expect that folder). The human installs
   it; it needs an Epic account.
2. The .NET Framework 4.8 Developer Pack:
   `winget install --id Microsoft.DotNet.Framework.DeveloperPack_4 -e`.
3. Step 0, from the clone's main folder (not a git worktree: a worktree has no `Content\`):

   ```powershell
   tools\setup_content.ps1 -Game "<game folder>"
   ```

   It checks the executable, builds the converter, converts into `..\sa-content`, imports into
   `Content\` in 25 steps and cooks a package. It resumes where it stopped and skips steps that are
   up to date. Tell the human the time from `docs/setup-times.md` before starting, and say plainly
   that a slower CPU or a hard disk can take several times longer. Run it in the background and
   do not start other heavy work meanwhile.
4. Verified when the human starts the package and it draws the world:
   `build\package-play\Play.cmd "<Out>\content" "-SaGameDir=<game folder>"`. Details:
   [`docs/bootstrap.md`](docs/bootstrap.md), "Step 0".
5. To look at the game yourself (off-screen frames of the port at a chosen place, time and
   weather, scenarios, frames of the original and comparing them), follow
   [`docs/visual-checks.md`](docs/visual-checks.md).

## 3. Pick a task

The backlog is the project's GitHub Issues; [`docs/backlog.md`](docs/backlog.md) explains the
labels and how issues are sized.

1. List open issues that nobody has taken and that fit the path. Issues are labelled `quick`
   (core and oracle only) or `full` (needs Unreal or converted content), and `size:S/M/L`:
   `gh issue list --repo sonochiwa/gta-sa-unreal --label free --label quick` (or `--label full`).
2. If an issue has neither label, read which files it names: `Source/SaGameCore` and `tests/`
   only is the quick path; `Source/SaUnreal`, `Content/`, `Config/` or `tools/scenarios.json` is
   the full path. For a first task prefer `size:S`.
3. Find the consumer before you choose: which host code (`Source/SaUnreal`) calls the system, or
   would call it. `python tools/core_host_usage.py <System>` shows whether the host already reaches
   it. Prefer, in this order: a fix of core the game already calls; finishing a system the host
   already uses; a new piece with a named caller; an isolated port with none. A core port without a
   caller is not a finished game mechanic: say so in the PR and name the host code that should
   call it. Size is not only bytes: a short wrapper that needs a new set of host services can cost
   more than a long function on an existing call path.
   Show the human two or three candidates with a line each, with their consumer, and let them
   choose. If the human allowed you to work on your own, choose yourself.
4. Claim it by commenting `/claim` on the issue:
   `gh issue comment <number> --repo sonochiwa/gta-sa-unreal --body "/claim"` from PowerShell.
   From Git Bash prefix it with `MSYS_NO_PATHCONV=1`: otherwise Git Bash rewrites `/claim` into a
   Windows path (`C:/Program Files/Git/claim`), the bot ignores the comment, and the issue stays
   `free`. Check that the bot answered before you start. The bot assigns
   the human and moves the label from `free` to `claimed`. The claim lasts 7 days and is renewed
   by comments on the issue or a linked PR; `/unclaim` releases it. If the claim is refused
   (already taken, or the human has one open), pick another.
5. Branch from a fresh upstream `main`:
   `git fetch upstream; git switch -c feature/<short-name> upstream/main`.

## 4. Do the work

Follow [`AGENTS.md`](AGENTS.md): the executable is the source of truth, the core first, an oracle
proves it, then the host (full path only). In short, for a core port:

1. Read the function in gtasa-pc-matching first (https://github.com/Almamu/gtasa-pc-matching, the
   byte-matching decompilation, ADR 0181; its compact-exe addresses are our 1.0 US addresses,
   `tools/matching_source.py <address|name>` prints the source), then in the executable (MCP or `tools/exe_disasm.py`). gta-reversed
   (https://github.com/gta-reversed/gta-reversed), re3/reVC and the other projects in
   `docs/sources.md` may be used directly: adapt their code, record where it came from (project,
   revision, file) and keep their attribution (ADR 0174). The executable stays the source of truth:
   the oracle proves the result against it. Some functions are only a `jmp` into the copy-protected section at
   0x156xxxx; follow the jump. Code there may call a protection helper that runs `push ss` /
   `pop ss`, which Unicorn cannot execute: step over that pair in the oracle (the trap flag is
   clear in a normal run) and say so in the note.
2. Port it into `Source/SaGameCore` with the address next to it; integer and float widths, the
   order of operations and the rounding as in the executable.
3. Generate the oracle set: `python tools/new_oracle.py <feature> --title "CFoo::Bar" --address
   0x5A1B20` (`--source`/`--header` name the port's new `.cpp` and header; `--dry-run` prints the
   files). It writes `tools/prepare_<feature>_oracle.py` (exe check, x87 precision `0x7F`, memory,
   fixture writer, from `tools/exe_oracle.py`), `tests/<feature>_comparison.cpp` (fixture reader
   and mismatch report, `tests/OracleFixture.h`) and `cmake/<Feature>.cmake` with its
   `SA_<FEATURE>_EXE` option and `sa_add_oracle`. The module registers itself with its
   `# sa-feature` line (`cmake/Features.cmake`): do not add an `include()` to `CMakeLists.txt`; if
   it uses another module's targets, write `# sa-feature after <Module>`. Fill in only the TODOs:
   the cases and what the executable computes for them in the script (expected values come from
   the executable, never from the port), and the port call in the comparison (until then it
   fails). Replace a callee by `ExeOracle.service` only for host services (allocation, files,
   rendering). An oracle whose CMake block also needs a `*_DATA` or `*_CONTENT` option is not
   built on the quick path. After adding a new `SA_<FEATURE>_EXE` option, run
   `tools\configure_oracles.ps1` (it configures the build itself; no separate `cmake -S` before
   it).
4. Build, run your own tests (`ctest --test-dir build/headless -C Release -R <feature>`), then
   break the port on purpose and confirm the oracle notices: **3–5 breaks**, each on a different
   real risk (rounding or float width, a signed/unsigned boundary, an overflow, the order of
   callbacks, aliasing, ownership); 5–8 for a risky port. More only when a break slipped through
   and you added cases for it. A break that does not compile is not a catch. Do not break every
   setter or forwarding wrapper, and do not aim for a count. Name each break in one line in the PR
   so a reviewer can repeat it. Undo the breaks.
5. Write `docs/notes/<feature>.ru.md`: the one place for sources, addresses, quirks, results and
   limits. An ADR only for a real decision: a deviation from the executable, or a new contract with
   the host that no earlier ADR covers. A port that follows the executable and an existing pattern
   (host services like ADR 0202) needs none; cite the earlier ADR in the note instead. Name a new
   ADR `docs/adr/new-<slug>.ru.md` and do not edit `docs/adr/README.ru.md`: the maintainer gives it
   its number and index line when merging, so parallel PRs do not fight over the next number.
6. Run the whole `ctest` once before the PR: nothing you did may break another test. Once this
   final gate (build, `ctest`, `python tools/public_audit.py --tree`) has passed, do not repeat it
   unless files changed since.

A small port with an oracle typically takes 20–60 minutes of agent time once the machine is set
up; a whole system takes several sessions. If the task grows well past that, tell the human and
suggest splitting the issue.

## 5. Open the pull request

1. Commit with the model in a trailer. Claude Code writes
   `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>` (with the model it actually runs);
   other tools add `Model: <model>, <effort>` (for example `Model: GPT Sol, high`). The owner uses
   it to decide how carefully to review.
2. Push to the fork: `git push -u origin feature/<short-name>`.
3. Fill [`.github/pull_request_template.md`](.github/pull_request_template.md) into a file and,
   after the required local checks pass, open a regular PR against the project:

   ```powershell
   gh pr create --repo sonochiwa/gta-sa-unreal --base main --head <github user>:feature/<short-name> --title "<what it does>" --body-file pr-body.md
   ```

   Every section of the template is filled, briefly: what changed, the exe addresses, the consumer
   (which host code calls it, or none), the oracle output and the deliberate breaks it caught, what
   was **not** checked, `Closes #<issue>`, the **Model** and the agent tool. Details live in the
   note; the PR links it instead of repeating it. A check fails the PR unless the body has a filled
   `Model: <value>` line (an empty template line, `TODO`, `?` or `n/a` fail).
   Delete `pr-body.md` afterwards; it is not committed.
4. Publication means the author considers the PR ready to merge. Do not add a draft stage or wait
   for a human to read the diff or approve publication. Share the PR link and validation results.
   `Closes #<issue>` moves the issue to `in review` immediately for a regular PR.
5. Follow CI and fix failures by pushing to the same branch. Required checks must pass before
   merging; local executable-oracle results remain required because CI has no game executable.
   Review happens during integration into `main` and may be done by an agent. Publication and
   green checks do not automatically merge the PR; contributors still do not merge their own work.

## 6. Stay up to date

The project moves every day: new code, and sometimes new rules in `AGENTS.md` or this file. Check
for updates, carefully, so nothing of the human's is lost:

- **When.** At the start of every new conversation in this clone, before you pick the next task,
  and right before you open or update a pull request. Not in the middle of a build or a test run.
- **Merge only when it matters.** Before a pull request, fetch and read what changed, but merge
  `upstream/main` into a task branch only when: GitHub reports a conflict, the update touches
  files or core headers your task uses, `cmake/` or `CMakeLists.txt` changed, the rules changed in
  a way that affects your work, or CI asks for it. Unrelated new commits (other systems, the
  Unreal host, documents) do not block a checked PR; the maintainer merges it onto the current
  `main` and reruns the checks.
- **Look first, change nothing.** `git fetch upstream`, then
  `git log --oneline HEAD..upstream/main` (what is new) and
  `git diff --stat HEAD...upstream/main -- AGENTS.md ONBOARDING.md` (did the rules change). If
  `AGENTS.md` or this file changed, read the new version before you go on.
- **Only on a clean tree.** If `git status --porcelain` lists anything, stop and ask the human:
  commit it to the task branch, or leave the update for later. Never stash, reset, checkout over or
  delete their changes yourself.
- **Bring the update in by merging, never by rewriting history.** On your task branch:
  `git merge upstream/main`. Do not rebase or force-push a branch that already has an open pull
  request. On a conflict, run `git merge --abort` and tell the human which files conflict. Resolve
  only with their agreement, and only in files your task touched.
- **Keep `main` of the fork plain.** `git switch main; git merge --ff-only upstream/main;
  git push origin main`. If `--ff-only` refuses, someone committed on `main`: stop and ask.
- **After an update, check again.** Rebuild the core (`cmake --build build/headless --config
  Release`) and rerun your oracle and tests. If the update changed `tools/configure_oracles.ps1`
  or `cmake/`, rerun `tools\configure_oracles.ps1` first. On the full path, step 0
  (`tools\setup_content.ps1`) notices by itself when its output is out of date. Run it again only
  when it says so, since it takes an hour.
- **Report it.** Tell the human in one line what came in (`N commits`, and whether the rules
  changed) and that the checks still pass.
