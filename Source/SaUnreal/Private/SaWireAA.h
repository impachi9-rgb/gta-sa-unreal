#pragma once

#include "CoreMinimal.h"

class UWorld;

// Phone-wire anti-aliasing of the world's wire cards (docs/adr/0203-wire-aa.ru.md,
// docs/notes/wire-aa.ru.md). SA draws power and phone wires as cards 1.5-2 m wide whose texture
// holds the wire as a line one to four texels thick; tools/wire_textures.py finds those textures
// in the content and tools/ue_world_wire_aa.py gives their material instances M_GtaWorld_Wire.
// That material reads MPC_GtaWireAA.WireAA:
//   1 (default)  every pixel averages the executable's tested texel over its own footprint, so a
//                wire thinner than a pixel stays one pixel wide at an opacity of its true width;
//   0            the executable: the texel at the pixel's centre, blended where it passes the test.
// Switch (read through SaCommandLine(), so the graphics setting "wireaa" Original gives it):
//   -SaWireAAExe    WireAA = 0
// Content without the script has no MPC_GtaWireAA: the wires keep their alpha-tested material and
// the switch is logged as having no effect.
void SaApplyWireAA(UWorld& World);
