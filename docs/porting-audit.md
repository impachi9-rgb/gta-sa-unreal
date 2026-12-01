# Initial porting audit

Inspected on 2026-11-08. Upstream:
`gta-reversed/gta-reversed` at
`afbc26d70675b9138b740b857ffdcaeaa7c5ca7c`.
The inspected checkout was clean. The generated local evidence is
`references/reversed-audit.json`.

## Function counter

The registered hook list contains 8,336 functions; 7,664 are marked reversed
and 672 are not (91.94% marked reversed). This is a hook-registration metric,
not standalone completeness or remaining engineering effort.

The SHA-256 of the inspected `docs/hooks.json` is
`35e53d3343b39fc01ac115af556dcb3fda77afa892d41aa41192d1a6d4072261`.

The current `conanfile.py` only offers `False` and `dump_hooks_only` for its
standalone option and explicitly states that a full standalone build is not
available. Merely enabling the CMake standalone flag does not produce a game.

## Dependency baseline

Lexical searches of upstream source `.h` and `.cpp` files found:

| Pattern | Occurrences | Porting implication |
| --- | ---: | --- |
| StaticRef storage | 2,348 | Replace original-process storage with explicit ownership |
| plugin::Call variants | 739 | Implement or replace original executable services |
| Size/offset validations | 815 | Separate native layout from serialized/network formats |

These counts include comments and inactive code and do not identify a complete
call graph. A hook flag and a lexical match do not establish correctness.
The audit tool records per-file counts so follow-up work can inspect concrete
dependencies instead of estimating a port from the 92% headline.

Initial evidence by subsystem:

| Area | Observed dependency | Next action |
| --- | --- | --- |
| Clock | Fixed-address globals; CTimer; cheats; statistics | Owned state and injected services extracted |
| Timer | Fixed-address timer state/function storage | Audit update order, pause and script-time semantics before replacing |
| Vehicle physics | Shared globals and original executable calls | Map the full automobile scenario dependency chain |
| Scripts | Several command handlers still marked unreversed | Inventory required opcodes and dependencies for the first mission |
| Rendering/resources | GTA/RW types across model/entity boundaries | Preserve gameplay metadata; replace graphics implementation with UE services |

## First extraction

The portable `GameClock` adapts the pinned CClock algorithms. Input time stays
32-bit even in the x64 process, preserving wraparound. Native pointers are
not serialized. Timer, cheat state and days-passed statistic updates are
explicit inputs/outputs rather than calls into the original game.

The behavioral checks cover the strict tick threshold, one-minute-per-update
catch-up, uint32 timer wrap, month rollover differences, time windows, cheat
controls and partial Store/Restore semantics. A deterministic differential
test compares 50,000 mixed operations with the pinned upstream algorithms.

Both clock tests passed in a Windows x64 Release build using MSVC 19.44.35229 and
CMake. Core compilation uses warnings as errors. Attribution and input-file
hashes are in [source notices](../THIRD_PARTY_NOTICES.md).

The same portable code also compiled in the UE 5.8.4 editor modules after
adding a compiler-level shared-library export header. It does not include UE
headers. The native GameMode loaded and advanced the clock in a NullRHI smoke
run and in an offscreen DX11 capture of a local GLB probe.

The separate manifest suite passed five checks for metadata, dependency hashes,
out-of-root and remote dependencies, animated input and truncated GLBs.

Limits: no original-executable comparison, no Linux build, no frame-time
measurement, no vehicle/VM/network extraction.
The UE GameMode's elapsed-time driver is a bootstrap host, not a CTimer port.

