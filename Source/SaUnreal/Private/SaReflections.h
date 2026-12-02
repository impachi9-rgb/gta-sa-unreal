#pragma once

#include "CoreMinimal.h"

#include <cstdint>

class UMaterial;
class UMaterialInstanceDynamic;
class UMaterialInterface;

// Ray-traced reflections of the "Modern" graphics (docs/notes/ray-tracing.ru.md stage 2, ADR 0184,
// core sa::reflections in Reflections.h): Unreal's Lumen reflections, hardware ray traced with hit
// lighting, without Lumen GI. They fall only on the sun's lit copies of the materials (SaSunLight.h,
// tools/ue_lit_materials.py), so they need the "light" option on; the copies get their Specular and
// Roughness from here:
//   * cars (M_GtaCarVertex[_AlphaTest]_Lit): the per-material vector ReflectionSurface (specular,
//     roughness, replaces the env map) from the executable's env map and highlight values; while
//     the reflections run, MPC_GtaSun.Reflections is 1 and the copies leave out their own env map;
//   * roads (M_GtaWorld*_Lit copies of a material whose BaseColorTexture is a road texture by its
//     name): the scalar ReflectRoad 1; MPC_GtaSun.WetRoadSurface follows CWeather::WetRoads.
// Off by default: without -SaReflections nothing here runs, r.ReflectionMethod stays 0 and ray
// tracing stays off (unless "Sun RT" asks for it).
//
// Not ported (logged once): car glass and other blended car materials (M_GtaCarVertex_Alpha stays
// unlit, with the executable's env map: Lumen's front-layer translucency reflections need a lit
// translucent copy), the water (its own reflected pass of the executable, water.ru.md).
//
// Switches (read through SaCommandLine(), so the graphics settings registry can give them):
//   -SaReflections                  the option on (also -SaGfx=reflections:rt); needs the sun
//                                   (-SaSunLight or -SaGfx=light:sun / light:sunrt) and a run that
//                                   can trace rays, else none and one log line
//   -SaReflectionsWet=<0..1>        the roads' wetness instead of CWeather::WetRoads (a check of a
//                                   wet road at any weather; the gameplay's value is not changed)
//   -SaReflectionsNoRoads           cars only
//   -SaReflectionsNoCars            roads only
namespace SaReflections
{
// Asked for by the run's options.
bool IsAsked();
// The reflections run: asked for, the sun on, the run traces rays. Chosen on the first call once
// the RHI is up; afterwards it follows the sun being switched by hand.
bool IsOn();

// A lit copy of a material was made (SaBootstrapSunLight.cpp): a road's world material gets
// ReflectRoad 1 while the reflections are asked for and roads are not left out.
void PrepareLitCopy(UMaterialInstanceDynamic& Copy, UMaterialInterface& Source, const UMaterial& Base);

// A car material instance of a lit car parent (SaVehicle.cpp): its ReflectionSurface from the
// executable's env map flags (CarEnvMapMaterialFlags), the plugin's shininess byte and the
// specularity. Instances of other parents are left alone.
void SetCarMaterial(UMaterialInstanceDynamic& Material, uint32 EnvFlags, std::uint8_t Shininess, float Specularity);

// The world ends: drop the cached collection and counters (the options and the once-logged lines
// stay for the run).
void Reset();
}
