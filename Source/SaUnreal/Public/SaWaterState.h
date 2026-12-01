#pragma once

#include "CoreMinimal.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "WaterRender.h"

class AActor;
class UMaterialInstanceDynamic;
class USaImmediateMeshComponent;
class UTexture2D;

// The water's drawing (SaBootstrapWater.cpp, docs/notes/water.ru.md): CWaterLevel's buffers
// from the core, drawn every frame as procedural meshes.
struct FSaWaterState
{
    sa::WaterRenderer Renderer;
    sa::WaterFogState Fog;                 // CWeather::WaterFogFogControl's hysteresis
    std::uint32_t RandSeed{1};             // the CRT's rand (holdrand starts at 1)
    TWeakObjectPtr<AActor> Actor;
    TWeakObjectPtr<USaImmediateMeshComponent> Seabed, Surface, FogLayers;
    TStrongObjectPtr<UTexture2D> ClearTexture, SeabedTexture, WhiteTexture;
    TStrongObjectPtr<UMaterialInstanceDynamic> SurfaceMaterial, SeabedMaterial, FogMaterial;
    bool bTried{};
    bool bDisabled{};
    bool bLog{};
    bool bLoggedBatches{};
    std::uint32_t LoggedDegenerate{};
    double LastLogSeconds{};
};
