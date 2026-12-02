# Sources: what you may use, and how

This project is GPL-3.0. By the owner's decision of 2026-12-02 (ADR 0174) the existing
reverse-engineering work is used directly, gta-reversed and re3/reVC included: their code may be
read, adapted and copied, with no `THIRD_PARTY_NOTICES.md` entry; adapted code keeps any upstream
attribution it carries and is never given a new license. Licenses below were read from GitHub on
2026-12-02 (`gh api repos/<owner>/<repo> --jq .license.spdx_id`).

Whatever the source, the executable `gta_sa.exe` 1.0 US stays the source of truth: anything taken
from another project is still written to match the exe and proven by an oracle, bit for bit.

## May be used (with attribution)

| Project | License | Good for |
| --- | --- | --- |
| [Almamu/gtasa-pc-matching](https://github.com/Almamu/gtasa-pc-matching) | GPL-3.0 | **the first source for every port** (ADR 0181): a byte-matching decompilation of GTA SA 1.0 PC (compact exe), every function and its data named, sources in the original file layout; it compiles back into the exe byte for byte, so it is stronger than gta-reversed. Its compact-exe addresses are our 1.0 US addresses (same section layout; `data/compact-to-us.txt`, `tools/compact_map.py`); `tools/matching_source.py <address\|name>` prints a function's source |
| [multitheftauto/mtasa-blue](https://github.com/multitheftauto/mtasa-blue) (MTA:SA) | GPL-3.0 | GTA SA internals: game classes, structures, addresses (`Client/game_sa`, `Client/multiplayer_sa`) |
| [DK22Pac/plugin-sdk](https://github.com/DK22Pac/plugin-sdk) | Zlib | GTA SA classes and structures with addresses |
| [CookiePLMonster/SilentPatch](https://github.com/CookiePLMonster/SilentPatch) | MIT | fixes of the original's bugs (the port enables them by default, ADR 0019 and others) |
| [ThirteenAG/WidescreenFixesPack](https://github.com/ThirteenAG/WidescreenFixesPack) | GPL-3.0 | widescreen and HUD scaling |
| [cleolibrary/CLEO5](https://github.com/cleolibrary/CLEO5) | MIT | script opcodes and the script engine's extensions |
| [aap/librw](https://github.com/aap/librw) | MIT | RenderWare formats (dff, txd); already in `converter/vendor` |
| [rwengine/openrw](https://github.com/rwengine/openrw) | GPL-3.0 | a clean reimplementation of the GTA III engine: file formats and loaders |
| [gta-reversed/gta-reversed](https://github.com/gta-reversed/gta-reversed) | none | GTA SA functions reversed by name and address (1.0 US): second after gtasa-pc-matching, handy for its 1.0 US addresses and its hooks |
| re3 / reVC | none (taken down by Take-Two, DMCA 2021) | GTA III and Vice City engine code shared with SA: the code SA inherited |

How to use one:
1. Start from it: take the reversed function or structure, adapt it to the core's rules (x64,
   explicit state, the exe's widths and order of operations) and prove it with an oracle against
   the exe.
2. When you copy or adapt code, keep its license notice in the file if it has one; no
   `THIRD_PARTY_NOTICES.md` entry is needed.

## Never

- Leaked source code of any Rockstar game.
- Rockstar's files: models, textures, sounds, scripts, data, the executable's bytes, screenshots of
  the original. Everyone brings their own copy (README).
