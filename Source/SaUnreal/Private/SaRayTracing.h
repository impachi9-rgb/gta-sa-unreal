#pragma once

#include "CoreMinimal.h"

// Who asks for ray tracing in a run (docs/notes/ray-tracing.ru.md). The package is cooked with
// r.RayTracing=1, but r.RayTracing.Enable is 0 in the device profile (ADR 0180): no BLAS is built
// and no TLAS updated until an option needs rays. Each user asks for it here; the variable is 1
// while any of them asks and goes back to 0 when the last one drops its ask. It is set at the
// game's override level, so an [ConsoleVariables] line, the command line or the console still win.
namespace SaRayTracing
{
enum class EUser : uint8
{
    SunShadows,   // "Sun RT" (ADR 0180, SaBootstrapSunLight.cpp)
    Reflections,  // ray-traced reflections (ADR 0184, SaBootstrapReflections.cpp)
    IndirectLighting,  // ray-traced GI and AO (ADR 0196, SaBootstrapGlobalIllumination.cpp)
    LocalShadows, // ray-traced shadows of local lights (ADR 0197, SaBootstrapLocalShadows.cpp)
};

// The run can trace rays: Unreal's ray tracing mode is not disabled (D3D12 at SM6, a DXR card and
// driver, a package cooked with r.RayTracing=1). D3D11, the Null RHI and cards without DXR give
// Disabled whatever the project says. Valid once the RHI is up.
bool Available();

// Asks for ray tracing or drops this user's ask. A change of the variable recreates every
// component's render state (the engine's own delegate), so it happens once at the start of a run and
// again only when an option is switched by hand. Returns whether r.RayTracing.Enable now is what
// this user needs: 1 when asking; dropping an ask always succeeds.
bool Request(EUser User, bool bWanted);
}
