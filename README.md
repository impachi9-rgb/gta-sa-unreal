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

You need your own GTA San Andreas 1.0 US and an AI agent (Claude Code or Codex). Paste one line
into the agent; it installs everything, takes a task and opens a pull request. It asks you for the
game folder and to log in to GitHub once.

**Easy path**: code only, no Unreal. About 30 minutes of setup.

```
Read https://github.com/sonochiwa/gta-sa-unreal/blob/main/ONBOARDING.md and follow it on the quick path: install the tools, take a free issue and open a pull request.
```

**Full path**: also builds and runs the game (Unreal Engine 5.8). About 1 hour of setup on a fast
PC, up to 2–3 hours on a slower one, and ~31 GB of disk.

```
Read https://github.com/sonochiwa/gta-sa-unreal/blob/main/ONBOARDING.md and follow it on the full path: install Unreal Engine 5.8 and the tools, build the game from my GTA SA copy, take a free issue and open a pull request.
```

Rules: [`CONTRIBUTING.md`](CONTRIBUTING.md). Chat: https://discord.gg/HjSBQMXbyy

## Acknowledgements

[gtasa-pc-matching](https://github.com/Almamu/gtasa-pc-matching), the byte-matching decompilation
of GTA SA, is our first source of the game's names and code (ADR 0181);
[gta-reversed](https://github.com/gta-reversed/gta-reversed) and re3/reVC come next. We adapt their
code and prove it against the executable (ADR 0174).
[plugin-sdk](https://github.com/DK22Pac/plugin-sdk),
[MTA:SA](https://github.com/multitheftauto/mtasa-blue),
[SilentPatch](https://github.com/CookiePLMonster/SilentPatch) and
[librw](https://github.com/aap/librw) taught us much about the game's internals. What may be
reused from which project: [`docs/sources.md`](docs/sources.md).

## License

The project's own code is licensed under the [GNU General Public License v3.0](LICENSE).
Third-party code keeps its own license and attribution: [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).
