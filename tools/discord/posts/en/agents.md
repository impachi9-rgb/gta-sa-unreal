# 2. Working with an agent
The agent reads `ONBOARDING.md` when you ask it to, and `AGENTS.md` by itself (through `CLAUDE.md`): the project rules, the porting order and what to check. Your job is to pick the task, read the result and send the PR.

**Brief, once the machine is set up (copy and fill in)**
```
Task: <GitHub issue link>
Exe functions: <addresses or names, if known>
Path: quick (core only, no Unreal) | full
Done when: the core port matches the exe in an oracle
(tools/prepare_<x>_oracle.py + tests/<x>_comparison.cpp), the whole
ctest passes, docs/notes/<x>.ru.md written, an ADR for any deviation.
Then open the PR with the template (ONBOARDING.md, step 5).
```

**How a port goes** (the agent does it; you check the report)
1. It reads the function in the exe (`tools/exe_disasm.py` or the `sa-exe` MCP); gta-reversed is for names only.
2. It writes it in `Source/SaGameCore` with the address next to it: integer and float widths, order of operations and rounding as in the exe.
3. An oracle runs the exe's function in Unicorn and compares it with the port bit for bit; the agent breaks the port on purpose and shows the oracle catches it.
4. Full path only: the host in `Source/SaUnreal` and a scenario in `tools/scenarios.json` for anything visible in game.

A small port with an oracle is typically 20–60 min of agent time.

**What to watch for in the report**
• "Matches the exe" without an oracle is not proof. Ask for the oracle.
• Skipped tests mean the comparison never ran; the PR says which.
• "Adjusted it so it looks right" is not allowed: a difference from the exe needs a launch option and an ADR.
• The same approach failed three times: the agent should stop and describe what it tried.
• The rules at the end of `AGENTS.md` ("Maintainer and coordinator only") are for the owner's machine; your agent skips them.

**Saving tokens**: the core and the oracle check in seconds. Build Unreal or launch the game only when the task needs it.
