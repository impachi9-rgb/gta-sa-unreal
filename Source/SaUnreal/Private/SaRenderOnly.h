#pragma once

#include "Components/PrimitiveComponent.h"
#include "ProceduralMeshComponent.h"

// A component that only draws (docs/notes/frame-physics-pools.ru.md). The port's collision is its
// own (sa::CollisionWorld from the game's col data) and nothing in the port queries Unreal's
// physics (no traces, sweeps or overlaps), so a world body is pure cost: created at
// registration (UPrimitiveComponent::ShouldCreatePhysicsState is true for any collision but
// NoCollision), moved with the component, destroyed with it. Call before RegisterComponent:
// setting NoCollision after registration creates the body first and then destroys it.
inline void SaRenderOnly(UPrimitiveComponent& Component)
{
    Component.SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Component.SetGenerateOverlapEvents(false);
    Component.SetCanEverAffectNavigation(false);
}

// UProceduralMeshComponent also calls UpdateCollision on every CreateMeshSection,
// UpdateMeshSection's bounds change and ClearMeshSection, whether a section has collision or
// not. With async cooking (its default) each call creates a new UBodySetup object and queues a
// cook task: garbage for the collector on every rebuild. Synchronous cooking reuses the one body
// setup, and with no collision section there is nothing to cook.
inline void SaRenderOnly(UProceduralMeshComponent& Component)
{
    SaRenderOnly(static_cast<UPrimitiveComponent&>(Component));
    Component.bUseAsyncCooking = false;
}
