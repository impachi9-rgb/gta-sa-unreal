# GTA San Andreas on Unreal Engine 5

**English** · [Русский](README.ru.md) · [Português (Brasil)](README.pt-BR.md)

A port of **GTA San Andreas 1.0 US** to **Unreal Engine 5.8**. The gameplay is ported from
`gta_sa.exe` itself, function by function, and checked against it automatically: an oracle runs the
original function in the Unicorn emulator on the same inputs, and the port must match it bit for bit.
Unreal does the rendering, input, audio output and streaming.

- Any frame rate without breaking the game: the simulation runs in fixed steps, and frames are
  interpolated between them.
- SilentPatch's fixes on by default, widescreen, longer draw distance, HD interface from your mods.
- Every difference from the original is written down as a decision record (`docs/adr/`), and a
  launch option switches it back.

## You need your own copy of the game

This project contains **no files from Grand Theft Auto: San Andreas**: no models, textures, sounds,
scripts, executable code or data tables. It reads them from your own installed copy of GTA San
Andreas 1.0 US and never modifies it. Tables the port needs from the executable are read from your
`gta_sa.exe` when the game starts.

This is a fan project. It is not affiliated with, endorsed by or connected to Rockstar Games
or Take-Two Interactive. Grand Theft Auto and San Andreas are their trademarks. Do not share game
files, converted game content or links to unofficial copies in issues, pull requests or chats.

## Status

The [progress page](https://sonochiwa.github.io/gta-sa-unreal/) counts the state from this
repository: functions of the executable ported, systems proven against it by oracles, story
missions, scenarios, bugs, and the [backlog](docs/backlog.md) of open issues. The project is for
developers; to play it, each one converts and cooks the game from their own copy (the full path below).

## Contributing

The code here is written mostly by AI agents (Claude Code, Codex) driven by contributors. Open the
repository in your agent and say: **"Read ONBOARDING.md and help me contribute."** The agent asks
which path you want, sets up the machine, helps you pick and claim an issue, follows
[`AGENTS.md`](AGENTS.md) and opens the pull request. Proof is the oracle, not the agent's word.
The rules are in [`CONTRIBUTING.md`](CONTRIBUTING.md); chat and questions on Discord:
https://discord.gg/HjSBQMXbyy

There are two paths; the measured times are in [`docs/setup-times.md`](docs/setup-times.md).

- **Quick path, no Unreal**: gameplay ported from `gta_sa.exe` into the portable core, proven by
  oracles that run the executable's own functions in Unicorn. You need your own GTA SA 1.0 US
  (`gta_sa.exe` only), Git, Python 3.11+ with Unicorn and Capstone, CMake and the Visual Studio
  2022 Build Tools (C++). No Unreal, no conversion, no cooking. Setup once, mostly the Build Tools
  download; then a small port with an oracle is typically 20–60 minutes of agent time.
- **Full path, the game**: everything, including the Unreal host, rendering, audio output, input
  and in-game behaviour. On top of the quick path: Unreal Engine 5.8.4, the .NET Framework 4.8
  Developer Pack and step 0 (`tools\setup_content.ps1 -Game "<your GTA SA folder>"`), which
  converts your copy, imports it into Unreal and cooks a package. Step 0 takes about 1 hour on a Ryzen 7 7800X3D (2–3 hours or more on a slower PC) and about
  31 GB; a slower CPU or a hard disk can take several times longer than the measured run.

Core and oracle work is the quick path; the host in `Source/SaUnreal`, rendering, scenarios and
anything you must see in game need the full path. How to take frames of the port off screen and
compare them with the original: [`docs/visual-checks.md`](docs/visual-checks.md).

1. Pick an open issue labelled `free` and comment `/claim` on it ([`docs/backlog.md`](docs/backlog.md)).
2. Work by [`AGENTS.md`](AGENTS.md); every commit names the model in a trailer.
3. Open a pull request with the template: what changed, the exe addresses, the oracle output and
   how many deliberate breaks it caught, what was **not** checked, and the **Model** that wrote it.

Code, comments, commits and issues are in English; the notes under `docs/` are in Russian.

## License

The project's own code is licensed under the [GNU General Public License v3.0](LICENSE).
Third-party code keeps its own license and attribution: [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).
