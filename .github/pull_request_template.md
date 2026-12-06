<!--
Fill every section; write "none" where nothing applies. Publish a regular PR after required
local checks pass. Publication states the author's readiness to merge; CI and integration review
must still pass. No separate human approval is required. Rules: AGENTS.md; ONBOARDING.md.
-->

Closes #

**Model:** <!-- required: the model and effort that wrote the code, e.g. "Claude Opus 5.5, effort medium" or "GPT Sol, high"; several models: list each and what it did -->
**Agent tool:** <!-- e.g. Claude Code 2.x, Codex CLI -->
**Path:** <!-- quick (core, no Unreal) or full (Unreal built / game run) -->

## What changed

<!-- A few lines: the behaviour, not the file list. -->

## Consumer

<!-- Separate the three: ported in core; called from production host code (file and function, or
"none: <host code that should call it>"); checked in the engine (the scenario or run, or "no"). -->

## Executable addresses

<!-- Every function of gta_sa.exe 1.0 US this ports or relies on, as `0xADDRESS Name`. -->

## Proof

- Oracle: <!-- the script and test, the number of cases and the result, e.g. "tools/prepare_x_oracle.py, tests/x_comparison.cpp: 20 000 cases, 0 mismatches" -->
- Deliberate breaks: <!-- 3-5 on different real risks (5-8 for a risky port), one line each so a reviewer can repeat it, and how many the oracle caught, e.g. "4 of 4 caught: ..." -->
- ctest: <!-- passed / failed / skipped counts of the whole run, and which comparisons were skipped -->
- Unreal: <!-- not built (quick path), or which target was built and what was run -->

<details><summary>Oracle output</summary>

```
paste the relevant lines of the oracle and test output here
```

</details>

## Not checked

<!-- Required. What was not run or not compared: unported callees, content-dependent comparisons
skipped, no Unreal build, not seen in game, and so on. "Everything" is not an answer. -->

## Deviations and records

<!-- Any difference from the executable (behind which option), the note (docs/notes/*.ru.md) and an
ADR only for a real decision (docs/adr/new-<slug>.ru.md; the maintainer numbers it at merge). -->

## Checklist

- [ ] Every commit carries the model in a trailer: `Co-Authored-By: <model> <noreply@...>` (as Claude Code writes it) or `Model: <model>, <effort>`.
- [ ] No game file, converted content, `Content/` asset or table copied out of the executable is committed.
- [ ] The core builds headless and the whole `ctest` has no failure.
- [ ] The author considers this PR ready to merge; required local validation results are recorded above.
