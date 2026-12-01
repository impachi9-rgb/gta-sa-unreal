# Contributing to SA-Unreal

Start here: open the repository in your AI agent (Claude Code, Codex, …) and say
**"Read ONBOARDING.md and help me contribute."** [`ONBOARDING.md`](ONBOARDING.md) walks the agent
through setup, picking an issue and opening the pull request. The full rules are in
[`AGENTS.md`](AGENTS.md); the backlog and how to claim an issue are in
[`docs/backlog.md`](docs/backlog.md); measured setup times are in
[`docs/setup-times.md`](docs/setup-times.md).

Questions: [Discussions](https://github.com/sonochiwa/gta-sa-unreal/discussions). Bugs: a new issue with the Bug form. Chat: Discord, https://discord.gg/HjSBQMXbyy

## Two ways in

- **Quick path, no Unreal**: port gameplay functions of `gta_sa.exe` into the portable core and
  prove them with an oracle. You need your own GTA SA 1.0 US (`gta_sa.exe`), Python, CMake and the
  Visual Studio Build Tools. A first build is minutes; a small task is typically 20–60 minutes of
  agent time.
- **Full path, the game**: host, rendering and anything you must see in game. On top of the quick
  path: Unreal Engine 5.8 and step 0, which converts, imports and cooks your own copy (about an
  hour on a fast PC, longer on a slower one).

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
7. The executable is the source of truth; gta-reversed and other projects are a name map only.
8. No silent fixes of the original: any difference from the executable sits behind a launch
   option, with a decision record (`docs/adr/`).
9. Name the model: the pull request template has a required **Model** line (for example
   `Model: Claude Opus 5.5, effort medium`), and every commit names the model in a trailer. The
   maintainer reviews more closely where it matters.
10. Code, comments, commits, issues and pull requests are in English.
