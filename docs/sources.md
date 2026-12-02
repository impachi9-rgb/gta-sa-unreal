# Sources: what you may use, and how

This project is GPL-3.0. By the owner's decision of 2026-12-02 (ADR 0174) the existing
reverse-engineering work is used directly, gta-reversed and re3/reVC included: their code may be
read, adapted and copied. Whatever is adapted names its source (project, revision, file) in the
file's header and in [`THIRD_PARTY_NOTICES.md`](../THIRD_PARTY_NOTICES.md) and keeps the upstream
attribution; third-party code is never given a new license. Licenses below were read from GitHub on
2026-12-02 (`gh api repos/<owner>/<repo> --jq .license.spdx_id`).

Whatever the source, the executable `gta_sa.exe` 1.0 US stays the source of truth: anything taken
from another project is still written to match the exe and proven by an oracle, bit for bit.

## May be used (with attribution)

| Project | License | Good for |
| --- | --- | --- |
| [multitheftauto/mtasa-blue](https://github.com/multitheftauto/mtasa-blue) (MTA:SA) | GPL-3.0 | GTA SA internals: game classes, structures, addresses (`Client/game_sa`, `Client/multiplayer_sa`) |
| [DK22Pac/plugin-sdk](https://github.com/DK22Pac/plugin-sdk) | Zlib | GTA SA classes and structures with addresses |
| [CookiePLMonster/SilentPatch](https://github.com/CookiePLMonster/SilentPatch) | MIT | fixes of the original's bugs (the port enables them by default, ADR 0019 and others) |
| [ThirteenAG/WidescreenFixesPack](https://github.com/ThirteenAG/WidescreenFixesPack) | GPL-3.0 | widescreen and HUD scaling |
| [cleolibrary/CLEO5](https://github.com/cleolibrary/CLEO5) | MIT | script opcodes and the script engine's extensions |
| [aap/librw](https://github.com/aap/librw) | MIT | RenderWare formats (dff, txd); already in `converter/vendor` |
| [rwengine/openrw](https://github.com/rwengine/openrw) | GPL-3.0 | a clean reimplementation of the GTA III engine: file formats and loaders |
| [gta-reversed/gta-reversed](https://github.com/gta-reversed/gta-reversed) | none | GTA SA functions reversed by name and address: the first place to start a port from |
| re3 / reVC | none (taken down by Take-Two, DMCA 2021) | GTA III and Vice City engine code shared with SA: the code SA inherited |

How to use one:
1. Start from it: take the reversed function or structure, adapt it to the core's rules (x64,
   explicit state, the exe's widths and order of operations) and prove it with an oracle against
   the exe.
2. When you copy or adapt code, keep its license notice in the file, and add an entry to
   [`THIRD_PARTY_NOTICES.md`](../THIRD_PARTY_NOTICES.md): the project, the URL, the exact commit,
   each file's SHA-256, the license, and what was changed.
3. Say it in the pull request: which files came from where.

## Never

- Leaked source code of any Rockstar game.
- Rockstar's files: models, textures, sounds, scripts, data, the executable's bytes, screenshots of
  the original. Everyone brings their own copy (README).
