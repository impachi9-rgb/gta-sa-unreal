# 3. Your first PR
1. Pick an open issue labelled **free** on GitHub (https://github.com/sonochiwa/gta-sa-unreal/issues) with the label of your path: **quick** (core and oracle) or **full** (Unreal, in game); **size:S** for a first one. Comment `/claim` on it; the bot assigns it to you and labels it **claimed** for 7 days (renewed by your comments or a linked PR; `/unclaim` releases it). One issue per person at a time. `docs/backlog.md` explains the labels.
2. Fork → branch `feature/<short>` from a fresh `main` (the agent does it: `ONBOARDING.md`).
3. One task, one branch. The agent works by `AGENTS.md`.
4. Before the PR: the core builds, the whole `ctest` passes, the oracle matches the exe and catches the deliberate breaks. Host changes also build in Unreal (full path).
5. Every commit names the model in a trailer: `Co-Authored-By: <model> <noreply@...>` (as Claude Code writes it) or `Model: <model>, <effort>`.
6. The PR template asks for: what changed, the exe addresses, the oracle output and how many deliberate breaks it caught, what was **not** checked, and the **Model** that wrote it (for example `Model: Claude Opus 5.5, effort medium` or `Model: GPT Sol, high`) with the agent tool. The model tells the maintainer how carefully to review.
7. Write `Closes #<issue>` so it links to the issue and moves it to **in review**. A PR without a filled `Model:` line fails its check. A maintainer reviews and merges on GitHub; <#github> shows it.

**Never**: commit game files or `Content/`, change the exe's behaviour without an option and an ADR, remove someone's attribution, or send a PR you haven't read yourself.
