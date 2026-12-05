# The backlog: picking, claiming and finishing work

The work left in SA-Unreal lives in **GitHub Issues** of this repository; they are the source of
truth. The Discord server only shows a feed of them. The
[progress site](https://sonochiwa.github.io/gta-sa-unreal/) counts what is ported and how many
issues are free, claimed and in review.

Most issues are written by a tool, not by hand: `tools/sync_backlog.py` turns the port's coverage
of `gta_sa.exe` into issues and keeps them current. About 9 500 functions of the executable have a
name in gta-reversed, and roughly a third of them are cited by the port; the rest is split into
about 600 issues of at most 15 functions each.

## What an issue looks like

A backlog issue is one class or system of the game (one gta-reversed file, such as
`Entity/Vehicle/Automobile.cpp`), or a part of it: big classes are split into parts of at most 15
unported functions, and files with only a few unported functions are bundled per folder and area
(for example a handful of small `CTaskSimple...` tasks together). Each issue lists:

- the functions, by exe address and gta-reversed name, as a checklist. A box is ticked once the
  port cites the function's address in `Source/` (that is how `tools/port_coverage.py` counts);
- where the port already touches that system, and the oracle to extend or the pattern for a new
  one (`python tools/new_oracle.py <feature>` generates a new one's files);
- the **Consumer**: the host files (`Source/SaUnreal`) that already call the core system of that
  file, the core systems the host reaches it through, or "none yet" (from
  `tools/core_host_usage.py`);
- what "done" means for it (below).

Bug issues are labelled `bug` and written by hand, in English, with steps to reproduce them; the
maintainer's own list (`docs/bugs.ru.md`) is not copied into the backlog.

## Labels

| Label | Meaning |
| --- | --- |
| `free` | Nobody works on it. Only `free` issues can be claimed. |
| `claimed` | Someone works on it; the assignee is the one. |
| `in review` | A pull request that closes it is open. |
| `quick` | Only your own `gta_sa.exe`: the core and an oracle that runs the executable alone, with CMake, a C++ compiler and Python. No Unreal, no converted content. The best place to start. |
| `full` | Needs more than `gta_sa.exe`; the issue's **Path** line says which: either **converted content** for the oracle (collision models, path nodes, animations, the game's `.dat` files: step 0 without Unreal, `tools\setup_content.ps1 -SkipImport -SkipPackage`, about 15 minutes), or the **Unreal host** or rendering (Unreal Engine 5.8 and the whole step 0). |
| `size:S` | Under 1.5 KB of x86 code left to port: an evening with an agent. |
| `size:M` | 1.5 to 6 KB. |
| `size:L` | Over 6 KB: big functions, usually worth splitting into several PRs. |
| `area:<name>` | The part of the game: `ped-ai` (tasks, events), `peds`, `vehicles`, `camera`, `audio`, `physics`, `world-physics`, `weapons`, `scripts`, `game`, `animation`, `input`, `core`, `ui`, `rendering`, `fx`, `models`, `streaming-io`, `platform`. |
| `priority:gameplay` | Something the player does or meets: ped behaviour, vehicles, weapons, missions and scripts, the world's physics. The most wanted work. |
| `priority:visual` | What the game draws or shows: rendering effects, FX, HUD and menus. Wanted after the gameplay that uses it. |
| `priority:engine` | Machinery Unreal already provides in the port: the platform layer, RenderWare and its pipelines, memory and pools, the CD/IMG streaming and file layer. Port it only when a gameplay system or a save needs it, and say which in the pull request. |
| `bug` | A difference from the original that a player saw. |
| `backlog` | Written and kept current by `tools/sync_backlog.py`. |

Size counts bytes of unported machine code (from the Ghidra analysis), so it is a rough measure of
how much there is to read, not of how hard it is. Some functions are only a `jmp` into the
copy-protected section (0x156xxxx), where Ghidra has no functions; they are sized by the body the
jump leads to and marked "protected (see ONBOARDING: push ss/pop ss)" in the checklist.

How the path is chosen: the issue suggests an oracle that runs `gta_sa.exe` alone whenever the
system has one (or a new one built like `money`), and says when the existing oracles of the system
read converted content. Systems whose functions work on data the game loads from its files are
`full` with the content named; systems that need the Unreal host are `full` too. Both lists are at
the top of `tools/sync_backlog.py` (`CONTENT_SYSTEMS`, `AREAS`).

## Picking an issue

1. Filter by `free` and `priority:gameplay` and, for a first contribution, `quick`:
   [free quick gameplay issues](https://github.com/sonochiwa/gta-sa-unreal/issues?q=is%3Aissue+is%3Aopen+label%3Afree+label%3Aquick+label%3Apriority%3Agameplay).
   The tier comes from `TIERS` at the top of `tools/sync_backlog.py`. Inside a tier, issues whose
   system the host already calls come first (their **Consumer** line names the host files).
2. A port the player cannot reach yet is only half done. Where the Unreal host already runs the
   system, call your functions from it; on the quick path, say in the pull request which host code
   would call them, so the maintainer can wire it.
3. Prefer a system the port has already started (some boxes ticked, "the port already cites this
   system in ..."): the state, the oracle and the host wiring exist, and your functions plug into
   them.
4. Read the functions in your own `gta_sa.exe` before you claim, to see whether the size fits your
   time.

## Claiming

Comment on the issue:

- **`/claim`** — a bot assigns the issue to you, swaps `free` for `claimed` and replies with the
  rules. Only an unassigned issue labelled `free` can be claimed; two people claiming at the same
  moment are handled in turn, so only one wins.
- **`/unclaim`** — releases it (the assignee or a maintainer). Please do this when you stop, so
  someone else can take it.

A claim lasts while you work on it: your comments on the issue, or an open pull request of yours
that links it, keep it alive. After **7 days** with none of these, a daily job releases the claim
with a comment and the issue is `free` again. Commenting `/claim` again renews it.

Do not start work on an issue someone else has claimed. If you want to help, say so on the issue.

## Sending the pull request

- Publish completed work as a regular PR (`gh pr create`, without `--draft`) after the required
  local checks pass. Publication is the author's statement that it is ready to merge. There is
  no separate human diff-reading or approval gate. Required CI checks must pass before merging;
  review happens during integration into `main` and may be done by an agent (ONBOARDING.md, step 5).
- Put `Closes #<issue>` in the PR description. Once the PR is ready (not a draft) the issue moves
  to `in review`; merging the PR closes it. A PR closed without merging, or turned back into a
  draft, moves the issue back to `claimed`.
- Fill the template's **`Model:`** line: the AI model and its effort or mode that wrote the change
  (`Model: Claude Opus 5.5, high effort`, `Model: GPT-5 Codex`), or `Model: none` for code written by
  hand. A check rejects a PR without it. Reviewers decide how deep to review by it.
- Several PRs for one big issue are fine: use `Part of #<issue>` on all but the last.
- The CI workflow `Core` builds the headless core on Windows and runs the tests that need no game.
  Comparisons with `gta_sa.exe` (the oracles) are skipped there because CI has no game; run them
  yourself (`tools/configure_oracles.ps1`) and paste the result into the PR.

## What "done" means

A function issue is done when:

1. every function in its checklist is ported into `Source/SaGameCore` with its exe address cited
   next to it, or is cited where the note explains why it is left out (AGENTS.md: port what it
   computes, keep float widths, rounding and the order of operations);
2. an oracle runs the executable's own functions on generated cases and the port matches it bit for
   bit (`tools/prepare_<feature>_oracle.py` + `tests/<feature>_comparison.cpp`, registered with
   `sa_add_oracle`), and you broke the port on purpose in 3–5 places, each a different real risk,
   and the oracle caught them — name each in one line in the PR;
3. a note `docs/notes/<system>.ru.md` (English is fine) lists the addresses, what is ported, what
   is not and any deviation, and a deviation has an ADR (`docs/adr/new-<slug>.ru.md`, numbered at
   merge) and a switch back;
4. the PR names the consumer: the host code that calls the system, or none and which host code
   should call it (ONBOARDING.md, section 3);
5. for `full` issues, the host (`Source/SaUnreal`) feeds the core and draws the result, and the PR
   says what was checked in the engine and what was not.

The boxes are ticked by the next sync after the merge, from the addresses your code cites. An issue
whose every function is cited is closed by the sync even without a PR.

A bug issue is done when the PR explains the cause (with a frame of the original where the
question is "is it like this in the original") and the fix is checked the same way.

## For the maintainer

`tools/sync_backlog.py` runs on the maintainer's machine: it needs the Ghidra function ranges and
the gta-reversed name index (`SA_TOOLS_DIR`, as `tools/port_coverage.py`), and the `gh` CLI logged
in with write access.

```powershell
python tools/sync_backlog.py --dry-run              # the plan: counts by size, path and area
python tools/sync_backlog.py --dry-run --offline    # same, without reading GitHub
python tools/sync_backlog.py --dry-run --show "file:Camera.cpp#2"   # one issue's body
python tools/sync_backlog.py --limit 30             # create the first 30 (core-only, started systems first)
python tools/sync_backlog.py                         # after each batch of merges: tick, close, add
python tools/sync_backlog.py --dry-run --bugs        # which bug rows would become issues (not applied, below)
```

How it stays safe to rerun:

- it touches only issues it wrote: a `<!-- sa-backlog:<key> -->` marker in the body and opened by
  the account running it. Issues people write are never edited;
- the functions of an existing issue are read back from its checklist, so an issue keeps its
  functions when gta-reversed names new ones; new functions go into new parts;
- on an existing issue it rewrites the body, the title and the `size:`/`area:`/`priority:`/`quick`/`full`
  labels; `free`, `claimed` and `in review` belong to the claim workflows and are left alone;
- it closes an issue once every function in it is cited, and never reopens a closed one (it lists
  closed issues with uncited functions instead);
- `--bugs` is not used for the public backlog: the rows of `docs/bugs.ru.md` are in Russian, cite
  the owner's screenshots and local paths and often have no repro steps. Bug issues are written by
  hand, in English, with repro steps. Applying `--bugs` needs `--allow-russian-bugs`; with it, an
  open row of `docs/bugs.ru.md` (status "открыт", "причина найдена",
  "частично", "не найден", "не воспроизведён", "нужен кадр" — not "ждёт проверки") becomes an
  issue, and the issue is closed when the row's status changes or the row leaves the table.

`app/securom` (the copy protection) is never offered. Grouping and areas are the `AREAS` table at
the top of the script.

The workflows behind this page:

| Workflow | Does |
| --- | --- |
| `.github/workflows/backlog-claims.yml` | `/claim`, `/unclaim` |
| `.github/workflows/backlog-stale.yml` | daily: releases claims idle for 7 days (`workflow_dispatch` with `dry_run` logs only) |
| `.github/workflows/backlog-review.yml` | `Closes #N` in a ready (non-draft) PR -> `in review`; a PR closed unmerged or turned back into a draft -> back |
| `.github/workflows/pr-model.yml` | fails a PR without a filled `Model:` line |
| `.github/workflows/core.yml` | headless core build and tests on `windows-latest` |
| `.github/workflows/pages.yml` | progress site: on a push to `site/**` and daily, with a snapshot of the live GitHub numbers |

One-time settings on GitHub: create the labels by running the sync once (it creates missing
labels), and make the `PR model line` and `Core` checks required in the branch protection of
`main`. The workflows declare the token permissions they need, so the repository's default
(read-only) token setting can stay.
