#pragma once

#include "CoreMinimal.h"

class FTextureRenderTargetResource;

// The real-time ped shadow's picture (bug 254, ADR 0185): CRealTimeShadow::Update's
// CShadowCamera::RasterResample (0x706070), four RasterBlur passes (0x706170) and
// DrawBlurryRaster2's gradient (0x706330) as the executable draws them, ten small draws of the
// engine's simple element shaders on the render thread, instead of M_GtaPedShadow_Blur through
// DrawMaterialToRenderTarget (a canvas, a scene view and a material evaluation per capture).
namespace SaPedShadowBlur
{
struct FTargets
{
    FTextureRenderTargetResource* Capture = nullptr;  // 128 px, the ped's device depth (exactly 0 = empty)
    FTextureRenderTargetResource* Binary = nullptr;   // 128 px R8: 1 where the ped is, borders 0
    FTextureRenderTargetResource* PingA = nullptr;    // 64 px float
    FTextureRenderTargetResource* PingB = nullptr;    // 64 px float
    FTextureRenderTargetResource* Out = nullptr;      // 64 px, what the projector samples
    bool bDump = false;  // -SaPedShadowBlurDump: the rasters' ranges and sums in the log (diagnostic)
};

// Game thread: enqueues the draws of each capture of this frame, in one render command.
void Enqueue(TArray<FTargets>&& Captures);
}
