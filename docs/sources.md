# Sources: what you may use, and how

This project is GPL-3.0. Code from another project may enter it only when that project's license
allows it and is compatible with GPL-3.0. **No license means all rights reserved**: such code may be
read for names and ideas, never copied, translated or paraphrased. Licenses below were read from
GitHub on 2026-12-02; check again before you copy (`gh api repos/<owner>/<repo> --jq .license.spdx_id`).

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

How to use one:
1. Prefer reading it to find **what** the exe does and **where**; then write the port from the exe
   and prove it with an oracle.
2. When you copy or adapt code, keep its license notice in the file, and add an entry to
   [`THIRD_PARTY_NOTICES.md`](../THIRD_PARTY_NOTICES.md): the project, the URL, the exact commit,
   each file's SHA-256, the license, and what was changed.
3. Say it in the pull request: which files came from where.

## Names only, never code

| Project | Why |
| --- | --- |
| [gta-reversed/gta-reversed](https://github.com/gta-reversed/gta-reversed) | **no license**: use it to learn what a function or class is called and where to look in the exe. Do not copy its code, structure or expressions, and do not translate it. `python tools/upstream_similarity.py <file>` shows long runs shared with it; a port has none. |

If gta-reversed adds a GPL-compatible license, it moves to the table above.

## Never

- **re3 / reVC** (GTA III and Vice City reimplementations): taken down by Take-Two (DMCA, 2021). Do
  not read them for this project and do not link them.
- Leaked source code of any Rockstar game.
- Rockstar's files: models, textures, sounds, scripts, data, the executable's bytes, screenshots of
  the original. Everyone brings their own copy (README).
