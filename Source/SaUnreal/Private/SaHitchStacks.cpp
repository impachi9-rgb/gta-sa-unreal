#include "SaHitchStacks.h"

#include "HAL/PlatformProcess.h"
#include "HAL/PlatformStackWalk.h"
#include "HAL/PlatformTime.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "HAL/ThreadManager.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "PipelineStateCache.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "RenderingThread.h"
#include "Serialization/JsonWriter.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogSaHitchStacks, Log, All);

namespace SaHitchStacks
{
std::atomic<uint8> GActiveScope{0xFF};
std::atomic<bool> GTrackScope{false};
}

namespace {

#if PLATFORM_WINDOWS
// dbghelp as the engine initialises it names nothing in the OS modules (no symbol server): their
// frames came out as "ntdll.dll+0x0", and a thread suspended in a wait looked busy to
// hitch_report.py. The module's base and the nearest export at or below the address name them:
// the Nt*/Zw* system call stubs and the KERNELBASE waits are all exported.
void NameFromModuleExports(const uint64 Pc, FString& Function, FString& Module, uint64& Offset)
{
    HMODULE Handle = nullptr;
    if (!::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(Pc), &Handle) || !Handle)
    {
        return;
    }
    const uint8* Base = reinterpret_cast<const uint8*>(Handle);
    Offset = Pc - reinterpret_cast<uint64>(Base);
    if (Module.IsEmpty())
    {
        WCHAR Path[MAX_PATH];
        if (::GetModuleFileNameW(Handle, Path, MAX_PATH))
        {
            Module = FPaths::GetCleanFilename(FString(Path));
        }
    }
    if (!Function.IsEmpty())
    {
        return;
    }
    const auto* Dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(Base);
    if (Dos->e_magic != IMAGE_DOS_SIGNATURE)
    {
        return;
    }
    const auto* Nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(Base + Dos->e_lfanew);
    if (Nt->Signature != IMAGE_NT_SIGNATURE || Nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC)
    {
        return;
    }
    const IMAGE_DATA_DIRECTORY& Dir = Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    if (!Dir.VirtualAddress || !Dir.Size)
    {
        return;
    }
    const auto* Exports = reinterpret_cast<const IMAGE_EXPORT_DIRECTORY*>(Base + Dir.VirtualAddress);
    const auto* Names = reinterpret_cast<const uint32*>(Base + Exports->AddressOfNames);
    const auto* Ordinals = reinterpret_cast<const uint16*>(Base + Exports->AddressOfNameOrdinals);
    const auto* Functions = reinterpret_cast<const uint32*>(Base + Exports->AddressOfFunctions);
    uint32 Best = 0;
    const char* BestName = nullptr;
    for (uint32 Index = 0; Index < Exports->NumberOfNames; ++Index)
    {
        const uint32 Rva = Functions[Ordinals[Index]];
        // A forwarder's "address" points into the export directory: not code.
        if (Rva >= Dir.VirtualAddress && Rva < Dir.VirtualAddress + Dir.Size)
        {
            continue;
        }
        if (Rva <= Offset && Rva >= Best)
        {
            Best = Rva;
            BestName = reinterpret_cast<const char*>(Base + Names[Index]);
        }
    }
    if (BestName)
    {
        Function = ANSI_TO_TCHAR(BestName);
    }
}
#endif

constexpr int32 kMaxDepth = 64;
constexpr int32 kMaxThreads = 4;
// A frame keeps at most this many samples (about two seconds of four threads at 1 ms); a longer
// frame (a load screen) keeps its first ones.
constexpr int32 kMaxSamplesPerFrame = 8192;

struct FRawSample
{
    uint8 Thread{};
    uint8 Depth{};
    uint8 Scope{0xFF};
    int16 PsoPrecompiles{};
    float AtMs{};
    uint64 Pc[kMaxDepth];
};

struct FWatchedThread
{
    uint32 Id{};
    FString Label;
};

struct FKeptSample
{
    uint8 Thread{};
    uint8 Scope{0xFF};
    int16 PsoPrecompiles{};
    float AtMs{};
    int32 Stack{-1};
};

struct FKeptHitch
{
    SaHitchStacks::FHitchInfo Info;
    TArray<FKeptSample> Samples;
};

class FSampler final : public FRunnable
{
public:
    float FromMs{6.f};
    float EveryMs{1.f};
    TArray<FWatchedThread, TFixedAllocator<kMaxThreads>> Threads;

    // The frame being watched (game thread writes at OnBeginFrame, the sampler reads).
    FCriticalSection Lock;
    uint64 FrameId{};
    uint64 FrameStart{};
    uint64 PreviousId{~0ull};
    TArray<FRawSample> Current;
    TArray<FRawSample> Previous;
    TArray<FRawSample> Spare;

    // What sampling cost (the sampler thread writes, the game thread reads at the end).
    std::atomic<uint64> Wakes{};
    std::atomic<uint64> Captures{};
    std::atomic<uint64> Failed{};
    std::atomic<uint64> CaptureCycles{};
    std::atomic<uint64> MaxCaptureCycles{};

    std::atomic<bool> bStop{false};

    void BeginFrame()
    {
        FScopeLock Guard(&Lock);
        Swap(Previous, Current);
        Current.Reset();
        PreviousId = FrameId;
        ++FrameId;
        FrameStart = FPlatformTime::Cycles64();
    }

    void TakePrevious(TArray<FRawSample>& Out)
    {
        FScopeLock Guard(&Lock);
        Swap(Out, Previous);
        Previous.Reset();
        PreviousId = ~0ull;
    }

    virtual uint32 Run() override
    {
        FRawSample Local[kMaxThreads];
        while (!bStop.load(std::memory_order_relaxed))
        {
            FPlatformProcess::SleepNoStats(EveryMs / 1000.f);
            Wakes.fetch_add(1, std::memory_order_relaxed);
            uint64 Id, Start;
            {
                FScopeLock Guard(&Lock);
                Id = FrameId;
                Start = FrameStart;
            }
            if (Start == 0)
            {
                continue;
            }
            const float AgeMs = static_cast<float>(FPlatformTime::ToMilliseconds64(FPlatformTime::Cycles64() - Start));
            if (AgeMs < FromMs)
            {
                continue;
            }
            int32 Count = 0;
            for (int32 T = 0; T < Threads.Num(); ++T)
            {
                FRawSample& Sample = Local[Count];
                Sample.Thread = static_cast<uint8>(T);
                Sample.AtMs = AgeMs;
                Sample.Scope = T == 0 ? SaHitchStacks::GActiveScope.load(std::memory_order_relaxed) : 0xFF;
                const uint64 Before = FPlatformTime::Cycles64();
                // Suspends the thread, unwinds it (RtlVirtualUnwind, no allocation) and resumes it.
                const uint32 Depth = FPlatformStackWalk::CaptureThreadStackBackTrace(Threads[T].Id, Sample.Pc, kMaxDepth);
                const uint64 Took = FPlatformTime::Cycles64() - Before;
                CaptureCycles.fetch_add(Took, std::memory_order_relaxed);
                uint64 Max = MaxCaptureCycles.load(std::memory_order_relaxed);
                while (Took > Max && !MaxCaptureCycles.compare_exchange_weak(Max, Took, std::memory_order_relaxed))
                {
                }
                Captures.fetch_add(1, std::memory_order_relaxed);
                if (Depth == 0)
                {
                    Failed.fetch_add(1, std::memory_order_relaxed);
                    continue;
                }
                Sample.Depth = static_cast<uint8>(FMath::Min<uint32>(Depth, kMaxDepth));
                Sample.PsoPrecompiles = static_cast<int16>(FMath::Min(PipelineStateCache::GetNumActivePipelinePrecompileTasks(), 32767));
                ++Count;
            }
            FScopeLock Guard(&Lock);
            TArray<FRawSample>* Target = FrameId == Id ? &Current : (PreviousId == Id ? &Previous : nullptr);
            if (Target && Target->Num() + Count <= kMaxSamplesPerFrame)
            {
                Target->Append(Local, Count);
            }
        }
        return 0;
    }

    virtual void Stop() override
    {
        bStop.store(true);
    }
};

// A long frame kept for the hitch-mark key (SaHitchMark.cpp): its samples with their program
// counters copied flat, so that old frames leave the ring without a shared stack table.
struct FMarkSample
{
    uint8 Thread{};
    uint8 Scope{0xFF};
    uint8 Depth{};
    int16 PsoPrecompiles{};
    float AtMs{};
    int32 First{};
};

struct FMarkFrame
{
    SaHitchStacks::FHitchInfo Info;
    double EndSeconds{};
    TArray<FMarkSample> Samples;
    TArray<uint64> Pcs;
};

// The mark keeps the long frames of about the last twelve seconds, at most this many, each with
// at most this many samples (about a quarter of a second of four threads at 1 ms).
constexpr double kMarkSeconds = 12.0;
constexpr int32 kMarkMaxFrames = 48;
constexpr int32 kMarkMaxSamples = 1024;

struct FState
{
    TUniquePtr<FSampler> Sampler;
    // Started by -SaHitchLog (its hitches go to the run's json) or for the mark only.
    bool bHitchLog{};
    bool bMark{};
    TArray<FMarkFrame> Mark;
    TUniquePtr<FRunnableThread> Thread;
    FDelegateHandle BeginFrame;
    // Unique stacks (program counters, leaf first) and the hitches that kept samples.
    TArray<TArray<uint64>> Stacks;
    TMultiMap<uint32, int32> StackByHash;
    TArray<FKeptHitch> Hitches;
    TArray<FRawSample> Taken;
};

FState GStacks;

void Stop()
{
    SaHitchStacks::GTrackScope.store(false);
    if (GStacks.BeginFrame.IsValid())
    {
        FCoreDelegates::OnBeginFrame.Remove(GStacks.BeginFrame);
    }
    if (GStacks.Thread)
    {
        GStacks.Thread->Kill(true);
    }
    GStacks = FState();
}

int32 InternStack(const FRawSample& Sample)
{
    const uint32 Hash = FCrc::MemCrc32(Sample.Pc, Sample.Depth * sizeof(uint64));
    TArray<int32, TInlineAllocator<4>> Candidates;
    GStacks.StackByHash.MultiFind(Hash, Candidates);
    for (const int32 Index : Candidates)
    {
        const TArray<uint64>& Stack = GStacks.Stacks[Index];
        if (Stack.Num() == Sample.Depth && FMemory::Memcmp(Stack.GetData(), Sample.Pc, Sample.Depth * sizeof(uint64)) == 0)
        {
            return Index;
        }
    }
    const int32 Index = GStacks.Stacks.Emplace(Sample.Pc, Sample.Depth);
    GStacks.StackByHash.Add(Hash, Index);
    return Index;
}

void PushMark(const TArray<FRawSample>& Taken, const SaHitchStacks::FHitchInfo& Info, double EndSeconds)
{
    int32 Drop = 0;
    while (Drop < GStacks.Mark.Num() &&
        (GStacks.Mark.Num() - Drop >= kMarkMaxFrames || GStacks.Mark[Drop].EndSeconds < EndSeconds - kMarkSeconds))
    {
        ++Drop;
    }
    if (Drop > 0)
    {
        GStacks.Mark.RemoveAt(0, Drop, EAllowShrinking::No);
    }
    FMarkFrame& Frame = GStacks.Mark.AddDefaulted_GetRef();
    Frame.Info = Info;
    Frame.EndSeconds = EndSeconds;
    const int32 Count = FMath::Min(Taken.Num(), kMarkMaxSamples);
    Frame.Samples.Reserve(Count);
    for (int32 I = 0; I < Count; ++I)
    {
        const FRawSample& Raw = Taken[I];
        Frame.Samples.Add({Raw.Thread, Raw.Scope, Raw.Depth, Raw.PsoPrecompiles, Raw.AtMs, Frame.Pcs.Num()});
        Frame.Pcs.Append(Raw.Pc, Raw.Depth);
    }
}

// A program counter's function, module, offset and source line. dbghelp loads the PDB beside the
// executable on the first call; without it the function is empty and module + offset remain.
// dbghelp is single-threaded: the run's json (game thread) and a mark's report (a worker) take
// turns.
struct FResolvedPc
{
    FString Function;
    FString Module;
    uint64 Offset{};
    FString File;
    int32 Line{};
};

FCriticalSection GResolveLock;

FResolvedPc ResolvePc(uint64 Pc)
{
    FScopeLock Guard(&GResolveLock);
    FProgramCounterSymbolInfo Symbol;
    FPlatformStackWalk::ProgramCounterToSymbolInfo(Pc, Symbol);
    FResolvedPc Out;
    Out.Function = ANSI_TO_TCHAR(Symbol.FunctionName);
    Out.Module = FPaths::GetCleanFilename(ANSI_TO_TCHAR(Symbol.ModuleName));
    Out.Offset = Symbol.OffsetInModule;
#if PLATFORM_WINDOWS
    if (Out.Function.IsEmpty() || Out.Offset == 0)
    {
        NameFromModuleExports(Pc, Out.Function, Out.Module, Out.Offset);
    }
#endif
    if (Symbol.Filename[0])
    {
        Out.File = FPaths::GetCleanFilename(ANSI_TO_TCHAR(Symbol.Filename));
        Out.Line = Symbol.LineNumber;
    }
    return Out;
}

SaHitchStacks::FSamplerFigures Figures(const FSampler& Sampler)
{
    SaHitchStacks::FSamplerFigures Out;
    Out.FromMs = Sampler.FromMs;
    Out.EveryMs = Sampler.EveryMs;
    for (const FWatchedThread& Thread : Sampler.Threads)
    {
        Out.Threads.Add(Thread.Label);
    }
    Out.Wakes = static_cast<int64>(Sampler.Wakes.load());
    Out.Captures = static_cast<int64>(Sampler.Captures.load());
    Out.Failed = static_cast<int64>(Sampler.Failed.load());
    Out.MeanUs = Out.Captures ? FPlatformTime::ToMilliseconds64(Sampler.CaptureCycles.load()) * 1000.0 / Out.Captures : 0.0;
    Out.MaxUs = FPlatformTime::ToMilliseconds64(Sampler.MaxCaptureCycles.load()) * 1000.0;
    return Out;
}

struct FJsonOut
{
    int32 Named{};
    int32 FrameCount{};
    int64 Kept{};
    double ResolveSeconds{};
};

// Saved/Perf/<name>-hitchstacks.json and a mark's json share this layout (tools/hitch_report.py).
// Resolved (optional) receives each program counter's names.
FJsonOut WriteStacksJson(const FString& Path, const SaHitchStacks::FSamplerFigures& Sampler, const TArray<TArray<uint64>>& Stacks,
    const TArray<FKeptHitch>& Hitches, const TCHAR* (*ScopeName)(uint8), TMap<uint64, FResolvedPc>* Resolved)
{
    FJsonOut Out;
    const double ResolveStart = FPlatformTime::Seconds();
    TMap<uint64, int32> FrameOf;
    TArray<uint64> Pcs;
    for (const TArray<uint64>& Stack : Stacks)
    {
        for (const uint64 Pc : Stack)
        {
            if (!FrameOf.Contains(Pc))
            {
                FrameOf.Add(Pc, Pcs.Add(Pc));
            }
        }
    }
    FString Text;
    Text.Reserve(1 << 20);
    const auto Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text);
    Writer->WriteObjectStart();
    Writer->WriteValue(TEXT("version"), 1);
    Writer->WriteValue(TEXT("from_ms"), Sampler.FromMs);
    Writer->WriteValue(TEXT("every_ms"), Sampler.EveryMs);
    Writer->WriteArrayStart(TEXT("threads"));
    for (const FString& Thread : Sampler.Threads)
    {
        Writer->WriteValue(Thread);
    }
    Writer->WriteArrayEnd();
    Writer->WriteObjectStart(TEXT("sampler"));
    Writer->WriteValue(TEXT("wakes"), Sampler.Wakes);
    Writer->WriteValue(TEXT("captures"), Sampler.Captures);
    Writer->WriteValue(TEXT("failed"), Sampler.Failed);
    Writer->WriteValue(TEXT("capture_mean_us"), Sampler.MeanUs);
    Writer->WriteValue(TEXT("capture_max_us"), Sampler.MaxUs);
    Writer->WriteObjectEnd();
    Writer->WriteArrayStart(TEXT("frames"));
    for (const uint64 Pc : Pcs)
    {
        const FResolvedPc Symbol = ResolvePc(Pc);
        Out.Named += !Symbol.Function.IsEmpty();
        Writer->WriteObjectStart();
        Writer->WriteValue(TEXT("fn"), Symbol.Function);
        Writer->WriteValue(TEXT("module"), Symbol.Module);
        Writer->WriteValue(TEXT("offset"), FString::Printf(TEXT("0x%llx"), Symbol.Offset));
        if (!Symbol.File.IsEmpty())
        {
            Writer->WriteValue(TEXT("file"), Symbol.File);
            Writer->WriteValue(TEXT("line"), Symbol.Line);
        }
        Writer->WriteObjectEnd();
        if (Resolved)
        {
            Resolved->Add(Pc, Symbol);
        }
    }
    Writer->WriteArrayEnd();
    Out.FrameCount = Pcs.Num();
    Out.ResolveSeconds = FPlatformTime::Seconds() - ResolveStart;
    Writer->WriteArrayStart(TEXT("stacks"));
    for (const TArray<uint64>& Stack : Stacks)
    {
        Writer->WriteArrayStart();
        for (const uint64 Pc : Stack)
        {
            Writer->WriteValue(FrameOf[Pc]);
        }
        Writer->WriteArrayEnd();
    }
    Writer->WriteArrayEnd();
    Writer->WriteArrayStart(TEXT("hitches"));
    for (const FKeptHitch& Hitch : Hitches)
    {
        const SaHitchStacks::FHitchInfo& I = Hitch.Info;
        Writer->WriteObjectStart();
        Writer->WriteValue(TEXT("time_s"), I.TimeSeconds);
        Writer->WriteValue(TEXT("frame_ms"), I.FrameMs);
        Writer->WriteValue(TEXT("game_thread_ms"), I.GameMs);
        Writer->WriteValue(TEXT("render_thread_ms"), I.RenderMs);
        Writer->WriteValue(TEXT("gpu_ms"), I.GpuMs);
        Writer->WriteValue(TEXT("steps"), I.Steps);
        Writer->WriteValue(TEXT("components_created"), I.Components);
        Writer->WriteValue(TEXT("gc"), I.Collections);
        Writer->WriteValue(TEXT("gc_ms"), I.CollectMs);
        Writer->WriteValue(TEXT("async_packages"), I.AsyncPackages);
        Writer->WriteValue(TEXT("textures_wanting"), I.TexturesWanting);
        Writer->WriteValue(TEXT("pso_precompiles"), I.PsoPrecompiles);
        Writer->WriteValue(TEXT("systems"), I.Systems);
        // [thread, at_ms, stack, scope, pso_precompiles] per sample.
        Writer->WriteArrayStart(TEXT("samples"));
        for (const FKeptSample& S : Hitch.Samples)
        {
            Writer->WriteArrayStart();
            Writer->WriteValue(Sampler.Threads.IsValidIndex(S.Thread) ? Sampler.Threads[S.Thread] : FString(TEXT("?")));
            Writer->WriteValue(FMath::RoundToFloat(S.AtMs * 100.f) / 100.f);
            Writer->WriteValue(S.Stack);
            Writer->WriteValue(S.Scope == 0xFF || !ScopeName ? FString() : FString(ScopeName(S.Scope)));
            Writer->WriteValue(static_cast<int32>(S.PsoPrecompiles));
            Writer->WriteArrayEnd();
        }
        Writer->WriteArrayEnd();
        Writer->WriteObjectEnd();
        Out.Kept += Hitch.Samples.Num();
    }
    Writer->WriteArrayEnd();
    Writer->WriteObjectEnd();
    Writer->Close();
    FFileHelper::SaveStringToFile(Text, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
    return Out;
}

// Starts the sampling thread from FromMs (Start and StartMark).
void StartSampler(const TCHAR* CommandLine, float FromMs)
{
    auto Sampler = MakeUnique<FSampler>();
    Sampler->FromMs = FromMs;
    FParse::Value(CommandLine, TEXT("SaHitchStacksFrom="), Sampler->FromMs);
    FParse::Value(CommandLine, TEXT("SaHitchStacksEvery="), Sampler->EveryMs);
    Sampler->EveryMs = FMath::Clamp(Sampler->EveryMs, 0.5f, 50.f);
    Sampler->Threads.Add({GGameThreadId, TEXT("game")});
    if (GIsThreadedRendering && GRenderThreadId != 0 && GRenderThreadId != GGameThreadId)
    {
        Sampler->Threads.Add({GRenderThreadId, TEXT("render")});
    }
    // The RHI threads have no public id: found by the names the engine gives them
    // (RenderingThread.cpp FRHIThread, D3D12Submission.cpp).
    TArray<FWatchedThread, TFixedAllocator<2>> Rhi;
    FThreadManager::Get().ForEachThread([&Rhi](uint32 Id, FRunnableThread* Thread)
    {
        const FString& ThreadName = Thread->GetThreadName();
        if (Rhi.Num() < 2 && (ThreadName == TEXT("RHIThread") || ThreadName == TEXT("RHISubmissionThread")))
        {
            Rhi.Add({Id, ThreadName == TEXT("RHIThread") ? TEXT("rhi") : TEXT("rhisubmit")});
        }
    });
    Rhi.Sort([](const FWatchedThread& A, const FWatchedThread& B) { return A.Label < B.Label; });
    for (const FWatchedThread& Thread : Rhi)
    {
        Sampler->Threads.Add(Thread);
    }
    FString Labels;
    for (const FWatchedThread& Thread : Sampler->Threads)
    {
        Labels += FString::Printf(TEXT("%s%s"), Labels.IsEmpty() ? TEXT("") : TEXT(", "), *Thread.Label);
    }
    Sampler->Current.Reserve(512);
    Sampler->Previous.Reserve(512);
    GStacks.Sampler = MoveTemp(Sampler);
    GStacks.BeginFrame = FCoreDelegates::OnBeginFrame.AddLambda([] { GStacks.Sampler->BeginFrame(); });
    SaHitchStacks::GActiveScope.store(0xFF);
    SaHitchStacks::GTrackScope.store(true);
    GStacks.Thread.Reset(FRunnableThread::Create(GStacks.Sampler.Get(), TEXT("SaHitchSampler"), 64 * 1024, TPri_Highest));
    UE_LOG(LogSaHitchStacks, Display, TEXT("Hitch stacks: threads %s sampled every %.1f ms once a frame runs past %.1f ms."), *Labels,
        GStacks.Sampler->EveryMs, GStacks.Sampler->FromMs);
}

}

namespace SaHitchStacks
{

void Start(const TCHAR* CommandLine, float ThresholdMs)
{
    Stop();
    if (FParse::Param(CommandLine, TEXT("SaHitchLogNoStacks")))
    {
        return;
    }
    StartSampler(CommandLine, FMath::Max(ThresholdMs * 0.5f, 1.f));
    GStacks.bHitchLog = true;
}

void StartMark(const TCHAR* CommandLine, float FromMs)
{
    if (!GStacks.Sampler)
    {
        StartSampler(CommandLine, FMath::Max(FromMs, 1.f));
    }
    GStacks.bMark = true;
}

bool Running()
{
    return GStacks.Sampler.IsValid();
}

bool HitchLogSampling()
{
    return GStacks.Sampler.IsValid() && GStacks.bHitchLog;
}

int32 KeepLastFrame(const FHitchInfo& Info)
{
    if (!GStacks.Sampler)
    {
        return 0;
    }
    GStacks.Taken.Reset();
    GStacks.Sampler->TakePrevious(GStacks.Taken);
    FKeptHitch& Hitch = GStacks.Hitches.AddDefaulted_GetRef();
    Hitch.Info = Info;
    Hitch.Samples.Reserve(GStacks.Taken.Num());
    for (const FRawSample& Sample : GStacks.Taken)
    {
        Hitch.Samples.Add({Sample.Thread, Sample.Scope, Sample.PsoPrecompiles, Sample.AtMs, InternStack(Sample)});
    }
    if (GStacks.bMark)
    {
        PushMark(GStacks.Taken, Info, FPlatformTime::Seconds());
    }
    return Hitch.Samples.Num();
}

int32 KeepLastFrameForMark(const FHitchInfo& Info, double EndSeconds)
{
    if (!GStacks.Sampler || !GStacks.bMark || GStacks.bHitchLog)
    {
        return 0;
    }
    GStacks.Taken.Reset();
    GStacks.Sampler->TakePrevious(GStacks.Taken);
    PushMark(GStacks.Taken, Info, EndSeconds);
    return FMath::Min(GStacks.Taken.Num(), kMarkMaxSamples);
}

TSharedPtr<FMarkStacks> CopyMark(double SinceSeconds)
{
    if (!GStacks.Sampler || !GStacks.bMark)
    {
        return nullptr;
    }
    TSharedPtr<FMarkStacks> Copy = MakeShared<FMarkStacks>();
    Copy->Sampler = Figures(*GStacks.Sampler);
    for (const FMarkFrame& Frame : GStacks.Mark)
    {
        if (Frame.EndSeconds < SinceSeconds)
        {
            continue;
        }
        FMarkStacks::FFrame& Out = Copy->Frames.AddDefaulted_GetRef();
        Out.Info = Frame.Info;
        Out.EndSeconds = Frame.EndSeconds;
        for (const FMarkSample& Sample : Frame.Samples)
        {
            FMarkStacks::FSample& S = Out.Samples.AddDefaulted_GetRef();
            S.Thread = Sample.Thread;
            S.Scope = Sample.Scope;
            S.PsoPrecompiles = Sample.PsoPrecompiles;
            S.AtMs = Sample.AtMs;
            S.Pcs.Append(Frame.Pcs.GetData() + Sample.First, Sample.Depth);
        }
    }
    return Copy;
}

FString WriteMark(const FMarkStacks& Mark, const FString& JsonPath, const TCHAR* (*ScopeName)(uint8), TArray<FString>& Lines)
{
    // The same layout as a run's json: unique stacks, hitches with indexed samples.
    TArray<TArray<uint64>> Stacks;
    TMap<uint32, TArray<int32>> ByHash;
    TArray<FKeptHitch> Hitches;
    for (const FMarkStacks::FFrame& Frame : Mark.Frames)
    {
        FKeptHitch& Hitch = Hitches.AddDefaulted_GetRef();
        Hitch.Info = Frame.Info;
        for (const FMarkStacks::FSample& Sample : Frame.Samples)
        {
            const uint32 Hash = FCrc::MemCrc32(Sample.Pcs.GetData(), Sample.Pcs.Num() * sizeof(uint64));
            int32 Index = INDEX_NONE;
            if (const TArray<int32>* Candidates = ByHash.Find(Hash))
            {
                for (const int32 Candidate : *Candidates)
                {
                    if (Stacks[Candidate] == Sample.Pcs)
                    {
                        Index = Candidate;
                        break;
                    }
                }
            }
            if (Index == INDEX_NONE)
            {
                Index = Stacks.Add(Sample.Pcs);
                ByHash.FindOrAdd(Hash).Add(Index);
            }
            Hitch.Samples.Add({Sample.Thread, Sample.Scope, Sample.PsoPrecompiles, Sample.AtMs, Index});
        }
    }
    TMap<uint64, FResolvedPc> Resolved;
    const FJsonOut Out = WriteStacksJson(JsonPath, Mark.Sampler, Stacks, Hitches, ScopeName, &Resolved);

    // For the text report: per long frame and thread, the stacks met most often, each as its
    // innermost frames outside the OS and the allocator, with the port's function it came from.
    const auto Skip = [](const FResolvedPc& Pc)
    {
        const FString& M = Pc.Module;
        return Pc.Function.IsEmpty() || M.Equals(TEXT("ntdll.dll"), ESearchCase::IgnoreCase) ||
            M.Equals(TEXT("KERNELBASE.dll"), ESearchCase::IgnoreCase) || M.Equals(TEXT("kernel32.dll"), ESearchCase::IgnoreCase) ||
            Pc.Function.Contains(TEXT("FMemory::")) || Pc.Function.Contains(TEXT("FMallocBinned")) ||
            Pc.Function.Contains(TEXT("Malloc"));
    };
    const auto IsPort = [](const FString& Function)
    {
        return Function.StartsWith(TEXT("ASaBootstrapGameMode::")) || Function.StartsWith(TEXT("FSa")) ||
            Function.StartsWith(TEXT("sa::")) || Function.StartsWith(TEXT("Sa")) || Function.StartsWith(TEXT("USa")) ||
            Function.StartsWith(TEXT("ASa"));
    };
    const auto Describe = [&](const TArray<uint64>& Stack)
    {
        TArray<FString> Names;
        FString Port;
        for (const uint64 Pc : Stack)
        {
            const FResolvedPc* Symbol = Resolved.Find(Pc);
            if (!Symbol)
            {
                continue;
            }
            if (Port.IsEmpty() && IsPort(Symbol->Function))
            {
                Port = Symbol->Function;
            }
            if (Names.Num() < 6 && !Skip(*Symbol))
            {
                Names.Add(Symbol->Function);
            }
        }
        if (Names.IsEmpty() && !Stack.IsEmpty())
        {
            if (const FResolvedPc* Leaf = Resolved.Find(Stack[0]))
            {
                Names.Add(Leaf->Function.IsEmpty() ? FString::Printf(TEXT("%s+0x%llx"), *Leaf->Module, Leaf->Offset) : Leaf->Function);
            }
        }
        FString Text = FString::Join(Names, TEXT(" < "));
        if (!Port.IsEmpty() && !Names.Contains(Port))
        {
            Text += FString::Printf(TEXT("   [port: %s]"), *Port);
        }
        return Text;
    };
    for (int32 F = 0; F < Hitches.Num(); ++F)
    {
        const FKeptHitch& Hitch = Hitches[F];
        Lines.Add(FString::Printf(TEXT("  %+.2f s  frame %.1f ms (game thread %.1f, render thread %.1f, GPU %.1f), steps %d, components %d, ")
            TEXT("gc %d, async packages %d, PSO precompiles %d; systems: %s; %d samples"),
            Hitch.Info.TimeSeconds, Hitch.Info.FrameMs, Hitch.Info.GameMs, Hitch.Info.RenderMs, Hitch.Info.GpuMs, Hitch.Info.Steps,
            Hitch.Info.Components, Hitch.Info.Collections, Hitch.Info.AsyncPackages, Hitch.Info.PsoPrecompiles, *Hitch.Info.Systems,
            Hitch.Samples.Num()));
        for (int32 T = 0; T < Mark.Sampler.Threads.Num(); ++T)
        {
            TMap<int32, int32> Counts;
            int32 Total = 0;
            for (const FKeptSample& S : Hitch.Samples)
            {
                if (S.Thread == T)
                {
                    ++Counts.FindOrAdd(S.Stack);
                    ++Total;
                }
            }
            if (Total == 0)
            {
                continue;
            }
            Counts.ValueSort([](int32 A, int32 B) { return A > B; });
            int32 Shown = 0;
            for (const TPair<int32, int32>& Count : Counts)
            {
                if (Shown++ == 3)
                {
                    break;
                }
                Lines.Add(FString::Printf(TEXT("      %-9s %3d/%d  %s"), *Mark.Sampler.Threads[T], Count.Value, Total, *Describe(Stacks[Count.Key])));
            }
        }
    }
    return FString::Printf(TEXT("%lld samples in %d long frames, %d unique stacks, %d of %d frames named (resolved in %.1f s)"),
        Out.Kept, Hitches.Num(), Stacks.Num(), Out.Named, Out.FrameCount, Out.ResolveSeconds);
}

FString Finish(const FString& Name, const TCHAR* (*ScopeName)(uint8))
{
    if (!GStacks.Sampler || !GStacks.bHitchLog || Name.IsEmpty() || !ScopeName)
    {
        Stop();
        return FString();
    }
    GTrackScope.store(false);
    FCoreDelegates::OnBeginFrame.Remove(GStacks.BeginFrame);
    GStacks.BeginFrame.Reset();
    GStacks.Thread->Kill(true);
    GStacks.Thread.Reset();
    const FSamplerFigures Sampler = Figures(*GStacks.Sampler);
    const FString Path = FPaths::ProjectSavedDir() / TEXT("Perf") / (Name + TEXT("-hitchstacks.json"));
    const FJsonOut Out = WriteStacksJson(Path, Sampler, GStacks.Stacks, GStacks.Hitches, ScopeName, nullptr);
    const FString Summary = FString::Printf(
        TEXT("stacks: %lld samples in %d hitches, %d unique stacks, %d of %d frames named (resolved in %.1f s); ")
        TEXT("sampler woke %lld times, %lld captures (%lld failed), %.1f us mean / %.1f us max per capture; %s"),
        Out.Kept, GStacks.Hitches.Num(), GStacks.Stacks.Num(), Out.Named, Out.FrameCount, Out.ResolveSeconds, Sampler.Wakes,
        Sampler.Captures, Sampler.Failed, Sampler.MeanUs, Sampler.MaxUs, *Path);
    UE_LOG(LogSaHitchStacks, Display, TEXT("Hitch %s."), *Summary);
    Stop();
    return Summary;
}

}
