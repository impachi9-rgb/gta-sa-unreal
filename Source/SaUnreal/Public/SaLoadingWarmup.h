#pragma once

#include "CoreMinimal.h"

class FSaWorldStreamer;

// The warm-up behind the loading screen (docs/notes/loading-warmup.ru.md, ADR loading-warmup):
// the work the host still does after the screen ends that the executable never had (Unreal's
// async loading of the world preload, PSO compiles) and a per-second log of where the frame's
// time goes in the first minutes of play, to measure it.
namespace SaLoadingWarmup
{
// What is left to do, read from the engine.
struct FWorkLeft
{
    int32 PreloadLoaded{};       // FSaWorldStreamer's preload: assets loaded so far
    int32 PreloadRequested{};    // and requested (0 without a preload)
    bool bPreloadPending{};      // the preload has not completed
    int32 AsyncPackages{};       // packages Unreal's async loading still has in flight
    uint32 PsoCacheLeft{};       // the bundled PSO cache's precompiles not done yet
    int32 PsoCompiling{};        // PSO compile tasks running (cache and precaching)
    uint32 PsoPrecacheRequests{};// PSO precache requests not done yet

    bool PsoPending() const { return PsoCacheLeft > 0 || PsoCompiling > 0 || PsoPrecacheRequests > 0; }
    FString Describe() const;
};

FWorkLeft Sample(FSaWorldStreamer* Streamer);

// -SaWarmupLog[=<seconds>] (diagnostic, 360 by default): from the game's first frame on, one line
// a second for that many seconds with the frames drawn, the mean and longest frame, the mean game,
// render, RHI and GPU times (the engine's GGameThreadTime, GRenderThreadTime, GRHIThreadTime,
// RHIGetGPUFrameCycles), the work left (FWorkLeft) and the host's streaming (Ours).
bool LogWanted();
void StartLog();
// Once per drawn frame on the game thread.
void Frame(float DeltaSeconds, FSaWorldStreamer* Streamer, const FString& Ours);
}
