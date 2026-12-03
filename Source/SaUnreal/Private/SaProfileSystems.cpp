#include "SaProfileSystems.h"

#include "SaHitchMark.h"
#include "SaHitchStacks.h"

#include "Components/SceneComponent.h"
#include "ContentStreaming.h"
#include "Dom/JsonObject.h"
#include "DynamicRHI.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "PipelineStateCache.h"
#include "RHIStats.h"
#include "RenderTimer.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/UObjectGlobals.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaProfileSystems, Log, All);

namespace {

constexpr int32 kCount = static_cast<int32>(ESaSystem::Count);

const TCHAR* const kNames[kCount] = {TEXT("streaming"), TEXT("hlod"), TEXT("grass"), TEXT("haze"), TEXT("weather"),
    TEXT("shadows"), TEXT("pedshadows"), TEXT("coronas"), TEXT("peds"), TEXT("traffic"), TEXT("water"), TEXT("sky"),
    TEXT("scripts"), TEXT("audio"), TEXT("hud")};

// Systems whose drawing can be hidden for the A/B windows.
bool Hideable(ESaSystem System)
{
    switch (System)
    {
    case ESaSystem::Hlod:
    case ESaSystem::Grass:
    case ESaSystem::Haze:
    case ESaSystem::Weather:
    case ESaSystem::Shadows:
    case ESaSystem::PedShadows:
    case ESaSystem::Coronas:
    case ESaSystem::Water:
    case ESaSystem::Sky:
    case ESaSystem::Hud:
        return true;
    default:
        return false;
    }
}

float Median(TArray<float> Values)
{
    if (Values.IsEmpty())
    {
        return 0.f;
    }
    Values.Sort();
    return Values[Values.Num() / 2];
}

float Percentile(TArray<float> Values, double Fraction)
{
    if (Values.IsEmpty())
    {
        return 0.f;
    }
    Values.Sort();
    const int32 Rank = FMath::Clamp(static_cast<int32>(FMath::CeilToDouble(Fraction * Values.Num())), 1, Values.Num());
    return Values[Rank - 1];
}

// One A/B window: which system was hidden (Count: none) and the medians of its frames.
struct FWindow
{
    ESaSystem Hidden{ESaSystem::Count};
    TArray<float> Frame, Render, Gpu;
    float FrameMs{}, RenderMs{}, GpuMs{};
};

struct FState
{
    bool bEnabled{};
    bool bToggle{true};
    FString Name;
    double Warmup{8.0};
    double Window{1.5};
    double Settle{0.3};
    double Elapsed{};
    int64 Frames{};
    TArray<ESaSystem> Toggled;
    // Game thread: this frame's exclusive time per system, and every warm frame's.
    double FrameCpu[kCount]{};
    TArray<float> Cpu[kCount];
    // A/B.
    TArray<FWindow> Windows;
    int32 Slot{-1};             // the schedule's index: even baseline, odd the toggled system
    double SlotStart{};
    ESaSystem HiddenNow{ESaSystem::Count};
    TArray<TWeakObjectPtr<USceneComponent>> Components[kCount];
    FSaSystemScope* Current{};
};

FState GState;

// -SaHitchLog: the frames longer than a threshold, with what the frame did.
struct FHitchState
{
    bool bEnabled{};
    float ThresholdMs{8.f};
    double Warmup{};
    int32 MaxLines{200};
    FString Name;
    double Elapsed{};
    int64 Frames{};
    int32 Hitches{};
    int32 Lines{};
    float WorstMs{};
    double WorstAt{};
    // Counted during the frame being measured.
    int32 Steps{};
    int32 Components{};
    int32 Collections{};
    double CollectMs{};
    double CollectStart{};
    // How many hitches each system topped (the last slot: the game thread outside every scope).
    int32 Top[kCount + 1]{};
    TUniquePtr<FArchive> File;
    FDelegateHandle PreCollect, PostCollect;
};

// per-process: Start (each run's BeginPlay) stops and resets it.
FHitchState GHitch;
// The hitch-mark key (SaHitchMark.h) keeps the scopes' times of every frame.
bool GMarkScopes = false;

void WriteHitchLine(const FString& Line)
{
    if (GHitch.File)
    {
        const FTCHARToUTF8 Utf8(*(Line + TEXT("\n")));
        // No Flush: the archive's buffer is written when it fills and when the log stops. A flush
        // per line put FlushFileBuffers in the frame being logged (400 ms with a busy disk, bug 335).
        GHitch.File->Serialize(const_cast<ANSICHAR*>(Utf8.Get()), Utf8.Length());
    }
}

void StopHitchLog()
{
    // A run that ends without FinishHitches (a new BeginPlay): the samples are dropped.
    SaHitchStacks::Finish(FString(), nullptr);
    if (GHitch.PreCollect.IsValid())
    {
        FCoreUObjectDelegates::GetPreGarbageCollectDelegate().Remove(GHitch.PreCollect);
    }
    if (GHitch.PostCollect.IsValid())
    {
        FCoreUObjectDelegates::GetPostGarbageCollect().Remove(GHitch.PostCollect);
    }
    GHitch = FHitchState();
}

// -SaConsoleAt=<s>:<command>[;<s>:<command>...] (bug 254): console commands at given seconds of drawn
// frames since the start, for unattended measurements (ProfileGPU, stat dumps, cvars A/B in one run).
struct FConsoleAt
{
    double At = 0.0;
    FString Command;
};
TArray<FConsoleAt> GConsoleAt;
double GConsoleElapsed = 0.0;

void StartConsoleAt(const TCHAR* CommandLine)
{
    GConsoleAt.Reset();
    GConsoleElapsed = 0.0;
    FString List;
    if (!FParse::Value(CommandLine, TEXT("SaConsoleAt="), List, false))
    {
        return;
    }
    TArray<FString> Entries;
    List.TrimQuotes().ParseIntoArray(Entries, TEXT(";"));
    for (const FString& Entry : Entries)
    {
        FString Seconds, Command;
        if (Entry.Split(TEXT(":"), &Seconds, &Command) && !Command.TrimStartAndEnd().IsEmpty())
        {
            GConsoleAt.Add({FCString::Atod(*Seconds), Command.TrimStartAndEnd()});
        }
    }
    GConsoleAt.StableSort([](const FConsoleAt& A, const FConsoleAt& B) { return A.At < B.At; });
    UE_LOG(LogSaProfileSystems, Display, TEXT("Console at: %d commands scheduled."), GConsoleAt.Num());
}

void ConsoleAtFrame(float DeltaSeconds)
{
    if (GConsoleAt.IsEmpty())
    {
        return;
    }
    GConsoleElapsed += DeltaSeconds;
    while (!GConsoleAt.IsEmpty() && GConsoleAt[0].At <= GConsoleElapsed)
    {
        const FString Command = GConsoleAt[0].Command;
        GConsoleAt.RemoveAt(0);
        UWorld* World = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
        UE_LOG(LogSaProfileSystems, Display, TEXT("Console at %.1f s: %s"), GConsoleElapsed, *Command);
        if (Command == TEXT("sa.memtrim"))
        {
            // Bug 280 diagnostic: the cost of the trim IncrementalPurgeGarbage does after every GC
            // (FMemory::Trim(true)), split into the trim delegates with the allocator's global
            // trim, and the per-thread cache flush on top (docs/notes/frame-benchmarks.ru.md).
            const double T0 = FPlatformTime::Seconds();
            FMemory::Trim(false);
            const double T1 = FPlatformTime::Seconds();
            FMemory::Trim(true);
            const double T2 = FPlatformTime::Seconds();
            UE_LOG(LogSaProfileSystems, Display, TEXT("Memory trim: FMemory::Trim(false) %.2f ms, FMemory::Trim(true) %.2f ms."),
                (T1 - T0) * 1000.0, (T2 - T1) * 1000.0);
            continue;
        }
        if (GEngine)
        {
            GEngine->Exec(World, *Command);
        }
    }
}

void StartHitchLog(const TCHAR* CommandLine, const FString& Name)
{
    StopHitchLog();
    FString Value;
    const bool bValue = FParse::Value(CommandLine, TEXT("SaHitchLog="), Value);
    if (!bValue && !FParse::Param(CommandLine, TEXT("SaHitchLog")))
    {
        return;
    }
    GHitch.bEnabled = true;
    if (bValue && FCString::Atof(*Value) > 0.f)
    {
        GHitch.ThresholdMs = FCString::Atof(*Value);
    }
    FParse::Value(CommandLine, TEXT("SaHitchLogWarmup="), GHitch.Warmup);
    FParse::Value(CommandLine, TEXT("SaHitchLogMax="), GHitch.MaxLines);
    GHitch.Name = Name.IsEmpty() ? FString(TEXT("hitches")) : Name;
    GHitch.PreCollect = FCoreUObjectDelegates::GetPreGarbageCollectDelegate().AddLambda([]
    {
        ++GHitch.Collections;
        GHitch.CollectStart = FPlatformTime::Seconds();
    });
    GHitch.PostCollect = FCoreUObjectDelegates::GetPostGarbageCollect().AddLambda([]
    {
        if (GHitch.CollectStart > 0.0)
        {
            GHitch.CollectMs += (FPlatformTime::Seconds() - GHitch.CollectStart) * 1000.0;
            GHitch.CollectStart = 0.0;
        }
    });
    const FString Path = FPaths::ProjectSavedDir() / TEXT("Perf") / (GHitch.Name + TEXT("-hitches.csv"));
    GHitch.File.Reset(IFileManager::Get().CreateFileWriter(*Path));
    FString Header = TEXT("time_s,frame_ms,game_thread_ms,render_thread_ms,gpu_ms,steps,components_created,gc,gc_ms,")
        TEXT("async_packages,textures_wanting,other_game_thread_ms");
    for (int32 S = 0; S < kCount; ++S)
    {
        Header += FString::Printf(TEXT(",%s_ms"), kNames[S]);
    }
    Header += TEXT(",pso_precompiles,stack_samples");
    WriteHitchLine(Header);
    SaHitchStacks::Start(CommandLine, GHitch.ThresholdMs);
    UE_LOG(LogSaProfileSystems, Display, TEXT("Hitch log: frames over %.1f ms after %.1f s, at most %d log lines; rows in %s."),
        GHitch.ThresholdMs, GHitch.Warmup, GHitch.MaxLines, *Path);
}

// The drawn frame that just ended (DeltaSeconds long), logged when over the threshold. The
// game thread time is the engine's for the last frame; the render thread and GPU times are the
// latest completed ones and may be a frame behind.
void HitchFrame(float DeltaSeconds)
{
    const float FrameMs = DeltaSeconds * 1000.f;
    const bool bWarm = GHitch.Elapsed >= GHitch.Warmup;
    GHitch.Elapsed += DeltaSeconds;
    if (bWarm)
    {
        ++GHitch.Frames;
    }
    if (bWarm && FrameMs > GHitch.ThresholdMs)
    {
        ++GHitch.Hitches;
        if (FrameMs > GHitch.WorstMs)
        {
            GHitch.WorstMs = FrameMs;
            GHitch.WorstAt = GHitch.Elapsed;
        }
        const float GameMs = static_cast<float>(FPlatformTime::ToMilliseconds(GGameThreadTime));
        const float RenderMs = static_cast<float>(FPlatformTime::ToMilliseconds(GRenderThreadTime));
        const float GpuMs = static_cast<float>(FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles(0)));
        double Attributed = 0.0;
        int32 TopSystem = kCount;
        double TopMs = 0.0;
        for (int32 S = 0; S < kCount; ++S)
        {
            Attributed += GState.FrameCpu[S];
            if (GState.FrameCpu[S] > TopMs)
            {
                TopMs = GState.FrameCpu[S];
                TopSystem = S;
            }
        }
        const double OtherMs = FMath::Max(0.0, GameMs - Attributed);
        if (OtherMs > TopMs)
        {
            TopSystem = kCount;
        }
        ++GHitch.Top[TopSystem];
        const int32 Loads = GetNumAsyncPackages();
        const int32 Wanting = IStreamingManager::Get().GetNumWantingResources();
        const int32 Pso = PipelineStateCache::GetNumActivePipelinePrecompileTasks();
        // The systems that took time, the most first.
        TArray<TPair<double, int32>, TInlineAllocator<kCount>> Costs;
        for (int32 S = 0; S < kCount; ++S)
        {
            if (GState.FrameCpu[S] >= 0.05)
            {
                Costs.Add({GState.FrameCpu[S], S});
            }
        }
        Costs.Sort([](const TPair<double, int32>& A, const TPair<double, int32>& B) { return A.Key > B.Key; });
        FString Systems;
        for (const TPair<double, int32>& Cost : Costs)
        {
            Systems += FString::Printf(TEXT("%s %.2f, "), kNames[Cost.Value], Cost.Key);
        }
        int32 StackSamples = 0;
        if (SaHitchStacks::HitchLogSampling())
        {
            SaHitchStacks::FHitchInfo Info;
            Info.TimeSeconds = GHitch.Elapsed;
            Info.FrameMs = FrameMs;
            Info.GameMs = GameMs;
            Info.RenderMs = RenderMs;
            Info.GpuMs = GpuMs;
            Info.Steps = GHitch.Steps;
            Info.Components = GHitch.Components;
            Info.Collections = GHitch.Collections;
            Info.CollectMs = static_cast<float>(GHitch.CollectMs);
            Info.AsyncPackages = Loads;
            Info.TexturesWanting = Wanting;
            Info.PsoPrecompiles = Pso;
            Info.Systems = Systems + FString::Printf(TEXT("other %.2f"), OtherMs);
            StackSamples = SaHitchStacks::KeepLastFrame(Info);
        }
        FString Row = FString::Printf(TEXT("%.3f,%.3f,%.3f,%.3f,%.3f,%d,%d,%d,%.3f,%d,%d,%.3f"), GHitch.Elapsed, FrameMs, GameMs,
            RenderMs, GpuMs, GHitch.Steps, GHitch.Components, GHitch.Collections, GHitch.CollectMs, Loads, Wanting, OtherMs);
        for (int32 S = 0; S < kCount; ++S)
        {
            Row += FString::Printf(TEXT(",%.3f"), GState.FrameCpu[S]);
        }
        Row += FString::Printf(TEXT(",%d,%d"), Pso, StackSamples);
        WriteHitchLine(Row);
        if (GHitch.Lines < GHitch.MaxLines)
        {
            ++GHitch.Lines;
            UE_LOG(LogSaProfileSystems, Display,
                TEXT("Hitch at %.2f s: frame %.2f ms (game thread %.2f, render thread %.2f, GPU %.2f), steps %d, components %d, ")
                TEXT("gc %d (%.2f ms), async packages %d, textures wanting %d, PSO precompiles %d; %sother game thread %.2f ms; ")
                TEXT("%d stack samples."),
                GHitch.Elapsed, FrameMs, GameMs, RenderMs, GpuMs, GHitch.Steps, GHitch.Components, GHitch.Collections,
                GHitch.CollectMs, Loads, Wanting, Pso, *Systems, OtherMs, StackSamples);
        }
    }
    GHitch.Steps = 0;
    GHitch.Components = 0;
    GHitch.Collections = 0;
    GHitch.CollectMs = 0.0;
}

void Apply(ESaSystem System, bool bHide)
{
    if (System == ESaSystem::Count)
    {
        return;
    }
    for (const TWeakObjectPtr<USceneComponent>& Component : GState.Components[static_cast<int32>(System)])
    {
        if (USceneComponent* C = Component.Get())
        {
            C->SetHiddenInGame(bHide, true);
        }
    }
}

void CloseWindow()
{
    if (GState.Windows.IsEmpty())
    {
        return;
    }
    FWindow& W = GState.Windows.Last();
    W.FrameMs = Median(W.Frame);
    W.RenderMs = Median(W.Render);
    W.GpuMs = Median(W.Gpu);
    W.Frame.Empty();
    W.Render.Empty();
    W.Gpu.Empty();
}

}

namespace SaProfileSystems
{

bool Enabled()
{
    return GState.bEnabled;
}

const TCHAR* Name(ESaSystem System)
{
    const int32 Index = static_cast<int32>(System);
    return Index >= 0 && Index < kCount ? kNames[Index] : TEXT("none");
}

void Start(const TCHAR* CommandLine, const FString& Name)
{
    for (int32 S = 0; S < kCount; ++S)
    {
        Apply(static_cast<ESaSystem>(S), false);
    }
    GState = FState();
    StartHitchLog(CommandLine, Name);
    SaHitchMark::Start(CommandLine);
    GMarkScopes = SaHitchMark::Enabled();
    StartConsoleAt(CommandLine);
    FString List;
    const bool bValue = FParse::Value(CommandLine, TEXT("SaProfileSystems="), List);
    if (!bValue && !FParse::Param(CommandLine, TEXT("SaProfileSystems")))
    {
        return;
    }
    GState.bEnabled = true;
    GState.Name = Name.IsEmpty() ? FString(TEXT("systems")) : Name;
    GState.bToggle = !FParse::Param(CommandLine, TEXT("SaProfileSystemsNoToggle"));
    FParse::Value(CommandLine, TEXT("SaProfileSystemsWarmup="), GState.Warmup);
    FParse::Value(CommandLine, TEXT("SaProfileSystemsWindow="), GState.Window);
    GState.Window = FMath::Max(GState.Window, 0.5);
    GState.Settle = FMath::Min(0.3, GState.Window * 0.25);
    TArray<FString> Names;
    List.ParseIntoArray(Names, TEXT(","));
    for (int32 S = 0; S < kCount; ++S)
    {
        const ESaSystem System = static_cast<ESaSystem>(S);
        if (Hideable(System) && (Names.IsEmpty() || Names.Contains(kNames[S])))
        {
            GState.Toggled.Add(System);
        }
    }
    for (TArray<float>& Values : GState.Cpu)
    {
        Values.Reserve(1 << 15);
    }
    UE_LOG(LogSaProfileSystems, Display,
        TEXT("Systems: profiling from %.1f s, %s (windows of %.1f s)."), GState.Warmup,
        GState.bToggle ? *FString::Printf(TEXT("%d systems hidden in turn"), GState.Toggled.Num()) : TEXT("game thread scopes only"),
        GState.Window);
}

void Register(ESaSystem System, USceneComponent* Component)
{
    if (!GState.bEnabled || !Component || System == ESaSystem::Count)
    {
        return;
    }
    GState.Components[static_cast<int32>(System)].AddUnique(Component);
    if (GState.HiddenNow == System)
    {
        Component->SetHiddenInGame(true, true);
    }
}

bool Hidden(ESaSystem System)
{
    return GState.bEnabled && GState.HiddenNow == System;
}

void Frame(float DeltaSeconds)
{
    ConsoleAtFrame(DeltaSeconds);
    SaHitchMark::Frame(DeltaSeconds, GState.FrameCpu, kCount, GHitch.Steps, GHitch.Components);
    if (GHitch.bEnabled)
    {
        HitchFrame(DeltaSeconds);
    }
    else
    {
        GHitch.Steps = 0;
        GHitch.Components = 0;
    }
    if (!GState.bEnabled)
    {
        FMemory::Memzero(GState.FrameCpu);
        return;
    }
    // The frame just ended: its game thread times, then the sample of its window.
    const bool bWarm = GState.Elapsed >= GState.Warmup;
    if (bWarm)
    {
        ++GState.Frames;
        for (int32 S = 0; S < kCount; ++S)
        {
            GState.Cpu[S].Add(static_cast<float>(GState.FrameCpu[S]));
        }
    }
    FMemory::Memzero(GState.FrameCpu);
    GState.Elapsed += DeltaSeconds;
    if (!bWarm || !GState.bToggle || GState.Toggled.IsEmpty())
    {
        return;
    }
    // Components created during a window (an HLOD proxy that loaded) are hidden too.
    Apply(GState.HiddenNow, true);
    // The thread and GPU times are the latest completed values, a frame or two behind: the
    // first Settle seconds of a window are not sampled.
    if (GState.Slot >= 0 && GState.Elapsed - GState.SlotStart >= GState.Settle && !GState.Windows.IsEmpty())
    {
        FWindow& W = GState.Windows.Last();
        W.Frame.Add(DeltaSeconds * 1000.f);
        W.Render.Add(static_cast<float>(FPlatformTime::ToMilliseconds(GRenderThreadTime)));
        W.Gpu.Add(static_cast<float>(FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles(0))));
    }
    if (GState.Slot < 0 || GState.Elapsed - GState.SlotStart >= GState.Window)
    {
        CloseWindow();
        ++GState.Slot;
        GState.SlotStart = GState.Elapsed;
        // Baseline, system 0, baseline, system 1, ... and round again.
        const ESaSystem Next = (GState.Slot & 1) ? GState.Toggled[(GState.Slot / 2) % GState.Toggled.Num()] : ESaSystem::Count;
        Apply(GState.HiddenNow, false);
        GState.HiddenNow = Next;
        Apply(GState.HiddenNow, true);
        FWindow& W = GState.Windows.AddDefaulted_GetRef();
        W.Hidden = Next;
        const int32 Expected = FMath::CeilToInt32(GState.Window * 400.0);
        W.Frame.Reserve(Expected);
        W.Render.Reserve(Expected);
        W.Gpu.Reserve(Expected);
    }
}

bool HitchLogEnabled()
{
    return GHitch.bEnabled;
}

void NoteSteps(int32 Steps)
{
    GHitch.Steps += Steps;
}

void NoteComponentsCreated(int32 Count)
{
    GHitch.Components += Count;
}

FString FinishHitches()
{
    if (!GHitch.bEnabled)
    {
        return FString();
    }
    FString Tops;
    for (int32 S = 0; S <= kCount; ++S)
    {
        if (GHitch.Top[S] > 0)
        {
            Tops += FString::Printf(TEXT("%s %d, "), S < kCount ? kNames[S] : TEXT("other"), GHitch.Top[S]);
        }
    }
    const double Seconds = FMath::Max(GHitch.Elapsed - GHitch.Warmup, 1e-3);
    const FString Summary = FString::Printf(
        TEXT("%d of %lld frames over %.1f ms (%.2f a second), worst %.2f ms at %.1f s; largest game thread part: %sCSV Saved/Perf/%s-hitches.csv"),
        GHitch.Hitches, GHitch.Frames, GHitch.ThresholdMs, GHitch.Hitches / Seconds, GHitch.WorstMs, GHitch.WorstAt,
        Tops.IsEmpty() ? TEXT("none; ") : *Tops, *GHitch.Name);
    UE_LOG(LogSaProfileSystems, Display, TEXT("Hitches: %s."), *Summary);
    const FString Stacks = SaHitchStacks::Finish(GHitch.Name, [](uint8 System) { return SaProfileSystems::Name(static_cast<ESaSystem>(System)); });
    StopHitchLog();
    return Stacks.IsEmpty() ? Summary : Summary + TEXT("; ") + Stacks;
}

FString Finish()
{
    if (!GState.bEnabled)
    {
        return FString();
    }
    Apply(GState.HiddenNow, false);
    GState.HiddenNow = ESaSystem::Count;
    // The last window is incomplete: dropped.
    if (!GState.Windows.IsEmpty())
    {
        GState.Windows.Pop();
    }
    const auto Root = MakeShared<FJsonObject>();
    Root->SetNumberField(TEXT("warm_frames"), static_cast<double>(GState.Frames));
    Root->SetNumberField(TEXT("window_seconds"), GState.Window);
    TArray<TSharedPtr<FJsonValue>> Rows;
    FString Summary;
    for (int32 S = 0; S < kCount; ++S)
    {
        const ESaSystem System = static_cast<ESaSystem>(S);
        // Each hidden window against the mean of the baselines on either side of it.
        TArray<float> FrameDelta, RenderDelta, GpuDelta;
        for (int32 K = 1; K + 1 < GState.Windows.Num(); ++K)
        {
            const FWindow& W = GState.Windows[K];
            if (W.Hidden != System)
            {
                continue;
            }
            const FWindow& A = GState.Windows[K - 1];
            const FWindow& B = GState.Windows[K + 1];
            FrameDelta.Add((A.FrameMs + B.FrameMs) * 0.5f - W.FrameMs);
            RenderDelta.Add((A.RenderMs + B.RenderMs) * 0.5f - W.RenderMs);
            GpuDelta.Add((A.GpuMs + B.GpuMs) * 0.5f - W.GpuMs);
        }
        const TArray<float>& Cpu = GState.Cpu[S];
        double Sum = 0.0;
        for (const float V : Cpu)
        {
            Sum += V;
        }
        const float Mean = Cpu.IsEmpty() ? 0.f : static_cast<float>(Sum / Cpu.Num());
        const float P99 = Percentile(Cpu, 0.99);
        const auto Row = MakeShared<FJsonObject>();
        Row->SetStringField(TEXT("system"), kNames[S]);
        Row->SetNumberField(TEXT("game_thread_mean_ms"), Mean);
        Row->SetNumberField(TEXT("game_thread_p99_ms"), P99);
        Row->SetNumberField(TEXT("hidden_windows"), FrameDelta.Num());
        FString Line = FString::Printf(TEXT("Systems %s: game thread mean %.3f ms, p99 %.3f ms"), kNames[S], Mean, P99);
        if (!FrameDelta.IsEmpty())
        {
            Row->SetNumberField(TEXT("frame_delta_ms"), Median(FrameDelta));
            Row->SetNumberField(TEXT("render_thread_delta_ms"), Median(RenderDelta));
            Row->SetNumberField(TEXT("gpu_delta_ms"), Median(GpuDelta));
            Line += FString::Printf(TEXT("; hidden in %d windows: frame -%.3f ms, render thread -%.3f ms, GPU -%.3f ms"),
                FrameDelta.Num(), Median(FrameDelta), Median(RenderDelta), Median(GpuDelta));
        }
        UE_LOG(LogSaProfileSystems, Display, TEXT("%s."), *Line);
        Summary += FString::Printf(TEXT("%s %.3f%s; "), kNames[S], Mean,
            FrameDelta.IsEmpty() ? TEXT("") : *FString::Printf(TEXT("/%.3f/%.3f"), Median(FrameDelta), Median(GpuDelta)));
        Rows.Add(MakeShared<FJsonValueObject>(Row));
    }
    Root->SetArrayField(TEXT("systems"), Rows);
    FString Text;
    const auto Writer = TJsonWriterFactory<>::Create(&Text);
    FJsonSerializer::Serialize(Root, Writer);
    const FString Path = FPaths::ProjectSavedDir() / TEXT("Perf") / (GState.Name + TEXT("-systems.json"));
    FFileHelper::SaveStringToFile(Text, *Path);
    GState.bEnabled = false;
    return FString::Printf(TEXT("%d warm frames; system game-thread ms[/frame delta/GPU delta]: %sreport=%s"),
        static_cast<int32>(GState.Frames), *Summary, *Path);
}

}

FSaSystemScope::FSaSystemScope(ESaSystem InSystem)
    : System(InSystem)
{
    if ((!GState.bEnabled && !GHitch.bEnabled && !GMarkScopes) || !IsInGameThread())
    {
        System = ESaSystem::Count;
        return;
    }
    Start = FPlatformTime::Seconds();
    Parent = GState.Current;
    if (Parent)
    {
        // Exclusive time: the parent pauses while this scope runs.
        GState.FrameCpu[static_cast<int32>(Parent->System)] += (Start - Parent->Start) * 1000.0;
    }
    GState.Current = this;
    if (SaHitchStacks::GTrackScope.load(std::memory_order_relaxed))
    {
        SaHitchStacks::GActiveScope.store(static_cast<uint8>(System), std::memory_order_relaxed);
    }
}

FSaSystemScope::~FSaSystemScope()
{
    if (System == ESaSystem::Count)
    {
        return;
    }
    const double Now = FPlatformTime::Seconds();
    GState.FrameCpu[static_cast<int32>(System)] += (Now - Start) * 1000.0;
    GState.Current = Parent;
    if (Parent)
    {
        Parent->Start = Now;
    }
    if (SaHitchStacks::GTrackScope.load(std::memory_order_relaxed))
    {
        SaHitchStacks::GActiveScope.store(Parent ? static_cast<uint8>(Parent->System) : 0xFF, std::memory_order_relaxed);
    }
}
