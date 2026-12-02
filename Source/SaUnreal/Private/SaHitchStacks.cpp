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

struct FState
{
    TUniquePtr<FSampler> Sampler;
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
    auto Sampler = MakeUnique<FSampler>();
    Sampler->FromMs = FMath::Max(ThresholdMs * 0.5f, 1.f);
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
    GActiveScope.store(0xFF);
    GTrackScope.store(true);
    GStacks.Thread.Reset(FRunnableThread::Create(GStacks.Sampler.Get(), TEXT("SaHitchSampler"), 64 * 1024, TPri_Highest));
    UE_LOG(LogSaHitchStacks, Display, TEXT("Hitch stacks: threads %s sampled every %.1f ms once a frame runs past %.1f ms."), *Labels,
        GStacks.Sampler->EveryMs, GStacks.Sampler->FromMs);
}

bool Running()
{
    return GStacks.Sampler.IsValid();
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
    return Hitch.Samples.Num();
}

FString Finish(const FString& Name, const TCHAR* (*ScopeName)(uint8))
{
    if (!GStacks.Sampler || Name.IsEmpty() || !ScopeName)
    {
        Stop();
        return FString();
    }
    GTrackScope.store(false);
    FCoreDelegates::OnBeginFrame.Remove(GStacks.BeginFrame);
    GStacks.BeginFrame.Reset();
    GStacks.Thread->Kill(true);
    GStacks.Thread.Reset();
    const FSampler& Sampler = *GStacks.Sampler;
    const uint64 Captures = Sampler.Captures.load();
    const double MeanUs = Captures ? FPlatformTime::ToMilliseconds64(Sampler.CaptureCycles.load()) * 1000.0 / Captures : 0.0;
    const double MaxUs = FPlatformTime::ToMilliseconds64(Sampler.MaxCaptureCycles.load()) * 1000.0;

    // Resolve every program counter once (dbghelp loads the PDB beside the executable on the first
    // call; without it the function is empty and module + offset remain).
    const double ResolveStart = FPlatformTime::Seconds();
    TMap<uint64, int32> FrameOf;
    TArray<uint64> Pcs;
    for (const TArray<uint64>& Stack : GStacks.Stacks)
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
    for (const FWatchedThread& Thread : Sampler.Threads)
    {
        Writer->WriteValue(Thread.Label);
    }
    Writer->WriteArrayEnd();
    Writer->WriteObjectStart(TEXT("sampler"));
    Writer->WriteValue(TEXT("wakes"), static_cast<int64>(Sampler.Wakes.load()));
    Writer->WriteValue(TEXT("captures"), static_cast<int64>(Captures));
    Writer->WriteValue(TEXT("failed"), static_cast<int64>(Sampler.Failed.load()));
    Writer->WriteValue(TEXT("capture_mean_us"), MeanUs);
    Writer->WriteValue(TEXT("capture_max_us"), MaxUs);
    Writer->WriteObjectEnd();
    int32 Named = 0;
    Writer->WriteArrayStart(TEXT("frames"));
    for (const uint64 Pc : Pcs)
    {
        FProgramCounterSymbolInfo Symbol;
        FPlatformStackWalk::ProgramCounterToSymbolInfo(Pc, Symbol);
        FString Function = ANSI_TO_TCHAR(Symbol.FunctionName);
        FString Module = FPaths::GetCleanFilename(ANSI_TO_TCHAR(Symbol.ModuleName));
        uint64 Offset = Symbol.OffsetInModule;
#if PLATFORM_WINDOWS
        if (Function.IsEmpty() || Offset == 0)
        {
            NameFromModuleExports(Pc, Function, Module, Offset);
        }
#endif
        Named += !Function.IsEmpty();
        Writer->WriteObjectStart();
        Writer->WriteValue(TEXT("fn"), Function);
        Writer->WriteValue(TEXT("module"), Module);
        Writer->WriteValue(TEXT("offset"), FString::Printf(TEXT("0x%llx"), Offset));
        if (Symbol.Filename[0])
        {
            Writer->WriteValue(TEXT("file"), FPaths::GetCleanFilename(ANSI_TO_TCHAR(Symbol.Filename)));
            Writer->WriteValue(TEXT("line"), Symbol.LineNumber);
        }
        Writer->WriteObjectEnd();
    }
    Writer->WriteArrayEnd();
    const double ResolveSeconds = FPlatformTime::Seconds() - ResolveStart;
    Writer->WriteArrayStart(TEXT("stacks"));
    for (const TArray<uint64>& Stack : GStacks.Stacks)
    {
        Writer->WriteArrayStart();
        for (const uint64 Pc : Stack)
        {
            Writer->WriteValue(FrameOf[Pc]);
        }
        Writer->WriteArrayEnd();
    }
    Writer->WriteArrayEnd();
    int64 Kept = 0;
    Writer->WriteArrayStart(TEXT("hitches"));
    for (const FKeptHitch& Hitch : GStacks.Hitches)
    {
        const FHitchInfo& I = Hitch.Info;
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
            Writer->WriteValue(Sampler.Threads[S.Thread].Label);
            Writer->WriteValue(FMath::RoundToFloat(S.AtMs * 100.f) / 100.f);
            Writer->WriteValue(S.Stack);
            Writer->WriteValue(S.Scope == 0xFF ? FString() : FString(ScopeName(S.Scope)));
            Writer->WriteValue(static_cast<int32>(S.PsoPrecompiles));
            Writer->WriteArrayEnd();
        }
        Writer->WriteArrayEnd();
        Writer->WriteObjectEnd();
        Kept += Hitch.Samples.Num();
    }
    Writer->WriteArrayEnd();
    Writer->WriteObjectEnd();
    Writer->Close();
    const FString Path = FPaths::ProjectSavedDir() / TEXT("Perf") / (Name + TEXT("-hitchstacks.json"));
    FFileHelper::SaveStringToFile(Text, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
    const FString Summary = FString::Printf(
        TEXT("stacks: %lld samples in %d hitches, %d unique stacks, %d of %d frames named (resolved in %.1f s); ")
        TEXT("sampler woke %lld times, %lld captures (%lld failed), %.1f us mean / %.1f us max per capture; %s"),
        Kept, GStacks.Hitches.Num(), GStacks.Stacks.Num(), Named, Pcs.Num(), ResolveSeconds,
        static_cast<int64>(Sampler.Wakes.load()), static_cast<int64>(Captures), static_cast<int64>(Sampler.Failed.load()), MeanUs,
        MaxUs, *Path);
    UE_LOG(LogSaHitchStacks, Display, TEXT("Hitch %s."), *Summary);
    Stop();
    return Summary;
}

}
