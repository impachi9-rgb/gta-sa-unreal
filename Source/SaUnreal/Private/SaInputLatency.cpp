// -SaInputLatencyLog: input-to-present time per frame (SaInputLatency.h,
// docs/adr/0168-input-latency.ru.md). Host-only measurement, no gameplay.
//
// Options:
//   -SaInputLatencyLog                the measurement; a summary every -SaInputLatencyEvery= frames
//                                     (2000) and at the end of play; the first
//                                     -SaInputLatencySkip= seconds (20: loading, shader warm-up) are
//                                     left out
//   -SaInputLatencyInject=<frames>    a one-count mouse move every that many frames, given to the
//                                     player controller right after the message pump (default 11
//                                     off screen, where there is no mouse; 0 with a window)
//   -SaRawMouseLoad=<Hz>              that many raw mouse moves a second given to Slate one by one
//                                     after the pump (pairs +1/-1, so the view does not turn), as
//                                     Unreal's game-thread raw input delivers a high-rate mouse;
//                                     the log gives their cost per frame and per move
#include "SaInputLatency.h"

#include "SaScenarioSequence.h"

#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "GenericPlatform/GenericPlatformInputDeviceMapper.h"
#include "HAL/PlatformTime.h"
#include "InputCoreTypes.h"
#include "InputKeyEventArgs.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Parse.h"
#include "Null/NullPlatformApplicationMisc.h"
#include "Performance/LatencyMarkerModule.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaInputLatency, Log, All);

namespace {

double CyclesToMs(uint64 Cycles)
{
    return FPlatformTime::ToMilliseconds64(Cycles);
}

double Percentile(TArray<double> Values, double P)
{
    if (Values.IsEmpty())
    {
        return 0.0;
    }
    Values.Sort();
    const int32 Index = FMath::Clamp(static_cast<int32>(FMath::CeilToDouble(P * Values.Num())) - 1, 0, Values.Num() - 1);
    return Values[Index];
}

FString Summary(const TArray<double>& Values)
{
    if (Values.IsEmpty())
    {
        return TEXT("-");
    }
    return FString::Printf(TEXT("p50 %.2f p99 %.2f max %.2f"), Percentile(Values, 0.5), Percentile(Values, 0.99), Percentile(Values, 1.0));
}

// One frame's timestamps (FPlatformTime::Cycles64), by frame number modulo the ring's size.
struct FFrameRecord
{
    uint64 Frame = MAX_uint64;
    uint64 Sample = 0;      // the input sample marker: just before the message pump
    uint64 PumpEnd = 0;     // FCoreDelegates::OnSamplingInput: the pump is done
    uint64 Arrival = 0;     // the earliest unread move the game mode read this frame
    uint64 ArrivalFrame = 0;
    bool bRead = false;     // the game mode read nonzero counts this frame
    bool bDone = false;     // present (or render submit) seen
    int32 Moves = 0;        // raw mouse moves Slate saw during the pump
};

class FSaLatencyRecorder final : public ILatencyMarkerModule, public IInputProcessor
{
public:
    static constexpr int32 RingSize = 256;

    void Configure()
    {
        const bool bOffScreen = FNullPlatformApplicationMisc::IsUsingNullApplication();
        InjectEvery = bOffScreen ? 11 : 0;
        FParse::Value(SaCommandLine(), TEXT("SaInputLatencyInject="), InjectEvery);
        FParse::Value(SaCommandLine(), TEXT("SaInputLatencyEvery="), ReportEvery);
        FParse::Value(SaCommandLine(), TEXT("SaRawMouseLoad="), LoadHz);
        double SkipSeconds = 20.0;
        FParse::Value(SaCommandLine(), TEXT("SaInputLatencySkip="), SkipSeconds);
        RecordFrom = FPlatformTime::Cycles64() + static_cast<uint64>(SkipSeconds / FPlatformTime::GetSecondsPerCycle64());
        UE_LOG(LogSaInputLatency, Display,
            TEXT("Input latency: measuring (%s; injected move every %d frames; raw mouse load %.0f Hz; summary every %d frames)."),
            bOffScreen ? TEXT("off screen") : TEXT("window"), InjectEvery, LoadHz, ReportEvery);
    }

    // ILatencyMarkerModule: only the markers are used; the getters answer for this recorder.
    virtual void Initialize() override {}
    virtual void SetEnabled(bool) override {}
    virtual bool GetEnabled() override { return true; }
    virtual bool GetAvailable() override { return true; }
    virtual void SetFlashIndicatorEnabled(bool) override {}
    virtual bool GetFlashIndicatorEnabled() override { return false; }
    virtual void SetInputSampleLatencyMarker(uint64 FrameNumber) override
    {
        FScopeLock Lock(&Mutex);
        FFrameRecord& Record = Slot(FrameNumber);
        Record = FFrameRecord{};
        Record.Frame = FrameNumber;
        Record.Sample = FPlatformTime::Cycles64();
        CurrentFrame = FrameNumber;
    }
    virtual void SetSimulationLatencyMarkerStart(uint64) override {}
    virtual void SetSimulationLatencyMarkerEnd(uint64) override {}
    virtual void SetPresentLatencyMarkerStart(uint64) override {}
    virtual void SetPresentLatencyMarkerEnd(uint64 FrameNumber) override
    {
        bSeenPresent = true;
        Finish(FrameNumber, FPlatformTime::Cycles64());
    }
    virtual void SetRenderSubmitLatencyMarkerStart(uint64) override {}
    virtual void SetRenderSubmitLatencyMarkerEnd(uint64 FrameNumber) override
    {
        // Without a present (a viewport that never presents), the end of the frame's submission.
        if (!bSeenPresent)
        {
            Finish(FrameNumber, FPlatformTime::Cycles64());
        }
    }
    virtual void SetFlashIndicatorLatencyMarker(uint64) override {}
    virtual void SetCustomLatencyMarker(uint32, uint64) override {}
    virtual float GetTotalLatencyInMs() override { return LastLatencyMs; }
    virtual float GetGameLatencyInMs() override { return 0.f; }
    virtual float GetRenderLatencyInMs() override { return 0.f; }
    virtual float GetSimulationLatencyInMs() override { return 0.f; }
    virtual float GetRenderSubmitLatencyInMs() override { return 0.f; }
    virtual float GetPresentLatencyInMs() override { return 0.f; }
    virtual float GetDriverLatencyInMs() override { return 0.f; }
    virtual float GetOSRenderQueueLatencyInMs() override { return 0.f; }
    virtual float GetGPURenderLatencyInMs() override { return 0.f; }
    virtual float GetRenderSubmitOffsetFromFrameStartInMs() override { return 0.f; }
    virtual float GetPresentOffsetFromFrameStartInMs() override { return 0.f; }
    virtual float GetDriverOffsetFromFrameStartInMs() override { return 0.f; }
    virtual float GetOSRenderQueueOffsetFromFrameStartInMs() override { return 0.f; }
    virtual float GetGPURenderOffsetFromFrameStartInMs() override { return 0.f; }

    // IInputProcessor: every mouse move Slate routes, timestamped as the pump delivers it.
    virtual void Tick(const float, FSlateApplication&, TSharedRef<ICursor>) override {}
    virtual bool HandleMouseMoveEvent(FSlateApplication&, const FPointerEvent& Event) override
    {
        if (bInLoad || FVector2D(Event.GetCursorDelta()).IsNearlyZero())
        {
            return false;
        }
        FScopeLock Lock(&Mutex);
        ++Slot(CurrentFrame).Moves;
        if (PendingArrival == 0)
        {
            PendingArrival = FPlatformTime::Cycles64();
            PendingFrame = CurrentFrame;
        }
        return false;
    }
    virtual const TCHAR* GetDebugName() const override { return TEXT("SaInputLatency"); }

    // After the pump: the pump's length, the synthetic load and the injected move.
    void OnSamplingInput()
    {
        const uint64 Now = FPlatformTime::Cycles64();
        {
            FScopeLock Lock(&Mutex);
            FFrameRecord& Record = Slot(CurrentFrame);
            if (Record.Frame == CurrentFrame && Record.Sample != 0 && Now >= RecordFrom)
            {
                Record.PumpEnd = Now;
                PumpMs.Add(CyclesToMs(Now - Record.Sample));
                MovesPerFrame.Add(Record.Moves);
            }
        }
        if (LoadHz > 0.f && FSlateApplication::IsInitialized())
        {
            LoadOwed += LoadHz * FApp::GetDeltaTime();
            int32 Count = static_cast<int32>(LoadOwed) & ~1; // whole pairs: the view does not turn
            LoadOwed -= Count;
            const uint64 Start = FPlatformTime::Cycles64();
            bInLoad = true;
            for (int32 I = 0; I < Count; ++I)
            {
                FSlateApplication::Get().OnRawMouseMove((I & 1) ? -1 : 1, 0);
            }
            bInLoad = false;
            const double Ms = CyclesToMs(FPlatformTime::Cycles64() - Start);
            if (Now < RecordFrom)
            {
                Count = 0;
            }
            else
            {
                LoadMs.Add(Ms);
            }
            if (Count > 0)
            {
                LoadUsPerMove.Add(Ms * 1000.0 / Count);
            }
        }
        if (InjectEvery > 0 && Now >= RecordFrom && CurrentFrame % static_cast<uint64>(InjectEvery) == 0)
        {
            Inject(Now);
        }
    }

    void InputRead(float MouseX, float MouseY)
    {
        if (MouseX == 0.f && MouseY == 0.f)
        {
            return;
        }
        FScopeLock Lock(&Mutex);
        ++ReadsNonzero;
        if (PendingArrival == 0)
        {
            return; // counts left in PlayerInput from before (an axis without samples keeps none)
        }
        FFrameRecord& Record = Slot(GFrameCounter);
        if (Record.Frame != GFrameCounter)
        {
            return;
        }
        Record.bRead = true;
        Record.Arrival = PendingArrival;
        Record.ArrivalFrame = PendingFrame;
        PendingArrival = 0;
    }

    void Report(const TCHAR* Why)
    {
        FScopeLock Lock(&Mutex);
        if (FramesMs.IsEmpty())
        {
            return;
        }
        FString Late;
        for (int32 I = 0; I < UE_ARRAY_COUNT(ReadLate); ++I)
        {
            Late += FString::Printf(TEXT("%s%d"), I ? TEXT("/") : TEXT(""), ReadLate[I]);
        }
        FString Vendor;
        for (ILatencyMarkerModule* Module : IModularFeatures::Get().GetModularFeatureImplementations<ILatencyMarkerModule>(GetModularFeatureName()))
        {
            if (Module != this && Module->GetAvailable() && Module->GetEnabled())
            {
                Vendor += FString::Printf(TEXT(" vendor total %.2f ms (game %.2f, render %.2f);"),
                    Module->GetTotalLatencyInMs(), Module->GetGameLatencyInMs(), Module->GetRenderLatencyInMs());
            }
        }
        UE_LOG(LogSaInputLatency, Display,
            TEXT("Input latency (%s, %d frames, %s): input->%s %s ms over %d moves; read in frame +0/+1/+2/later %s; "
                 "sample->%s %s ms; frame %s ms; pump %s ms; raw moves a frame %s;%s%s"),
            Why, FramesMs.Num(), bSeenPresent ? TEXT("present") : TEXT("no present, render submit end"),
            bSeenPresent ? TEXT("present") : TEXT("submit"), *Summary(InputMs), InputMs.Num(), *Late,
            bSeenPresent ? TEXT("present") : TEXT("submit"), *Summary(SampleMs), *Summary(FramesMs), *Summary(PumpMs),
            *Summary(MovesPerFrame),
            LoadHz > 0.f ? *FString::Printf(TEXT(" raw load %.0f Hz: %s ms a frame, %s us a move;"), LoadHz, *Summary(LoadMs), *Summary(LoadUsPerMove)) : TEXT(""),
            *Vendor);
        UE_LOG(LogSaInputLatency, Display, TEXT("Input latency: %d moves injected (%d without a player controller, %d never read), %d frames read nonzero counts."),
            Injected, InjectNoController, Lost, ReadsNonzero);
        InputMs.Reset();
        SampleMs.Reset();
        FramesMs.Reset();
        PumpMs.Reset();
        MovesPerFrame.Reset();
        LoadMs.Reset();
        LoadUsPerMove.Reset();
        FMemory::Memzero(ReadLate);
    }

private:
    FFrameRecord& Slot(uint64 Frame)
    {
        return Ring[Frame % RingSize];
    }

    void Inject(uint64 Now)
    {
        UWorld* World = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
        APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
        if (!Controller || !Controller->PlayerInput)
        {
            ++InjectNoController;
            return;
        }
        {
            FScopeLock Lock(&Mutex);
            if (PendingArrival != 0 && CurrentFrame - PendingFrame < 30)
            {
                return; // the last one is not read yet
            }
            if (PendingArrival != 0)
            {
                ++Lost; // never read (a menu owned the input): not counted
            }
            PendingArrival = Now;
            PendingFrame = CurrentFrame;
        }
        InjectSign = -InjectSign; // alternate, so the view comes back
        const FInputKeyEventArgs Args(nullptr, IPlatformInputDeviceMapper::Get().GetDefaultInputDevice(), EKeys::MouseX,
            static_cast<float>(InjectSign), FApp::GetDeltaTime(), 1, Now);
        Controller->InputKey(Args);
        ++Injected;
    }

    void Finish(uint64 FrameNumber, uint64 Now)
    {
        bool bReport = false;
        {
            FScopeLock Lock(&Mutex);
            FFrameRecord& Record = Slot(FrameNumber);
            if (Record.Frame != FrameNumber || Record.bDone || Record.Sample == 0)
            {
                return;
            }
            Record.bDone = true;
            if (Now < RecordFrom)
            {
                LastDone = 0;
                return;
            }
            if (LastDone != 0)
            {
                FramesMs.Add(CyclesToMs(Now - LastDone));
            }
            LastDone = Now;
            SampleMs.Add(CyclesToMs(Now - Record.Sample));
            if (Record.bRead && Record.Arrival != 0 && Now > Record.Arrival)
            {
                const double Ms = CyclesToMs(Now - Record.Arrival);
                InputMs.Add(Ms);
                LastLatencyMs = static_cast<float>(Ms);
                const uint64 Late = FrameNumber - Record.ArrivalFrame;
                ++ReadLate[FMath::Min<uint64>(Late, UE_ARRAY_COUNT(ReadLate) - 1)];
            }
            bReport = ReportEvery > 0 && FramesMs.Num() >= ReportEvery;
        }
        if (bReport)
        {
            Report(TEXT("periodic"));
        }
    }

    FCriticalSection Mutex;
    FFrameRecord Ring[RingSize];
    uint64 CurrentFrame = 0;
    uint64 PendingArrival = 0;
    uint64 PendingFrame = 0;
    uint64 LastDone = 0;
    uint64 RecordFrom = 0;
    std::atomic<bool> bSeenPresent{false};
    bool bInLoad = false;
    float LastLatencyMs = 0.f;
    int32 InjectEvery = 0;
    int32 Injected = 0, InjectNoController = 0, ReadsNonzero = 0, Lost = 0;
    int32 InjectSign = 1;
    int32 ReportEvery = 2000;
    float LoadHz = 0.f;
    double LoadOwed = 0.0;
    int32 ReadLate[4] = {};
    TArray<double> InputMs, SampleMs, FramesMs, PumpMs, MovesPerFrame, LoadMs, LoadUsPerMove;
};

TSharedPtr<FSaLatencyRecorder> GRecorder;

}

namespace SaInputLatency
{
void Start()
{
    if (GRecorder || !FParse::Param(SaCommandLine(), TEXT("SaInputLatencyLog")))
    {
        return;
    }
    GRecorder = MakeShared<FSaLatencyRecorder>();
    GRecorder->Configure();
    // Registered for the rest of the process: the engine calls the markers from the RHI thread.
    IModularFeatures::Get().RegisterModularFeature(ILatencyMarkerModule::GetModularFeatureName(), GRecorder.Get());
    FCoreDelegates::OnSamplingInput.AddLambda([] { GRecorder->OnSamplingInput(); });
    if (FSlateApplication::IsInitialized())
    {
        FSlateApplication::Get().RegisterInputPreProcessor(GRecorder, 0);
    }
}

void InputRead(float MouseX, float MouseY)
{
    if (GRecorder)
    {
        GRecorder->InputRead(MouseX, MouseY);
    }
}

void Report(const TCHAR* Why)
{
    if (GRecorder)
    {
        GRecorder->Report(Why);
    }
}
}
