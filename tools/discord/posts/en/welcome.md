# SA-Unreal — GTA San Andreas on Unreal Engine 5
A port of GTA San Andreas 1.0 US to Unreal Engine 5.8. Gameplay is ported **from `gta_sa.exe` itself**, function by function, and checked against it automatically: the original's functions run in an emulator (Unicorn) on the same inputs, and the port must match **bit for bit**. Unreal does rendering, input, audio and streaming.

**How we work.** The code is written by AI agents: Claude Opus / Fable, Sol and other top models (Claude Code, Codex). You are the operator: you pick a task, brief the agent, make sure it proves the result with an oracle, and send the PR. You don't need to write C++ or reverse x86. You do need to never present unverified work as working.

**You need** Windows, your own copy of GTA SA 1.0 US (the port reads its files and never modifies them; **no original game assets are distributed**) and access to a strong model.

**Two ways in.** Open the repository in your agent and say "Read ONBOARDING.md and help me contribute".
• **Quick path, no Unreal**: core gameplay ported from `gta_sa.exe` and proven by oracles. Only `gta_sa.exe`, Git, Python, CMake and the VS Build Tools. Setup about 30–60 min once, mostly the VS Build Tools download, then 20–60 min of agent time per small port.
• **Full path, the game**: Unreal 5.8 and step 0 (convert, import, cook your copy), about 1 hour on a Ryzen 7 7800X3D (a slower CPU or a hard disk: several times longer); needed for host, rendering and in-game work.

**Code**: https://github.com/sonochiwa/gta-sa-unreal
**Next**: <#rules> → <#how-to-contribute> → introduce yourself in <#general-en> → pick an issue: https://github.com/sonochiwa/gta-sa-unreal/issues
Chat in Russian: <#general-ru> · in Portuguese: <#general-pt>
