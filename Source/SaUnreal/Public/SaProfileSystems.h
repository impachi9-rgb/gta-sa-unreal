#pragma once

#include "CoreMinimal.h"

class USceneComponent;

// The frame's cost per system (bug 154, docs/notes/frame-amortization.ru.md), for the
// coordinator's batch runs: -SaProfileSystems[=grass,haze,...] dumps a table at the end of the
// run (log lines "Systems ..." and Saved/Perf/<name>-systems.json).
//
// Two measures per system:
//  - game thread: SA_SYSTEM_SCOPE around the system's step and draw code, exclusive (a nested
//    scope's time counts for the nested system only), summed per drawn frame;
//  - the whole cost (render thread and GPU included): after a warm-up the run alternates
//    windows with every system drawn and windows with one system hidden, and compares the
//    medians of the frame, render thread and GPU times of each hidden window with the windows
//    on either side of it. Hiding changes only what is drawn (registered components are hidden
//    in game, view extension passes skip their draw); the simulation runs on unchanged. HLOD
//    hidden leaves the cells' hidden entities missing: the delta is the proxies' own cost.
// -SaProfileSystemsWindow=<s> (1.5), -SaProfileSystemsWarmup=<s> (8), -SaProfileSystemsNoToggle
// (game thread scopes only). Without -SaProfileSystems the scopes cost one branch.
enum class ESaSystem : uint8
{
    Streaming,   // the streamed world: CRenderer's lists, instance updates, collision loads
    Hlod,        // far proxies
    Grass,       // CPlantMgr and its meshes
    Haze,        // the heat haze pass
    Weather,     // rain streaks, moving fog, wet-road reflections, grain
    Shadows,     // stencil shadows
    PedShadows,  // ped shadow captures and blobs
    Coronas,
    Peds,        // the player and ambient peds (step and draw)
    Traffic,     // traffic cars and their crews (step and draw)
    Water,
    Sky,
    Scripts,
    Audio,       // CAudioEngine::Service, the audio entities (vehicles, peds, weapons, collisions)
                 // on the game thread and the hand-over of the mix to the audio render thread
    Hud,         // the interface's canvas items (HUD, radar, text, menus): hidden = built, not submitted
    Count
};

namespace SaProfileSystems
{
SAUNREAL_API bool Enabled();
// Reads the command line; Name names the report (the -SaPerf name or "systems").
SAUNREAL_API void Start(const TCHAR* CommandLine, const FString& Name);
// Once per drawn frame, before the frame's work: advances the A/B windows and hides or shows.
SAUNREAL_API void Frame(float DeltaSeconds);
// The system is hidden in the current window: its view extension pass draws nothing.
SAUNREAL_API bool Hidden(ESaSystem System);
// A component drawing (part of) the system: hidden in game while the system's window runs.
SAUNREAL_API void Register(ESaSystem System, USceneComponent* Component);
// The table, logged and written; empty when not enabled.
SAUNREAL_API FString Finish();
SAUNREAL_API const TCHAR* Name(ESaSystem System);

// -SaHitchLog[=<ms>] (bugs 20, 168; docs/notes/frame-hitches.ru.md): every drawn frame longer than
// <ms> (default 8) is logged ("Hitch: ...") and written to Saved/Perf/<name>-hitches.csv with the
// systems' exclusive game thread times of that frame (the SA_SYSTEM_SCOPE scopes run while it is on),
// the rest of the game thread, the latest render thread and GPU times, the game steps run, the
// components the host created, whether a garbage collection ran and the async loads in flight.
// -SaHitchLogWarmup=<s> (default 0) skips the first seconds; -SaHitchLogMax=<n> (200) caps the log
// lines (the CSV keeps every row). Works with or without -SaProfileSystems and with Play.cmd.
// It also samples the call stacks of the game, render and RHI threads during long frames
// (SaHitchStacks.h, Saved/Perf/<name>-hitchstacks.json, tools/hitch_report.py); -SaHitchLogNoStacks: without.
SAUNREAL_API bool HitchLogEnabled();
// The game steps run in this drawn frame.
SAUNREAL_API void NoteSteps(int32 Steps);
// Components the host created (registered) in this drawn frame.
SAUNREAL_API void NoteComponentsCreated(int32 Count);
// The hitch summary (count, which system topped how many hitches); logged and closed.
SAUNREAL_API FString FinishHitches();
}

struct SAUNREAL_API FSaSystemScope
{
    explicit FSaSystemScope(ESaSystem InSystem);
    ~FSaSystemScope();
    FSaSystemScope(const FSaSystemScope&) = delete;
    FSaSystemScope& operator=(const FSaSystemScope&) = delete;

    ESaSystem System;
    double Start{};
    FSaSystemScope* Parent{};
};

#define SA_SYSTEM_SCOPE(System) FSaSystemScope PREPROCESSOR_JOIN(SaSystemScope_, __LINE__)(ESaSystem::System)
