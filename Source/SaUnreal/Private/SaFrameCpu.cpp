#include "SaFrameCpu.h"

#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "HAL/RunnableThread.h"
#include "HAL/ThreadManager.h"
#include "Misc/CoreDelegates.h"
#include "UObject/UObjectGlobals.h"

#include <atomic>

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <Windows.h>
#include <intrin.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

namespace
{
// Garbage collection and loads are counted from their delegates; GC runs on the game thread, sync
// loads and flushes may be reported from the loading thread, hence the atomics.
std::atomic<int32> GSyncLoads{0};
std::atomic<int32> GLoadFlushes{0};
double GGcStart = 0.0;
double GGcMs = 0.0;
bool GDelegates = false;

#if PLATFORM_WINDOWS
struct FThreadClock
{
    uint32 Id{};
    HANDLE Handle{};
    ULONG64 Last{};

    // Cycles the thread ran since the previous call; 0 for the first call or a new thread.
    double Advance(uint32 NewId)
    {
        if (NewId != Id)
        {
            if (Handle)
            {
                ::CloseHandle(Handle);
            }
            Id = NewId;
            Handle = NewId ? ::OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, NewId) : nullptr;
            Last = 0;
            if (Handle)
            {
                ::QueryThreadCycleTime(Handle, &Last);
            }
            return 0.0;
        }
        ULONG64 Now = 0;
        if (!Handle || !::QueryThreadCycleTime(Handle, &Now))
        {
            return 0.0;
        }
        const double Delta = static_cast<double>(Now - Last);
        Last = Now;
        return Delta;
    }
};

struct FState
{
    bool bStarted{};
    int32 Cores{1};
    // The TSC against the platform clock (QueryThreadCycleTime counts TSC cycles).
    uint64 TscStart{};
    double SecondsStart{};
    double MsPerCycle{};
    uint64 LastTsc{};
    double LastSeconds{};
    ULONG64 LastProcessCycles{};
    FThreadClock Game, Render, Rhi;
    double NextRhiLookup{};
    // The machine's load window.
    double WindowStart{};
    uint64 IdleStart{}, KernelStart{}, UserStart{}, ProcessStart{};
    float MachineBusyCores{};
    float OthersBusyCores{};
};
FState GState;

uint64 FileTimeValue(const FILETIME& Time)
{
    return (static_cast<uint64>(Time.dwHighDateTime) << 32) | Time.dwLowDateTime;
}

uint64 ProcessTime100ns()
{
    FILETIME Create, Exit, Kernel, User;
    return ::GetProcessTimes(::GetCurrentProcess(), &Create, &Exit, &Kernel, &User) ? FileTimeValue(Kernel) + FileTimeValue(User) : 0;
}

void OpenWindow(double Now)
{
    FILETIME Idle, Kernel, User;
    if (::GetSystemTimes(&Idle, &Kernel, &User))
    {
        GState.IdleStart = FileTimeValue(Idle);
        GState.KernelStart = FileTimeValue(Kernel);
        GState.UserStart = FileTimeValue(User);
    }
    GState.ProcessStart = ProcessTime100ns();
    GState.WindowStart = Now;
}

void CloseWindowIfDue(double Now)
{
    const double Seconds = Now - GState.WindowStart;
    if (Seconds < 0.25)
    {
        return;
    }
    FILETIME Idle, Kernel, User;
    if (::GetSystemTimes(&Idle, &Kernel, &User))
    {
        // The kernel time of GetSystemTimes includes the idle time.
        const double Busy = static_cast<double>((FileTimeValue(Kernel) - GState.KernelStart) + (FileTimeValue(User) - GState.UserStart)) -
                            static_cast<double>(FileTimeValue(Idle) - GState.IdleStart);
        const double Ours = static_cast<double>(ProcessTime100ns() - GState.ProcessStart);
        GState.MachineBusyCores = static_cast<float>(FMath::Max(0.0, Busy) * 1.0e-7 / Seconds);
        GState.OthersBusyCores = static_cast<float>(FMath::Max(0.0, Busy - Ours) * 1.0e-7 / Seconds);
    }
    OpenWindow(Now);
}

uint32 FindRhiThread()
{
    uint32 Found = 0;
    FThreadManager::Get().ForEachThread([&Found](uint32 ThreadId, FRunnableThread* Thread)
    {
        if (!Found && Thread && Thread->GetThreadName() == TEXT("RHIThread"))
        {
            Found = ThreadId;
        }
    });
    return Found;
}
#endif

void AddDelegates()
{
    if (GDelegates)
    {
        return;
    }
    GDelegates = true;
    FCoreUObjectDelegates::GetPreGarbageCollectDelegate().AddLambda([] { GGcStart = FPlatformTime::Seconds(); });
    FCoreUObjectDelegates::GetPostGarbageCollect().AddLambda([]
    {
        if (GGcStart > 0.0)
        {
            GGcMs += (FPlatformTime::Seconds() - GGcStart) * 1000.0;
            GGcStart = 0.0;
        }
    });
    FCoreDelegates::OnSyncLoadPackage.AddLambda([](const FString&) { GSyncLoads.fetch_add(1, std::memory_order_relaxed); });
    FCoreDelegates::OnAsyncLoadingFlush.AddLambda([] { GLoadFlushes.fetch_add(1, std::memory_order_relaxed); });
}

}

namespace SaFrameCpu
{

void Start()
{
    AddDelegates();
#if PLATFORM_WINDOWS
    if (GState.bStarted)
    {
        return;
    }
    GState.bStarted = true;
    GState.Cores = FMath::Max(1, FPlatformMisc::NumberOfCoresIncludingHyperthreads());
    const double Now = FPlatformTime::Seconds();
    GState.TscStart = __rdtsc();
    GState.SecondsStart = Now;
    GState.LastTsc = GState.TscStart;
    GState.LastSeconds = Now;
    ::QueryProcessCycleTime(::GetCurrentProcess(), &GState.LastProcessCycles);
    OpenWindow(Now);
#endif
}

bool Available()
{
#if PLATFORM_WINDOWS
    return GState.bStarted;
#else
    return false;
#endif
}

int32 Cores()
{
#if PLATFORM_WINDOWS
    return GState.Cores;
#else
    return 0;
#endif
}

FSample Sample()
{
    FSample Out;
    Out.GcMs = static_cast<float>(GGcMs);
    GGcMs = 0.0;
    Out.SyncLoads = static_cast<int16>(FMath::Min(GSyncLoads.exchange(0, std::memory_order_relaxed), 32767));
    Out.LoadFlushes = static_cast<int16>(FMath::Min(GLoadFlushes.exchange(0, std::memory_order_relaxed), 32767));
#if PLATFORM_WINDOWS
    if (!GState.bStarted)
    {
        return Out;
    }
    const double Now = FPlatformTime::Seconds();
    const uint64 Tsc = __rdtsc();
    // Calibrated over the whole run; good to a fraction of a percent after the first second.
    if (Now - GState.SecondsStart > 0.5 && Tsc > GState.TscStart)
    {
        GState.MsPerCycle = (Now - GState.SecondsStart) * 1000.0 / static_cast<double>(Tsc - GState.TscStart);
    }
    Out.WallMs = static_cast<float>((Now - GState.LastSeconds) * 1000.0);
    GState.LastSeconds = Now;
    GState.LastTsc = Tsc;
    ULONG64 ProcessCycles = 0;
    ::QueryProcessCycleTime(::GetCurrentProcess(), &ProcessCycles);
    const double ProcessDelta = static_cast<double>(ProcessCycles - GState.LastProcessCycles);
    GState.LastProcessCycles = ProcessCycles;
    const double GameDelta = GState.Game.Advance(GGameThreadId);
    const double RenderDelta = GState.Render.Advance(GRenderThreadId);
    if (!GState.Rhi.Id && Now >= GState.NextRhiLookup)
    {
        GState.NextRhiLookup = Now + 5.0;
        GState.Rhi.Advance(FindRhiThread());
    }
    const double RhiDelta = GState.Rhi.Id ? GState.Rhi.Advance(GState.Rhi.Id) : -1.0;
    const double K = GState.MsPerCycle;
    Out.ProcessCpuMs = static_cast<float>(ProcessDelta * K);
    Out.GameCpuMs = static_cast<float>(GameDelta * K);
    Out.RenderCpuMs = static_cast<float>(RenderDelta * K);
    Out.RhiCpuMs = RhiDelta < 0.0 ? -1.f : static_cast<float>(RhiDelta * K);
    CloseWindowIfDue(Now);
    Out.MachineBusyCores = GState.MachineBusyCores;
    Out.OthersBusyCores = GState.OthersBusyCores;
#endif
    return Out;
}

}
