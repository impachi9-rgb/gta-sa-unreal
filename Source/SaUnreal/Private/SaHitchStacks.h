#pragma once

#include "CoreMinimal.h"

#include <atomic>

// Call stacks of long frames for -SaHitchLog (docs/notes/hitch-detector.ru.md,
// docs/adr/0161-hitch-stacks.ru.md). A sampling thread watches the game thread's frame (from one
// FCoreDelegates::OnBeginFrame to the next); once the running frame is older than a start time
// (-SaHitchStacksFrom=<ms>, half the hitch threshold by default) it captures the stacks of the
// game, render and RHI threads every -SaHitchStacksEvery=<ms> (1) until the frame ends. A frame
// the hitch log keeps (longer than the threshold) keeps its samples; the others are dropped. The
// program counters are resolved to functions once, at the end of the run, into
// Saved/Perf/<name>-hitchstacks.json, which tools/hitch_report.py ranks by cause.
//
// Off (no -SaHitchLog, or -SaHitchLogNoStacks): no thread, no delegate. On: one thread that
// wakes every millisecond and reads two numbers; captures run only in frames past the start time,
// and the run's summary says how long they suspended each thread.
namespace SaHitchStacks
{
// What the hitch log measured for the frame (SaProfileSystems.cpp).
struct FHitchInfo
{
    double TimeSeconds{};
    float FrameMs{};
    float GameMs{};
    float RenderMs{};
    float GpuMs{};
    int32 Steps{};
    int32 Components{};
    int32 Collections{};
    float CollectMs{};
    int32 AsyncPackages{};
    int32 TexturesWanting{};
    int32 PsoPrecompiles{};
    // The game thread's SA_SYSTEM_SCOPE times of the frame, the largest first: "streaming 3.10, ...".
    FString Systems;
};

// The SA_SYSTEM_SCOPE innermost on the game thread now (ESaSystem, Count outside every scope);
// written by the scopes while the sampler runs, read by the sampler at each game thread capture.
extern std::atomic<uint8> GActiveScope;
extern std::atomic<bool> GTrackScope;

// Starts the sampler for frames over ThresholdMs, unless the command line has -SaHitchLogNoStacks.
void Start(const TCHAR* CommandLine, float ThresholdMs);
bool Running();
// The frame that just ended is a hitch: keep its samples. Returns how many were taken.
int32 KeepLastFrame(const FHitchInfo& Info);
// Stops the sampler, resolves the stacks and writes Saved/Perf/<Name>-hitchstacks.json; returns
// a summary (empty when not running). ScopeName names an ESaSystem value. An empty Name or no
// ScopeName stops the sampler and drops the samples.
FString Finish(const FString& Name, const TCHAR* (*ScopeName)(uint8));
}
