#pragma once

#include "CoreMinimal.h"

#include "GlobalIllumination.h"

// Ray-traced global illumination and ambient occlusion of the "Modern" graphics
// (docs/notes/ray-tracing.ru.md stage 3a, ADR 0196, core sa::gi in GlobalIllumination.h): Lumen GI
// hardware ray traced, and RTAO (without GI) or Lumen's short-range AO (with GI). Both fall on the
// sun's lit copies of the materials only (SaSunLight.h), so they need the "light" option on. With GI
// the sun host takes its share and the scale of its direct light from Balance() so that GI does not
// light the prelight twice. Off by default: without -SaGlobalIllumination / -SaAmbientOcclusion
// nothing here runs and every variable keeps the project's value.
//
// Switches (read through SaCommandLine(), so the graphics settings registry can give them):
//   -SaGlobalIllumination        GI on (also -SaGfx=gi:rt); needs the sun (-SaSunLight or
//                                -SaGfx=light:sun / light:sunrt) and a run that can trace rays,
//                                else none and one log line
//   -SaAmbientOcclusion          AO on (also -SaGfx=ao:rt), the same conditions
//   -SaGiShare=<0..1>            the lit share under GI instead of sa::gi::kGiShare (calibration,
//                                tools/gi_balance.py)
//   -SaGiSunScale=<0..1>         the sun's direct light under GI instead of sa::gi::kGiSunScale
namespace SaGlobalIllumination
{
// Asked for by the run's options (either of the two).
bool IsAsked();
// The choice, made on the first call once the RHI is up (before: everything off). It follows the
// sun switched by hand: with the sun off both are off.
sa::gi::Setup Current();
// The sun's share of the executable's colour, the scale of its direct light and its bounce, for
// the sun host (SaBootstrapSunLight.cpp). `SunShare`: the sun's own share (-SaSunShare).
// The variables are not world-bound: they stay applied for the run (a new world takes them).
sa::gi::SunBalance Balance(float SunShare);
}
