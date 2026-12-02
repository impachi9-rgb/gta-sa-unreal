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
// a summary (empty when not running for -SaHitchLog). ScopeName names an ESaSystem value. An
// empty Name or no ScopeName stops the sampler and drops the samples.
FString Finish(const FString& Name, const TCHAR* (*ScopeName)(uint8));

// The hitch-mark key (SaHitchMark.h, ADR 0175). The sampler keeps the long frames of the last
// twelve seconds in a ring as well; without -SaHitchLog it runs for the mark alone, from FromMs.
// With -SaHitchLog the mark gets the frames the hitch log keeps.
void StartMark(const TCHAR* CommandLine, float FromMs);
// The sampler runs for -SaHitchLog (KeepLastFrame takes the frames, KeepLastFrameForMark does nothing).
bool HitchLogSampling();
// The frame that just ended (at EndSeconds, FPlatformTime::Seconds) was long: into the mark's ring.
int32 KeepLastFrameForMark(const FHitchInfo& Info, double EndSeconds);

struct FSamplerFigures
{
    float FromMs{};
    float EveryMs{};
    TArray<FString> Threads;
    int64 Wakes{};
    int64 Captures{};
    int64 Failed{};
    double MeanUs{};
    double MaxUs{};
};

// A copy of the mark's ring, safe to hand to a worker thread.
struct FMarkStacks
{
    struct FSample
    {
        uint8 Thread{};
        uint8 Scope{0xFF};
        int16 PsoPrecompiles{};
        float AtMs{};
        TArray<uint64> Pcs; // leaf first
    };
    struct FFrame
    {
        FHitchInfo Info;
        double EndSeconds{};
        TArray<FSample> Samples;
    };
    FSamplerFigures Sampler;
    TArray<FFrame> Frames;
};

// The long frames that ended at or after SinceSeconds; null when the mark is not sampling.
TSharedPtr<FMarkStacks> CopyMark(double SinceSeconds);
// On any thread: resolves the stacks, writes JsonPath in the layout of a run's hitchstacks.json
// (tools/hitch_report.py reads it) and appends a short text per long frame (the stacks met most
// often per thread) to Lines. Returns a one-line summary.
FString WriteMark(const FMarkStacks& Mark, const FString& JsonPath, const TCHAR* (*ScopeName)(uint8), TArray<FString>& Lines);
}
