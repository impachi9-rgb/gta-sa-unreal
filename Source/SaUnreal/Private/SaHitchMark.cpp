#include "SaHitchMark.h"

#include "SaFrameCpu.h"
#include "SaHitchStacks.h"
#include "SaProfileSystems.h"

#include "Async/Async.h"
#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "InputCoreTypes.h"
#include "Misc/App.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/OutputDevice.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "PipelineStateCache.h"
#include "RHIStats.h"
#include "RenderCore.h"
#include "RenderTimer.h"
#include "DynamicRHI.h"
#include "UObject/UObjectGlobals.h"

#include <atomic>

DEFINE_LOG_CATEGORY_STATIC(LogSaHitchMark, Log, All);

// The report is built from three rings kept all the time (frames, long frames' stacks in
// SaHitchStacks.cpp, log lines) and written on a worker thread, so the key itself costs the
// frame little: the copies, not the symbol lookups or the file.

namespace {

constexpr int32 kSystems = static_cast<int32>(ESaSystem::Count);
constexpr int32 kFrameRing = 4096;   // ten seconds at 400 frames a second
constexpr int32 kLogRing = 2048;
constexpr double kReportSeconds = 10.0;
constexpr double kNoticeSeconds = 6.0;

struct FFrameRow
{
    double EndSeconds{};
    uint64 FrameNumber{};
    float FrameMs{};
    float GameMs{};
    float RenderMs{};
    float GpuMs{};
    int16 Steps{};
    int16 Components{};
    int16 AsyncPackages{};
    int16 PsoPrecompiles{};
    float SystemMs[kSystems]{};
    // Where the wall time went (bug 345, SaFrameCpu.h); the engine's waits are its latest values.
    SaFrameCpu::FSample Cpu;
    float GameWaitMs{};
    float RenderWaitMs{};
    float RhiMs{};
    float SwapMs{};
};

struct FLogLine
{
    double Seconds{};
    uint64 FrameNumber{};
    FString Text;
};

// The game's log lines (categories LogSa*, and any warning or error) of the last seconds.
class FLogRing final : public FOutputDevice
{
public:
    FLogRing()
    {
        Lines.SetNum(kLogRing);
    }

    virtual void Serialize(const TCHAR* Text, ELogVerbosity::Type Verbosity, const FName& Category) override
    {
        const ELogVerbosity::Type Level = static_cast<ELogVerbosity::Type>(Verbosity & ELogVerbosity::VerbosityMask);
        if (Level == ELogVerbosity::NoLogging || !Text)
        {
            return;
        }
        FScopeLock Guard(&Lock);
        bool* Known = Wanted.Find(Category);
        if (!Known)
        {
            Known = &Wanted.Add(Category, Category.ToString().StartsWith(TEXT("LogSa")));
        }
        if (!*Known && Level > ELogVerbosity::Warning)
        {
            return;
        }
        FLogLine& Line = Lines[Head];
        Head = (Head + 1) % kLogRing;
        Count = FMath::Min(Count + 1, kLogRing);
        Line.Seconds = FPlatformTime::Seconds();
        Line.FrameNumber = GFrameCounter;
        Line.Text.Reset();
        Line.Text.Append(Category.ToString());
        if (Level <= ELogVerbosity::Warning)
        {
            Line.Text.Append(Level == ELogVerbosity::Warning ? TEXT(" (warning)") : TEXT(" (error)"));
        }
        Line.Text.Append(TEXT(": "));
        Line.Text.Append(Text);
    }

    virtual bool CanBeUsedOnAnyThread() const override
    {
        return true;
    }

    virtual bool CanBeUsedOnMultipleThreads() const override
    {
        return true;
    }

    void CopySince(double Since, TArray<FLogLine>& Out)
    {
        FScopeLock Guard(&Lock);
        for (int32 I = 0; I < Count; ++I)
        {
            const FLogLine& Line = Lines[(Head - Count + I + kLogRing) % kLogRing];
            if (Line.Seconds >= Since)
            {
                Out.Add(Line);
            }
        }
    }

private:
    FCriticalSection Lock;
    TMap<FName, bool> Wanted;
    TArray<FLogLine> Lines;
    int32 Head{};
    int32 Count{};
};

struct FState
{
    bool bOn{};
    float ThresholdMs{33.f};
    TArray<FFrameRow> Rows;
    int32 Head{};
    int32 Count{};
    double Elapsed{};
    TArray<double> MarkAt;
    TFunction<FString()> Where;
    std::atomic<bool> bWriting{false};
    FCriticalSection NoticeLock;
    FString Notice;
    double NoticeUntil{};
};

FState GMark;
// Added to GLog once per process and never removed (the log outlives every run).
FLogRing* GLogRing = nullptr;

void SetNotice(const FString& Text)
{
    FScopeLock Guard(&GMark.NoticeLock);
    GMark.Notice = Text;
    GMark.NoticeUntil = FPlatformTime::Seconds() + kNoticeSeconds;
}

FString SystemsText(const FFrameRow& Row)
{
    TArray<TPair<float, int32>, TInlineAllocator<kSystems>> Costs;
    float Attributed = 0.f;
    for (int32 S = 0; S < kSystems; ++S)
    {
        Attributed += Row.SystemMs[S];
        if (Row.SystemMs[S] >= 0.05f)
        {
            Costs.Add({Row.SystemMs[S], S});
        }
    }
    Costs.Sort([](const TPair<float, int32>& A, const TPair<float, int32>& B) { return A.Key > B.Key; });
    FString Text;
    for (const TPair<float, int32>& Cost : Costs)
    {
        Text += FString::Printf(TEXT("%s %.2f, "), SaProfileSystems::Name(static_cast<ESaSystem>(Cost.Value)), Cost.Key);
    }
    return Text + FString::Printf(TEXT("other %.2f"), FMath::Max(0.f, Row.GameMs - Attributed));
}

// What the frame's wall time was spent on (bug 345). The thread CPU times are exact cycle counts
// over the same interval as the wall time; the engine's waits (game thread idle, render thread
// idle, present) are its latest per-frame values and may belong to the frame before.
FString WhereTimeWent(const FFrameRow& Row)
{
    const SaFrameCpu::FSample& C = Row.Cpu;
    if (!SaFrameCpu::Available())
    {
        return FString::Printf(TEXT("engine waits: game thread %.1f, render thread %.1f, present %.1f; GC %.1f ms, sync loads %d, load flushes %d"),
            Row.GameWaitMs, Row.RenderWaitMs, Row.SwapMs, C.GcMs, C.SyncLoads, C.LoadFlushes);
    }
    const float Wall = FMath::Max(C.WallMs, 0.001f);
    const int32 Cores = SaFrameCpu::Cores();
    FString Verdict;
    if (C.GcMs > 0.3f * Wall)
    {
        Verdict = TEXT("garbage collection");
    }
    else if (C.SyncLoads > 0 || C.LoadFlushes > 0)
    {
        Verdict = TEXT("a synchronous load or a flush of async loading");
    }
    else if (C.GameCpuMs > 0.7f * Wall)
    {
        Verdict = TEXT("the game thread ran (CPU work; see the systems and stacks)");
    }
    else if (C.RenderCpuMs > 0.7f * Wall || C.RhiCpuMs > 0.7f * Wall)
    {
        Verdict = TEXT("the render or RHI thread ran and the game thread waited for it");
    }
    else if (C.OthersBusyCores > 0.8f * Cores)
    {
        Verdict = FString::Printf(TEXT("not scheduled: other processes held %.1f of %d cores"), C.OthersBusyCores, Cores);
    }
    else if (Row.SwapMs > 0.5f * Wall)
    {
        Verdict = TEXT("present (swap chain) wait");
    }
    else if (Row.GameWaitMs > 0.5f * Wall)
    {
        Verdict = TEXT("the game thread waited in an engine wait (render thread, GPU or a task) while no thread of ours ran much");
    }
    else
    {
        Verdict = TEXT("no thread of ours ran and no engine wait counted it: blocked in the OS or a driver (I/O, page faults, a lock)");
    }
    return FString::Printf(TEXT("CPU of the %.1f ms: process %.1f (game thread %.1f, render %.1f, RHI %s); engine waits: game thread %.1f, ")
        TEXT("render thread %.1f, RHI busy %.1f, present %.1f; GC %.1f ms, sync loads %d, load flushes %d; machine %.1f of %d cores busy, ")
        TEXT("other processes %.1f => %s"),
        C.WallMs, C.ProcessCpuMs, C.GameCpuMs, C.RenderCpuMs, C.RhiCpuMs < 0.f ? TEXT("none") : *FString::Printf(TEXT("%.1f"), C.RhiCpuMs),
        Row.GameWaitMs, Row.RenderWaitMs, Row.RhiMs, Row.SwapMs, C.GcMs, C.SyncLoads, C.LoadFlushes, C.MachineBusyCores, Cores,
        C.OthersBusyCores, *Verdict);
}

const TCHAR* ScopeName(uint8 System)
{
    return SaProfileSystems::Name(static_cast<ESaSystem>(System));
}

FAutoConsoleCommand GHitchMarkCommand(TEXT("sa.HitchMark"),
    TEXT("Writes the last ten seconds of frame times, long frames' stacks and the game's log to Saved/Hitches (the F9 key)."),
    FConsoleCommandDelegate::CreateLambda([] { SaHitchMark::Mark(TEXT("console")); }));

}

namespace SaHitchMark
{

void Start(const TCHAR* CommandLine)
{
    GMark.bOn = !FParse::Param(CommandLine, TEXT("SaNoHitchMark"));
#if UE_BUILD_SHIPPING
    GMark.bOn = FParse::Param(CommandLine, TEXT("SaHitchMark"));
#endif
    GMark.Head = 0;
    GMark.Count = 0;
    GMark.Elapsed = 0.0;
    GMark.MarkAt.Reset();
    if (!GMark.bOn)
    {
        GMark.Rows.Empty();
        return;
    }
    GMark.ThresholdMs = 33.f;
    FParse::Value(CommandLine, TEXT("SaHitchMarkMs="), GMark.ThresholdMs);
    GMark.ThresholdMs = FMath::Max(GMark.ThresholdMs, 1.f);
    float FromMs = FMath::Min(25.f, GMark.ThresholdMs * 0.75f);
    FParse::Value(CommandLine, TEXT("SaHitchMarkFrom="), FromMs);
    // -SaHitchMarkAt=<s>[,<s>...]: marks at those seconds of drawn frames (unattended checks).
    FString At;
    if (FParse::Value(CommandLine, TEXT("SaHitchMarkAt="), At, false))
    {
        TArray<FString> Parts;
        At.ParseIntoArray(Parts, TEXT(","));
        for (const FString& Part : Parts)
        {
            GMark.MarkAt.Add(FCString::Atod(*Part));
        }
        GMark.MarkAt.Sort();
    }
    GMark.Rows.SetNumZeroed(kFrameRing);
    SaFrameCpu::Start();
    if (!GLogRing && GLog)
    {
        GLogRing = new FLogRing();
        GLog->AddOutputDevice(GLogRing);
    }
    // The stack sampler only with -SaHitchMarkStacks: always on, it suspended four threads every
    // millisecond of each frame past FromMs, which made the frame longer still and held the game
    // at ~24 FPS once one frame was slow (2026-12-03, the owner's 50 % render scale run).
    const bool bStacks = FParse::Param(CommandLine, TEXT("SaHitchMarkStacks"));
    if (bStacks)
    {
        SaHitchStacks::StartMark(CommandLine, FromMs);
    }
    UE_LOG(LogSaHitchMark, Display,
        TEXT("Hitch mark: F9 (or sa.HitchMark) writes the last %.0f s of frame times to Saved/Hitches%s."),
        kReportSeconds, bStacks ? *FString::Printf(TEXT("; frames over %.1f ms keep their stacks (sampled from %.1f ms)"), GMark.ThresholdMs, FromMs)
                                : TEXT(" (stacks: -SaHitchMarkStacks)"));
}

bool Enabled()
{
    return GMark.bOn;
}

void SetWhere(TFunction<FString()> Where)
{
    GMark.Where = MoveTemp(Where);
}

void Frame(float DeltaSeconds, const double* SystemMs, int32 Count, int32 Steps, int32 Components)
{
    if (!GMark.bOn)
    {
        return;
    }
    const double Now = FPlatformTime::Seconds();
    FFrameRow& Row = GMark.Rows[GMark.Head];
    GMark.Head = (GMark.Head + 1) % kFrameRing;
    GMark.Count = FMath::Min(GMark.Count + 1, kFrameRing);
    Row.EndSeconds = Now;
    // Called at the start of a frame's tick: the row is the frame before, the one whose log lines
    // carry GFrameCounter - 1 (the report printed GFrameCounter before bug 345, a frame late).
    Row.FrameNumber = GFrameCounter - 1;
    Row.FrameMs = DeltaSeconds * 1000.f;
    Row.GameMs = static_cast<float>(FPlatformTime::ToMilliseconds(GGameThreadTime));
    Row.RenderMs = static_cast<float>(FPlatformTime::ToMilliseconds(GRenderThreadTime));
    Row.GpuMs = static_cast<float>(FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles(0)));
    Row.Steps = static_cast<int16>(FMath::Min(Steps, 32767));
    Row.Components = static_cast<int16>(FMath::Min(Components, 32767));
    Row.AsyncPackages = static_cast<int16>(FMath::Min(GetNumAsyncPackages(), 32767));
    Row.PsoPrecompiles = static_cast<int16>(FMath::Min(PipelineStateCache::GetNumActivePipelinePrecompileTasks(), 32767));
    for (int32 S = 0; S < kSystems; ++S)
    {
        Row.SystemMs[S] = S < Count && SystemMs ? static_cast<float>(SystemMs[S]) : 0.f;
    }
    Row.Cpu = SaFrameCpu::Sample();
    Row.GameWaitMs = static_cast<float>(FPlatformTime::ToMilliseconds(GGameThreadWaitTime));
    Row.RenderWaitMs = static_cast<float>(FPlatformTime::ToMilliseconds(GRenderThreadWaitTime));
    Row.RhiMs = static_cast<float>(FPlatformTime::ToMilliseconds(GRHIThreadTime));
    Row.SwapMs = static_cast<float>(FPlatformTime::ToMilliseconds(GSwapBufferTime));
    if (Row.FrameMs > GMark.ThresholdMs && !SaHitchStacks::HitchLogSampling())
    {
        SaHitchStacks::FHitchInfo Info;
        Info.TimeSeconds = Now;
        Info.FrameMs = Row.FrameMs;
        Info.GameMs = Row.GameMs;
        Info.RenderMs = Row.RenderMs;
        Info.GpuMs = Row.GpuMs;
        Info.Steps = Row.Steps;
        Info.Components = Row.Components;
        Info.AsyncPackages = Row.AsyncPackages;
        Info.PsoPrecompiles = Row.PsoPrecompiles;
        Info.Systems = SystemsText(Row);
        SaHitchStacks::KeepLastFrameForMark(Info, Now);
    }
    GMark.Elapsed += DeltaSeconds;
    bool bMark = false;
    while (!GMark.MarkAt.IsEmpty() && GMark.MarkAt[0] <= GMark.Elapsed)
    {
        GMark.MarkAt.RemoveAt(0);
        bMark = true;
    }
    if (bMark)
    {
        Mark(TEXT("-SaHitchMarkAt"));
    }
    // F9 has no action in the game's default controls (CControllerConfigManager binds only F5,
    // the radio's track skip, among the function keys) and F10 opens the graphics options.
    UWorld* World = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    const APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
    if (Player && Player->WasInputKeyJustPressed(EKeys::F9))
    {
        Mark(TEXT("F9"));
    }
}

void Mark(const TCHAR* Why)
{
    if (!GMark.bOn)
    {
        UE_LOG(LogSaHitchMark, Display, TEXT("Hitch mark (%s): off (-SaNoHitchMark)."), Why);
        return;
    }
    if (GMark.bWriting.exchange(true))
    {
        SetNotice(TEXT("Hitch report: still writing the previous one"));
        return;
    }
    const double Now = FPlatformTime::Seconds();
    const double Since = Now - kReportSeconds;
    TArray<FFrameRow> Rows;
    Rows.Reserve(GMark.Count);
    for (int32 I = 0; I < GMark.Count; ++I)
    {
        const FFrameRow& Row = GMark.Rows[(GMark.Head - GMark.Count + I + kFrameRing) % kFrameRing];
        if (Row.EndSeconds >= Since)
        {
            Rows.Add(Row);
        }
    }
    TArray<FLogLine> Log;
    if (GLogRing)
    {
        GLogRing->CopySince(Since, Log);
    }
    const FString Where = GMark.Where ? GMark.Where() : FString(TEXT("unknown (no game mode)"));
    TSharedPtr<SaHitchStacks::FMarkStacks> Stacks = SaHitchStacks::CopyMark(Since);
    if (Stacks)
    {
        for (SaHitchStacks::FMarkStacks::FFrame& Frame : Stacks->Frames)
        {
            Frame.Info.TimeSeconds = Frame.EndSeconds - Now;
        }
    }
    const FString Stamp = FDateTime::Now().ToString(TEXT("%Y-%m-%d_%H-%M-%S"));
    const FString Folder = FPaths::ProjectSavedDir() / TEXT("Hitches");
    const FString TextPath = FPaths::ConvertRelativePathToFull(Folder / (Stamp + TEXT(".txt")));
    const FString JsonPath = FPaths::ConvertRelativePathToFull(Folder / (Stamp + TEXT(".json")));
    const FString Header = FString::Printf(TEXT("SA-Unreal hitch mark (%s) at %s local time, frame %llu; build %s %s"), Why,
        *FDateTime::Now().ToString(TEXT("%Y-%m-%d %H:%M:%S")), static_cast<unsigned long long>(GFrameCounter),
        LexToString(FApp::GetBuildConfiguration()), FApp::GetBuildVersion());
    const float Threshold = GMark.ThresholdMs;
    UE_LOG(LogSaHitchMark, Display, TEXT("Hitch mark (%s): writing the last %.0f s (%d frames) to %s."), Why, kReportSeconds, Rows.Num(),
        *TextPath);
    SetNotice(TEXT("Hitch report: writing..."));
    Async(EAsyncExecution::Thread, [Rows = MoveTemp(Rows), Log = MoveTemp(Log), Stacks, Where, Header, Threshold, Now, TextPath,
                                       JsonPath]()
    {
        TArray<FString> Lines;
        Lines.Add(Header);
        Lines.Add(FString::Printf(TEXT("Where: %s"), *Where));
        double Sum = 0.0;
        float Worst = 0.f;
        double WorstAt = 0.0;
        int32 Over16 = 0, OverThreshold = 0;
        for (const FFrameRow& Row : Rows)
        {
            Sum += Row.FrameMs;
            Over16 += Row.FrameMs > 16.7f;
            OverThreshold += Row.FrameMs > Threshold;
            if (Row.FrameMs > Worst)
            {
                Worst = Row.FrameMs;
                WorstAt = Row.EndSeconds - Now;
            }
        }
        const double Mean = Rows.IsEmpty() ? 0.0 : Sum / Rows.Num();
        Lines.Add(FString::Printf(TEXT("Last %.0f s: %d frames, mean %.2f ms (%.0f FPS), worst %.1f ms at %+.2f s; over 16.7 ms: %d; over %.1f ms: %d."),
            kReportSeconds, Rows.Num(), Mean, Mean > 0.0 ? 1000.0 / Mean : 0.0, Worst, WorstAt, Over16, Threshold, OverThreshold));
        if (SaFrameCpu::Available() && !Rows.IsEmpty())
        {
            double Others = 0.0, Process = 0.0, Wall = 0.0;
            float OthersMax = 0.f;
            for (const FFrameRow& Row : Rows)
            {
                Others += Row.Cpu.OthersBusyCores * Row.Cpu.WallMs;
                Process += Row.Cpu.ProcessCpuMs;
                Wall += Row.Cpu.WallMs;
                OthersMax = FMath::Max(OthersMax, Row.Cpu.OthersBusyCores);
            }
            Lines.Add(FString::Printf(TEXT("Machine: %d logical cores; this process used %.1f cores, other processes %.1f (at most %.1f in a 0.25 s window)."),
                SaFrameCpu::Cores(), Wall > 0.0 ? Process / Wall : 0.0, Wall > 0.0 ? Others / Wall : 0.0, OthersMax));
        }
        Lines.Add(FString());
        Lines.Add(FString::Printf(TEXT("Frames over %.1f ms (seconds before the mark; game/render thread and GPU ms are the engine's latest; ")
            TEXT("systems are the port's SA_SYSTEM_SCOPE game thread ms):"), Threshold));
        for (const FFrameRow& Row : Rows)
        {
            if (Row.FrameMs > Threshold)
            {
                Lines.Add(FString::Printf(TEXT("  %+.2f s  frame %llu: %.1f ms (game thread %.1f, render thread %.1f, GPU %.1f), steps %d, ")
                    TEXT("components %d, async packages %d, PSO precompiles %d; %s"),
                    Row.EndSeconds - Now, static_cast<unsigned long long>(Row.FrameNumber), Row.FrameMs, Row.GameMs, Row.RenderMs, Row.GpuMs,
                    Row.Steps, Row.Components, Row.AsyncPackages, Row.PsoPrecompiles, *SystemsText(Row)));
                Lines.Add(FString::Printf(TEXT("      %s"), *WhereTimeWent(Row)));
            }
        }
        Lines.Add(FString());
        FString StackSummary = TEXT("no stacks (the sampler is not running)");
        if (Stacks)
        {
            Lines.Add(TEXT("Their stacks (thread, samples of the frame's samples of that thread, innermost functions outside the OS < callers, ")
                TEXT("[the port's function it came from]):"));
            if (Stacks->Frames.IsEmpty())
            {
                Lines.Add(TEXT("  none kept"));
            }
            StackSummary = SaHitchStacks::WriteMark(*Stacks, JsonPath, &ScopeName, Lines);
            Lines.Add(FString::Printf(TEXT("  (%s; python tools/hitch_report.py \"%s\" ranks them)"), *StackSummary, *JsonPath));
            Lines.Add(FString());
        }
        Lines.Add(TEXT("Frame times, ms, oldest first (* over the threshold); each line starts with its seconds before the mark:"));
        FString Line;
        for (int32 I = 0; I < Rows.Num(); ++I)
        {
            if (I % 20 == 0)
            {
                if (!Line.IsEmpty())
                {
                    Lines.Add(Line);
                }
                Line = FString::Printf(TEXT("  %+6.2f "), Rows[I].EndSeconds - Now);
            }
            Line += FString::Printf(TEXT(" %5.1f%s"), Rows[I].FrameMs, Rows[I].FrameMs > Threshold ? TEXT("*") : TEXT(" "));
        }
        if (!Line.IsEmpty())
        {
            Lines.Add(Line);
        }
        Lines.Add(FString());
        Lines.Add(TEXT("The game's log of those seconds (LogSa* and warnings), seconds before the mark and frame number:"));
        for (const FLogLine& Entry : Log)
        {
            Lines.Add(FString::Printf(TEXT("  %+.3f s  %llu  %s"), Entry.Seconds - Now, static_cast<unsigned long long>(Entry.FrameNumber),
                *Entry.Text));
        }
        FFileHelper::SaveStringArrayToFile(Lines, *TextPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
        UE_LOG(LogSaHitchMark, Display, TEXT("Hitch mark: %s: %d frames, worst %.1f ms, %d over %.1f ms; stacks: %s."), *TextPath,
            Rows.Num(), Worst, OverThreshold, Threshold, *StackSummary);
        SetNotice(FString::Printf(TEXT("Hitch report saved: Saved/Hitches/%s (%d frames over %.0f ms, worst %.0f ms)"),
            *FPaths::GetCleanFilename(TextPath), OverThreshold, Threshold, Worst));
        GMark.bWriting.store(false);
    });
}

void DrawNotice(UCanvas* Canvas)
{
    FString Text;
    {
        FScopeLock Guard(&GMark.NoticeLock);
        if (GMark.Notice.IsEmpty() || FPlatformTime::Seconds() > GMark.NoticeUntil)
        {
            return;
        }
        Text = GMark.Notice;
    }
    if (!Canvas || !GEngine)
    {
        return;
    }
    // As the FPS panel (SaHud.cpp): the large engine font at its own size, whole-step scale.
    UFont* Font = GEngine->GetLargeFont();
    const float Scale = FMath::Max(1.f, FMath::FloorToFloat(Canvas->ClipY / 2160.f));
    float Width = 0.f, Height = 0.f;
    Canvas->StrLen(Font, Text, Width, Height);
    Width *= Scale;
    Height *= Scale;
    const float Pad = 8.f * Scale;
    const FVector2D Origin((Canvas->ClipX - Width) * 0.5f - Pad, 16.f * Scale);
    FCanvasTileItem Box(Origin, FVector2D(Width + Pad * 2.f, Height + Pad * 2.f), FLinearColor(0.f, 0.f, 0.f, 0.6f));
    Box.BlendMode = SE_BLEND_Translucent;
    Canvas->DrawItem(Box);
    FCanvasTextItem Item(Origin + FVector2D(Pad, Pad), FText::FromString(Text), Font, FLinearColor(1.f, 0.9f, 0.55f));
    Item.Scale = FVector2D(Scale, Scale);
    Item.EnableShadow(FLinearColor(0.f, 0.f, 0.f, 0.8f), FVector2D(Scale, Scale));
    Canvas->DrawItem(Item);
}

}
