#include "SaLoadingWarmup.h"

#include "SaScenarioSequence.h"
#include "SaWorldStreamer.h"

#include "DynamicRHI.h"
#include "HAL/PlatformTime.h"
#include "Misc/Parse.h"
#include "PipelineStateCache.h"
#include "RenderTimer.h"
#include "ShaderPipelineCache.h"
#include "UObject/UObjectGlobals.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaWarmup, Log, All);

namespace
{
struct FLogState
{
    bool bChecked{};
    bool bOn{};
    bool bStarted{};
    double Seconds{360.0};
    double Start{};
    double WindowStart{};
    int32 Frames{};
    double FrameMs{};
    double FrameMaxMs{};
    double GameMs{};
    double RenderMs{};
    double RhiMs{};
    double GpuMs{};
};

TSaPerRun<FLogState> GWarmupLog;
}

namespace SaLoadingWarmup
{

FString FWorkLeft::Describe() const
{
    return FString::Printf(TEXT("preload %d of %d%s, async packages %d, PSOs: cache %u left, compiling %d, precache requests %u"),
        PreloadLoaded, PreloadRequested, bPreloadPending ? TEXT(" (loading)") : TEXT(""), AsyncPackages, PsoCacheLeft,
        PsoCompiling, PsoPrecacheRequests);
}

FWorkLeft Sample(FSaWorldStreamer* Streamer)
{
    FWorkLeft Left;
    if (Streamer)
    {
        Streamer->PreloadProgress(Left.PreloadLoaded, Left.PreloadRequested);
        Left.bPreloadPending = Streamer->IsPreloadPending();
    }
    Left.AsyncPackages = GetNumAsyncPackages();
    Left.PsoCacheLeft = FShaderPipelineCache::NumPrecompilesRemaining();
    Left.PsoCompiling = PipelineStateCache::GetNumActivePipelinePrecompileTasks();
    Left.PsoPrecacheRequests = PipelineStateCache::NumActivePrecacheRequests();
    return Left;
}

bool LogWanted()
{
    FLogState& State = GWarmupLog.Get();
    if (!State.bChecked)
    {
        State.bChecked = true;
        State.bOn = FParse::Param(SaCommandLine(), TEXT("SaWarmupLog")) ||
            FParse::Value(SaCommandLine(), TEXT("SaWarmupLog="), State.Seconds);
    }
    return State.bOn;
}

void StartLog()
{
    if (!LogWanted())
    {
        return;
    }
    FLogState& State = GWarmupLog.Get();
    if (State.bStarted)
    {
        return;
    }
    State.bStarted = true;
    State.Start = State.WindowStart = FPlatformTime::Seconds();
    UE_LOG(LogSaWarmup, Display, TEXT("Warm-up log: one line a second for %.0f s from the game's first frame."), State.Seconds);
}

void Frame(float DeltaSeconds, FSaWorldStreamer* Streamer, const FString& Ours)
{
    FLogState& State = GWarmupLog.Get();
    if (!State.bStarted)
    {
        return;
    }
    const double Now = FPlatformTime::Seconds();
    if (Now - State.Start > State.Seconds)
    {
        return;
    }
    // The engine's thread times are those of the latest frame each thread finished.
    ++State.Frames;
    State.FrameMs += DeltaSeconds * 1000.0;
    State.FrameMaxMs = FMath::Max(State.FrameMaxMs, DeltaSeconds * 1000.0);
    State.GameMs += FPlatformTime::ToMilliseconds(GGameThreadTime);
    State.RenderMs += FPlatformTime::ToMilliseconds(GRenderThreadTime);
    State.RhiMs += FPlatformTime::ToMilliseconds(GRHIThreadTime);
    State.GpuMs += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles(0));
    if (Now - State.WindowStart < 1.0)
    {
        return;
    }
    const double N = FMath::Max(State.Frames, 1);
    const FWorkLeft Left = Sample(Streamer);
    UE_LOG(LogSaWarmup, Display,
        TEXT("Warm-up at %.0f s: %d frames, frame %.2f ms (longest %.1f), game %.2f, render %.2f, RHI %.2f, GPU %.2f ms; %s; %s."),
        Now - State.Start, State.Frames, State.FrameMs / N, State.FrameMaxMs, State.GameMs / N, State.RenderMs / N,
        State.RhiMs / N, State.GpuMs / N, *Left.Describe(), *Ours);
    State.WindowStart = Now;
    State.Frames = 0;
    State.FrameMs = State.FrameMaxMs = State.GameMs = State.RenderMs = State.RhiMs = State.GpuMs = 0.0;
}

}
