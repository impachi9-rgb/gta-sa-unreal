# 1. Setup
**The short version.** Install Git, clone the repository, open your agent (Claude Code, Codex or another agent with a terminal) in it and say:
```
Read ONBOARDING.md and help me contribute.
```
The agent asks which path you want, installs what is missing, checks your `gta_sa.exe`, builds and tests. You approve the installers and sign in to GitHub yourself.

**Quick path: no Unreal** (most tasks)
Gameplay ported from `gta_sa.exe` into the portable core, proven by oracles.
• You need: Windows, your own GTA SA **1.0 US** (`gta_sa.exe` only), Git, Python 3.11+ with Unicorn and Capstone, CMake, Visual Studio 2022 Build Tools (C++).
• No Unreal, no conversion, no cooking.
• Setup: about 30–60 min once, mostly the VS Build Tools download. Build and test from a fresh clone: about 5.5 min on a Ryzen 7 7800X3D (10–20 min on 4–8 threads).
• Then a small port with an oracle: typically 20–60 min of agent time.

**Full path: the game**
Everything, including the Unreal host, rendering, audio output, input and how it looks in game.
• On top of the quick path: Unreal Engine **5.8.4**, the .NET Framework 4.8 Developer Pack, the whole game folder.
• Step 0, `tools\setup_content.ps1 -Game "<game folder>"`, converts your copy, imports it into Unreal and cooks a package: about 1 hour on a Ryzen 7 7800X3D, about 31 GB plus Unreal. A slower CPU or a hard disk can take several times longer.

**Which path for which task**: core and oracle work → quick. `Source/SaUnreal`, rendering, scenarios, anything you must see in game → full.

Measured times and the machine: `docs/setup-times.md` in the repository.

**Reading the exe**: `tools/exe_disasm.py` needs only Capstone. The `sa-exe` MCP server (`tools/exe_mcp.py`, Ghidra) decompiles by address and name; optional, about 30–45 min to set up.
