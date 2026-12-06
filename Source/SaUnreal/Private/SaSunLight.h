#pragma once

#include "CoreMinimal.h"

class UMaterialInterface;
class UMeshComponent;

// The "Modern" sun and its raster shadows (docs/notes/sun-light.ru.md, ADR 0155, core
// sa::sunlight in SunLight.h): one movable directional light with cascaded shadow maps, driven by
// the timecycle, drawn on lit copies of the world, ped and car materials (tools/ue_lit_materials.py
// makes them: <material>_Lit and <material>_Lit_TwoSided). Off by default: the Original look
// keeps every unlit material and the executable's own shadows.
//
// With the option on the executable's shadows that would double are not drawn: the stencil shadow
// volumes (cars, poles, trees and the buildings with a COL3 shadow mesh) and the ped shadows (the
// blobs and the real-time shadows). The light pools of the street lamps, blood and the
// buildings' prelight (their baked shadows) stay.
//
// Switches (read through SaCommandLine(), so the graphics settings registry can give them):
//   -SaSunLight                 the option on (also -SaGfx=...,light:sun,...)
//   -SaSunShare=<0..1>          the lit share k of the executable's colour (default 0.4)
//   -SaSunDirection=sky         the visible sun above 10 degrees instead of the stencil shadow
//                               direction
//   -SaSunShadowDistance=<m>    the cascades' reach in metres (default 120)
//   -SaSunCascades=<n>          cascades (default 3)
//   -SaSunKeepExeShadows        keep the executable's shadows too (diagnostic: both at once)
//   -SaSunShadowsOnAll          world models with IDE flag 0x80 or the tree/palm type take
//                               the lit copies too (the look before bug 350, ADR 0229)
//   -SaSunRayTraced             hardware ray-traced shadows instead of the cascades (ADR 0180,
//                               docs/notes/ray-tracing.ru.md; also -SaGfx=light:sunrt). Needs a run
//                               that can trace rays (D3D12, a DXR card); elsewhere the cascades,
//                               logged once. Turns r.RayTracing.Enable on, which is 0 otherwise.
//   -SaSunRtDistance=<m>        the ray-traced shadow's reach (default 300, the culling radius)
//   -SaSunAngle=<degrees>       the sun's angular size, the ray-traced penumbra (default 0.5357)
namespace SaSunLight
{
// The option, read once from the command line, then whatever SetOn last gave.
bool IsOn();
// Live switch (the graphics settings): the materials of tracked components are swapped on the
// next frame, the light shown or hidden. Components made later choose at creation.
void SetOn(bool bOn);
// The lit share k the lit copies' BaseColor takes of the executable's colour (the sun's share, or
// the GI balance's, ADR 0196); 0 with the option off.
float LitShare();
// The executable's stencil and ped shadows are skipped while this holds.
bool ReplacesExeShadows();
// The run can trace rays (Unreal's ray tracing mode is not disabled: D3D12, a DXR card, a package
// cooked with r.RayTracing=1). Valid once the RHI is up.
bool RayTracingAvailable();
// The sun is on and its shadows are ray traced (chosen with the light on its first frame).
bool RayTracedShadows();

// For a host that creates its own dynamic instances and keeps pointers to them (vehicles): the lit
// copy of an unlit parent material while the option is on, else Parent. Chosen at creation only.
UMaterialInterface* LitParent(UMaterialInterface* Parent);

// A component whose materials may be swapped for their lit copies now and back when the option
// goes off (world models, peds). Call after its materials are set. Its materials must not be
// dynamic instances another system keeps pointers to.
void Track(UMeshComponent& Component);

// Whether a world model of these IDE flags is tracked: models the executable casts no shadow onto
// (flag 0x80) and trees and palms (0x2000, 0x4000; sa::sunlight::ModelTakesSun) keep their unlit materials, still casting (bug 350).
bool WorldModelTakesSun(uint32 IdeFlags);

// The world ends: drop the light, the cached copies and the tracked components.
void Reset();
}
