#include "SaFrameRecorder.h"

#include "Dom/JsonObject.h"
#include "DynamicRHI.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "HAL/IConsoleManager.h"
#include "RHIStats.h"
#include "RHIStrings.h"
#include "RenderTimer.h"
#include "RenderUtils.h"
#include "RenderingThread.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace {

// Nearest-rank percentile of an ascending array.
float Percentile(const TArray<float>& Sorted, double Fraction)
{
    if (Sorted.IsEmpty())
    {
        return 0.f;
    }
    const int32 Rank = FMath::Clamp(static_cast<int32>(FMath::CeilToDouble(Fraction * Sorted.Num())), 1, Sorted.Num());
    return Sorted[Rank - 1];
}

TSharedRef<FJsonObject> Distribution(TArray<float> Values)
{
    Values.Sort();
    double Sum = 0;
    for (const float Value : Values)
    {
        Sum += Value;
    }
    const auto Result = MakeShared<FJsonObject>();
    Result->SetNumberField(TEXT("mean"), Values.IsEmpty() ? 0.0 : Sum / Values.Num());
    Result->SetNumberField(TEXT("p50"), Percentile(Values, 0.50));
    Result->SetNumberField(TEXT("p95"), Percentile(Values, 0.95));
    Result->SetNumberField(TEXT("p99"), Percentile(Values, 0.99));
    Result->SetNumberField(TEXT("p999"), Percentile(Values, 0.999));
    Result->SetNumberField(TEXT("max"), Values.IsEmpty() ? 0.f : Values.Last());
    return Result;
}

}

FSaFrameRecorder::~FSaFrameRecorder()
{
    StopRenderThreadSamples();
}

void FSaFrameRecorder::Start(double WarmupSeconds)
{
    StopRenderThreadSamples();
    bRecording = true;
    Warmup = WarmupSeconds;
    Samples.Reset();
    Samples.Reserve(1 << 16);
    PeakUsedPhysical = 0;
    PeakVideoMemory = 0;
    {
        FScopeLock Lock(&PresentLock);
        PresentSamples.Reset();
        PresentSamples.Reserve(1 << 16);
        LastEndFrameSeconds = 0;
    }
    LatestElapsedSeconds.store(0.f, std::memory_order_relaxed);
    EndFrameHandle = FCoreDelegates::OnEndFrameRT.AddRaw(this, &FSaFrameRecorder::OnEndFrameRenderThread);
}

void FSaFrameRecorder::OnEndFrameRenderThread()
{
    const double Now = FPlatformTime::Seconds();
    FScopeLock Lock(&PresentLock);
    if (LastEndFrameSeconds > 0)
    {
        PresentSamples.Add({static_cast<float>((Now - LastEndFrameSeconds) * 1000.0), LatestElapsedSeconds.load(std::memory_order_relaxed)});
    }
    LastEndFrameSeconds = Now;
}

void FSaFrameRecorder::StopRenderThreadSamples()
{
    if (EndFrameHandle.IsValid())
    {
        FCoreDelegates::OnEndFrameRT.Remove(EndFrameHandle);
        EndFrameHandle.Reset();
        // A render-thread frame may be inside the callback now.
        FlushRenderingCommands();
    }
}

void FSaFrameRecorder::Record(double FrameSeconds, double ElapsedSeconds)
{
    if (!bRecording)
    {
        return;
    }
    LatestElapsedSeconds.store(static_cast<float>(ElapsedSeconds), std::memory_order_relaxed);
    // The adapter's local memory in use (DXGI QueryVideoMemoryInfo, refreshed by the RHI once a
    // frame; D3D11 and D3D12 both fill it): textures, buffers and the renderer's targets. The RHI
    // refreshes it only with STATS or CSV_PROFILER_STATS (UpdateMemoryStats): 0 in Shipping.
    FRHIMemoryStats MemoryStats;
    RHIGetMemoryStats(MemoryStats);
    const uint64 VideoMemory = MemoryStats.UsedLocal;
    // The thread and GPU times are the latest completed values, a frame or two behind.
    Samples.Add({static_cast<float>(FrameSeconds * 1000.0),
        static_cast<float>(FPlatformTime::ToMilliseconds(GGameThreadTime)),
        static_cast<float>(FPlatformTime::ToMilliseconds(GRenderThreadTime)),
        static_cast<float>(FPlatformTime::ToMilliseconds(GRHIThreadTime)),
        static_cast<float>(FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles(0))),
        static_cast<float>(GNumDrawCallsRHI[0]), static_cast<float>(GNumPrimitivesDrawnRHI[0]),
        static_cast<float>(ElapsedSeconds), static_cast<float>(static_cast<double>(VideoMemory) / (1024.0 * 1024.0))});
    PeakUsedPhysical = FMath::Max<uint64>(PeakUsedPhysical, FPlatformMemory::GetStats().UsedPhysical);
    PeakVideoMemory = FMath::Max<uint64>(PeakVideoMemory, VideoMemory);
}

FString FSaFrameRecorder::Finish(const FString& Name, const FString& Scenario)
{
    bRecording = false;
    StopRenderThreadSamples();
    const auto Root = MakeShared<FJsonObject>();
    Root->SetStringField(TEXT("scenario"), Scenario);
    Root->SetNumberField(TEXT("warmup_seconds"), Warmup);
    Root->SetNumberField(TEXT("peak_used_physical_mb"), static_cast<double>(PeakUsedPhysical) / (1024.0 * 1024.0));
    Root->SetNumberField(TEXT("peak_video_memory_mb"), static_cast<double>(PeakVideoMemory) / (1024.0 * 1024.0));
    // What the run actually rendered with (tools/perf_renderer.ps1 checks it against the configuration
    // it asked for): the renderer is fixed by the cook (docs/adr/0156-deferred-package.ru.md), the
    // anti-aliasing method is the project's or F10's, MSAA counts only in forward.
    {
        const auto ConsoleInt = [](const TCHAR* Name) {
            const IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name);
            return Variable ? Variable->GetInt() : -1;
        };
        const auto ConsoleFloat = [](const TCHAR* Name) {
            const IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name);
            return Variable ? Variable->GetFloat() : -1.f;
        };
        const auto Render = MakeShared<FJsonObject>();
        Render->SetStringField(TEXT("renderer"), IsForwardShadingEnabled(GMaxRHIShaderPlatform) ? TEXT("forward") : TEXT("deferred"));
        Render->SetStringField(TEXT("rhi"), GDynamicRHI ? GDynamicRHI->GetName() : TEXT(""));
        Render->SetStringField(TEXT("feature_level"), LexToString(GMaxRHIFeatureLevel));
        Render->SetNumberField(TEXT("anti_aliasing_method"), ConsoleInt(TEXT("r.AntiAliasingMethod")));
        Render->SetNumberField(TEXT("msaa_count"), ConsoleInt(TEXT("r.MSAACount")));
        Render->SetNumberField(TEXT("screen_percentage"), ConsoleFloat(TEXT("r.ScreenPercentage")));
        Render->SetNumberField(TEXT("dynamic_resolution"), ConsoleInt(TEXT("r.DynamicRes.OperationMode")));
        Root->SetObjectField(TEXT("rendering"), Render);
    }
    FString Summary;
    for (const bool bWarm : {false, true})
    {
        TArray<float> Frame, Game, Render, Rhi, Gpu, Draws, Primitives, Video;
        double Seconds = 0;
        int32 Over8 = 0, Over16 = 0, Over33 = 0;
        for (const FSample& Sample : Samples)
        {
            if (bWarm && Sample.ElapsedSeconds < Warmup)
            {
                continue;
            }
            Frame.Add(Sample.FrameMs);
            Game.Add(Sample.GameMs);
            Render.Add(Sample.RenderMs);
            Rhi.Add(Sample.RhiMs);
            Gpu.Add(Sample.GpuMs);
            Draws.Add(Sample.DrawCalls);
            Primitives.Add(Sample.Primitives);
            Video.Add(Sample.VideoMemoryMb);
            Seconds += Sample.FrameMs / 1000.0;
            Over8 += Sample.FrameMs > 8.f;
            Over16 += Sample.FrameMs > 1000.f / 60.f;
            Over33 += Sample.FrameMs > 1000.f / 30.f;
        }
        const auto Part = MakeShared<FJsonObject>();
        Part->SetNumberField(TEXT("frames"), Frame.Num());
        Part->SetNumberField(TEXT("seconds"), Seconds);
        Part->SetNumberField(TEXT("frames_over_8ms"), Over8);
        Part->SetNumberField(TEXT("frames_over_16_7ms"), Over16);
        Part->SetNumberField(TEXT("frames_over_33_3ms"), Over33);
        const auto FrameStats = Distribution(Frame);
        Part->SetObjectField(TEXT("frame_ms"), FrameStats);
        TArray<float> Present;
        int32 PresentOver8 = 0;
        for (const FPresentSample& Sample : PresentSamples)
        {
            if (!bWarm || Sample.ElapsedSeconds >= Warmup)
            {
                Present.Add(Sample.FrameMs);
                PresentOver8 += Sample.FrameMs > 8.f;
            }
        }
        // The render thread's end-of-frame to end-of-frame interval (the header says why).
        Part->SetNumberField(TEXT("present_frames"), Present.Num());
        Part->SetNumberField(TEXT("present_frames_over_8ms"), PresentOver8);
        Part->SetObjectField(TEXT("present_ms"), Distribution(Present));
        Part->SetObjectField(TEXT("game_thread_ms"), Distribution(Game));
        Part->SetObjectField(TEXT("render_thread_ms"), Distribution(Render));
        Part->SetObjectField(TEXT("rhi_thread_ms"), Distribution(Rhi));
        Part->SetObjectField(TEXT("gpu_ms"), Distribution(Gpu));
        // The RHI counters of the previous completed frame.
        Part->SetObjectField(TEXT("draw_calls"), Distribution(Draws));
        Part->SetObjectField(TEXT("primitives"), Distribution(Primitives));
        Part->SetObjectField(TEXT("video_memory_mb"), Distribution(Video));
        Root->SetObjectField(bWarm ? TEXT("warm") : TEXT("cold"), Part);
        Summary += FString::Printf(TEXT("%s frames=%d p50=%.2f p95=%.2f p99=%.2f p99.9=%.2f max=%.2f >8ms=%d >16.7ms=%d >33.3ms=%d; "),
            bWarm ? TEXT("warm") : TEXT("cold"), Frame.Num(), FrameStats->GetNumberField(TEXT("p50")),
            FrameStats->GetNumberField(TEXT("p95")), FrameStats->GetNumberField(TEXT("p99")),
            FrameStats->GetNumberField(TEXT("p999")), FrameStats->GetNumberField(TEXT("max")), Over8, Over16, Over33);
    }
    FString Text;
    const auto Writer = TJsonWriterFactory<>::Create(&Text);
    FJsonSerializer::Serialize(Root, Writer);
    const FString Path = FPaths::ProjectSavedDir() / TEXT("Perf") / (Name + TEXT(".json"));
    FFileHelper::SaveStringToFile(Text, *Path);
    // -SaPerfFrames: every sample as Saved/Perf/<Name>.csv as well (any percentile or threshold
    // afterwards; tools/perf_routes_report.py), in every build configuration.
    if (FParse::Param(FCommandLine::Get(), TEXT("SaPerfFrames")))
    {
        FString Rows = TEXT("elapsed_s,frame_ms,game_ms,render_ms,rhi_ms,gpu_ms,draw_calls,primitives,video_memory_mb\n");
        Rows.Reserve(Samples.Num() * 48);
        for (const FSample& Sample : Samples)
        {
            Rows += FString::Printf(TEXT("%.4f,%.3f,%.3f,%.3f,%.3f,%.3f,%.0f,%.0f,%.0f\n"), Sample.ElapsedSeconds, Sample.FrameMs,
                Sample.GameMs, Sample.RenderMs, Sample.RhiMs, Sample.GpuMs, Sample.DrawCalls, Sample.Primitives, Sample.VideoMemoryMb);
        }
        FFileHelper::SaveStringToFile(Rows, *FPaths::ChangeExtension(Path, TEXT("csv")));
        FString PresentRows = TEXT("elapsed_s,present_ms\n");
        PresentRows.Reserve(PresentSamples.Num() * 20);
        for (const FPresentSample& Sample : PresentSamples)
        {
            PresentRows += FString::Printf(TEXT("%.4f,%.3f\n"), Sample.ElapsedSeconds, Sample.FrameMs);
        }
        FFileHelper::SaveStringToFile(PresentRows, *(FPaths::GetPath(Path) / (Name + TEXT("-present.csv"))));
    }
    return Summary + FString::Printf(TEXT("peak_ram_mb=%.0f peak_vram_mb=%.0f report=%s"),
        static_cast<double>(PeakUsedPhysical) / (1024.0 * 1024.0), static_cast<double>(PeakVideoMemory) / (1024.0 * 1024.0), *Path);
}
