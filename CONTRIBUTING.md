# Contributing

You need your own GTA San Andreas 1.0 US and an AI agent (Claude Code or Codex). Paste one line
into the agent.

Easy path (code only, no Unreal, about 30 minutes of setup):

```
Read https://github.com/sonochiwa/gta-sa-unreal/blob/main/ONBOARDING.md and follow it on the quick path: install the tools, take a free issue and open a pull request.
```

Full path (also builds and runs the game, about 1 hour of setup on a fast PC, ~31 GB):

```
Read https://github.com/sonochiwa/gta-sa-unreal/blob/main/ONBOARDING.md and follow it on the full path: install Unreal Engine 5.8 and the tools, build the game from my GTA SA copy, take a free issue and open a pull request.
```

Questions: [Discussions](https://github.com/sonochiwa/gta-sa-unreal/discussions). Bugs: a new issue with the Bug form. Chat: https://discord.gg/HjSBQMXbyy

## Rules

1. Be respectful. No insults, politics or NSFW.
2. **No game files** anywhere: no exe, img/txd/dff, converted content, or links to unofficial
   copies. Everyone brings their own copy of the game.
3. Never post tokens, API keys or personal data, including inside prompts you share.
4. One issue, one pull request. Claim the issue with `/claim` before you start, so two agents
   don't do the same work.
5. You own the pull request, not the model: read the agent's report and the diff before sending.
6. Proof is the oracle, not the agent's word: every ported function cites its exe address and
   matches the executable bit for bit; the agent breaks the port on purpose and shows that the
   oracle catches it.
7. The executable is the source of truth. Start from gtasa-pc-matching (the byte-matching
   decompilation, ADR 0181), then gta-reversed, re3/reVC and the other projects in
   [`docs/sources.md`](docs/sources.md) may be used directly: adapt their code, record where it
   came from (project, revision, file) and keep their attribution; the oracle proves the result
   against the executable.
8. No silent fixes of the original: any difference from the executable sits behind a launch
   option, with a decision record (`docs/adr/`).
9. Name the model: the pull request template has a required **Model** line (for example
   `Model: Claude Opus 5.5, effort medium`), and every commit names the model in a trailer. The
   maintainer reviews more closely where it matters.
10. Code, comments, commits, issues and pull requests are in English.
