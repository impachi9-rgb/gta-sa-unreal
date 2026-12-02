#pragma once

#include "CoreMinimal.h"

#include "Delegates/IDelegateInstance.h"
#include "HAL/CriticalSection.h"

#include <atomic>

// Per-frame timings of the packaged game for repeatable measurements: frame time,
// game/render/RHI thread time and GPU time, plus process memory and the adapter's local (video) memory. Besides the game thread's frame
// interval it records the render thread's: the time between the ends of consecutive render-thread
// frames (FCoreDelegates::OnEndFrameRT), the cadence at which frames reach the RHI. Off screen
// (-RenderOffscreen) there is no swap chain and PresentMon sees no Present; this is the closest
// measurement of presented frames there (docs/notes/frame-benchmarks.ru.md).
class FSaFrameRecorder
{
public:
    ~FSaFrameRecorder();
    void Start(double WarmupSeconds);
    void Record(double FrameSeconds, double ElapsedSeconds);
    bool IsRecording() const { return bRecording; }
    // Writes Saved/Perf/<Name>.json and returns a one-line summary.
    FString Finish(const FString& Name, const FString& Scenario);

private:
    struct FSample
    {
        float FrameMs;
        float GameMs;
        float RenderMs;
        float RhiMs;
        float GpuMs;
        float DrawCalls;
        float Primitives;
        float ElapsedSeconds;
        float VideoMemoryMb;
    };

    struct FPresentSample
    {
        float FrameMs;
        float ElapsedSeconds;
    };
    void OnEndFrameRenderThread();
    void StopRenderThreadSamples();

    bool bRecording{};
    double Warmup{};
    TArray<FSample> Samples;
    uint64 PeakUsedPhysical{};
    uint64 PeakVideoMemory{};
    // Written on the render thread, read on the game thread after the delegate is removed and the
    // render thread flushed.
    FDelegateHandle EndFrameHandle;
    FCriticalSection PresentLock;
    TArray<FPresentSample> PresentSamples;
    double LastEndFrameSeconds{};
    std::atomic<float> LatestElapsedSeconds{0.f};
};
