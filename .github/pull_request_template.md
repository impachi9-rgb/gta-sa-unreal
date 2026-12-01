<!--
Fill every section; write "none" where nothing applies. The agent drafts it, the human reads the
diff and this text before sending. Rules: AGENTS.md; the walk-through: ONBOARDING.md.
-->

Closes #

**Model:** <!-- required: the model and effort that wrote the code, e.g. "Claude Opus 5.5, effort medium" or "GPT Sol, high"; several models: list each and what it did -->
**Agent tool:** <!-- e.g. Claude Code 2.x, Codex CLI -->
**Path:** <!-- quick (core, no Unreal) or full (Unreal built / game run) -->

## What changed

<!-- A few lines: the behaviour, not the file list. -->

## Executable addresses

<!-- Every function of gta_sa.exe 1.0 US this ports or relies on, as `0xADDRESS Name`. -->

## Proof

- Oracle: <!-- the script and test, the number of cases and the result, e.g. "tools/prepare_x_oracle.py, tests/x_comparison.cpp: 20 000 cases, 0 mismatches" -->
- Deliberate breaks: <!-- how many places you broke on purpose and how many of them the oracle caught, e.g. "4 of 4 caught: ..." -->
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

<!-- Any difference from the executable (behind which option) and the ADR / note written:
docs/adr/NNNN-*.ru.md, docs/notes/*.ru.md. -->

## Checklist

- [ ] Every commit carries the model in a trailer: `Co-Authored-By: <model> <noreply@...>` (as Claude Code writes it) or `Model: <model>, <effort>`.
- [ ] No game file, converted content, `Content/` asset or table copied out of the executable is committed.
- [ ] The core builds headless and the whole `ctest` has no failure.
- [ ] The human who sends this PR has read the diff.
