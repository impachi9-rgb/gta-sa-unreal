// -SaLatencyProbe=<kind>: input latency of the drawn picture, measured off screen. At known
// times the probe gives a key or a mouse move as if the player had (through PollInput, where
// the real input is read) and logs how many drawn frames and real milliseconds pass until the
// drawn ped and the drawn camera first change. docs/notes/frame-camera.ru.md has the numbers;
// tools/measure_input_latency.ps1 runs it.
//
// Kinds: walk (LAlt + W or S), run (W or S), sprint (W or S + Space), mouse (a mouse move on foot), aim (the
// right button held, then mouse moves; needs a gun, e.g. -SaWeapons=24:100).
// -SaLatencyProbeSettle=<ms> (6000), -SaLatencyProbePeriod=<ms> (3007), -SaLatencyProbeCount=<n> (8),
// -SaLatencyProbeCounts=<mouse counts> (40).
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"

#include "SaControls.h"

#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaLatency, Log, All);

namespace {

float LatencyMouseCounts()
{
    float Counts = 40.f;
    FParse::Value(SaCommandLine(), TEXT("SaLatencyProbeCounts="), Counts);
    return Counts;
}

bool ProbeIsMouse(const FString& Kind)
{
    return Kind == TEXT("mouse") || Kind == TEXT("aim");
}

void SetKey(std::bitset<192>& Down, std::bitset<192>& Pressed, const FKey& Key)
{
    const int32 Index = SaStepKeyList().IndexOfByKey(Key);
    if (Index != INDEX_NONE)
    {
        Down.set(static_cast<std::size_t>(Index));
        Pressed.set(static_cast<std::size_t>(Index));
    }
}

}

void ASaBootstrapGameMode::InitLatencyProbe()
{
    LatencyProbe.Reset();
    FString Kind;
    if (!FParse::Value(SaCommandLine(), TEXT("SaLatencyProbe="), Kind))
    {
        return;
    }
    if (Kind != TEXT("walk") && Kind != TEXT("run") && Kind != TEXT("sprint") && !ProbeIsMouse(Kind))
    {
        UE_LOG(LogSaLatency, Error, TEXT("-SaLatencyProbe=%s: the kinds are walk, run, sprint, mouse and aim."), *Kind);
        return;
    }
    LatencyProbe = MakeUnique<FLatencyProbe>();
    FLatencyProbe& P = *LatencyProbe;
    P.Kind = Kind;
    // Not a multiple of the 1/SimHz step: each injection meets the steps at another phase.
    P.PeriodMs = 3007.0;
    FParse::Value(SaCommandLine(), TEXT("SaLatencyProbeSettle="), P.SettleMs);
    FParse::Value(SaCommandLine(), TEXT("SaLatencyProbePeriod="), P.PeriodMs);
    FParse::Value(SaCommandLine(), TEXT("SaLatencyProbeCount="), P.Count);
    UE_LOG(LogSaLatency, Display, TEXT("Latency probe: %s, %d times every %.0f ms from %.0f ms on, sim %d Hz."), *Kind, P.Count,
        P.PeriodMs, P.SettleMs, SimHz);
}

void ASaBootstrapGameMode::LatencyProbeInput()
{
    if (!LatencyProbe || LatencyProbe->Done >= LatencyProbe->Count)
    {
        return;
    }
    FLatencyProbe& P = *LatencyProbe;
    const double Since = P.Clock - P.SettleMs;
    // The aim button is held from a second before the first move to the end.
    if (P.Kind == TEXT("aim") && Since >= -1000.0)
    {
        SetKey(KeysDown, KeysPressed, EKeys::RightMouseButton);
    }
    if (Since < 0.0)
    {
        return;
    }
    const int32 Index = static_cast<int32>(Since / P.PeriodMs);
    const double Phase = Since - Index * P.PeriodMs;
    if (Index >= P.Count)
    {
        return;
    }
    const bool Mouse = ProbeIsMouse(P.Kind);
    // Keys are held for the first half of each period; the mouse moves in one frame.
    const bool Give = Mouse ? Index >= P.Done && P.InjectedAtMs < 0.0 : Phase < P.PeriodMs * 0.5;
    if (!Give)
    {
        if (!Mouse && P.InjectedAtMs >= 0.0 && Phase >= P.PeriodMs * 0.5)
        {
            // Released: whatever was not seen by now is not counted.
            if (!P.bPedSeen || !P.bCameraSeen)
            {
                UE_LOG(LogSaLatency, Warning, TEXT("Latency probe %d: %s%s not seen while held."), P.Done,
                    P.bPedSeen ? TEXT("") : TEXT("ped "), P.bCameraSeen ? TEXT("") : TEXT("camera"));
            }
            P.InjectedAtMs = -1.0;
            ++P.Done;
        }
        return;
    }
    if (Mouse)
    {
        const float Counts = LatencyMouseCounts();
        PendingMouseX += Counts;
        FrameMouseX += Counts;
    }
    else
    {
        // Forward and back by turns, so the ped stays near its start and runs into nothing.
        SetKey(KeysDown, KeysPressed, (Index & 1) == 0 ? EKeys::W : EKeys::S);
        if (P.Kind == TEXT("walk"))
        {
            SetKey(KeysDown, KeysPressed, EKeys::LeftAlt);
        }
        else if (P.Kind == TEXT("sprint"))
        {
            SetKey(KeysDown, KeysPressed, EKeys::SpaceBar);
        }
    }
    if (P.InjectedAtMs < 0.0)
    {
        // The first frame of this injection: what was drawn before it is the base.
        P.InjectedAtMs = P.Clock;
        P.InjectedFrames = 0;
        P.bPedSeen = P.bCameraSeen = false;
        P.BasePed = FVector(DrawnPedPosition.x, DrawnPedPosition.y, DrawnPedPosition.z);
        P.BaseHeading = DrawnPedHeading;
        P.BaseFront = FVector(DrawnCameraForward.x, DrawnCameraForward.y, DrawnCameraForward.z);
        P.BaseSource = FVector(DrawnCameraPosition.x, DrawnCameraPosition.y, DrawnCameraPosition.z);
    }
}

void ASaBootstrapGameMode::LatencyProbeFrame(float DeltaSeconds)
{
    if (!LatencyProbe)
    {
        return;
    }
    FLatencyProbe& P = *LatencyProbe;
    if (P.InjectedAtMs >= 0.0)
    {
        // This frame has been drawn (DrawFrame ran after the input was read).
        const double Ms = P.Clock - P.InjectedAtMs;
        const bool WasPedSeen = P.bPedSeen, WasCameraSeen = P.bCameraSeen;
        const FVector Ped(DrawnPedPosition.x, DrawnPedPosition.y, DrawnPedPosition.z);
        const FVector Front(DrawnCameraForward.x, DrawnCameraForward.y, DrawnCameraForward.z);
        if (!P.bPedSeen && (FVector::Dist(Ped, P.BasePed) > 1e-3 ||
            FMath::Abs(FMath::FindDeltaAngleRadians(P.BaseHeading, DrawnPedHeading)) > 1e-4f))
        {
            P.bPedSeen = true;
            P.PedMs.Add(Ms);
            P.PedFrames.Add(P.InjectedFrames);
        }
        const FVector Source(DrawnCameraPosition.x, DrawnCameraPosition.y, DrawnCameraPosition.z);
        if (!P.bCameraSeen && ((Front - P.BaseFront).Size() > 1e-5 || FVector::Dist(Source, P.BaseSource) > 1e-3))
        {
            P.bCameraSeen = true;
            P.CameraMs.Add(Ms);
            P.CameraFrames.Add(P.InjectedFrames);
        }
        ++P.InjectedFrames;
        const bool Mouse = ProbeIsMouse(P.Kind);
        if (Mouse && ((P.bCameraSeen && (P.Kind == TEXT("mouse") || P.bPedSeen)) || Ms > P.PeriodMs * 0.9))
        {
            UE_LOG(LogSaLatency, Display, TEXT("Latency probe %d: camera %s, ped %s."), P.Done,
                P.bCameraSeen ? *FString::Printf(TEXT("%.1f ms / %d frames"), P.CameraMs.Last(), P.CameraFrames.Last()) : TEXT("-"),
                P.bPedSeen ? *FString::Printf(TEXT("%.1f ms / %d frames"), P.PedMs.Last(), P.PedFrames.Last()) : TEXT("-"));
            P.InjectedAtMs = -1.0;
            ++P.Done;
        }
        else if (!Mouse && P.bPedSeen && P.bCameraSeen && !(WasPedSeen && WasCameraSeen))
        {
            UE_LOG(LogSaLatency, Display, TEXT("Latency probe %d: ped %.1f ms / %d frames, camera %.1f ms / %d frames."), P.Done,
                P.PedMs.Last(), P.PedFrames.Last(), P.CameraMs.Last(), P.CameraFrames.Last());
        }
    }
    if (P.Clock >= P.SettleMs)
    {
        P.FrameMsSum += static_cast<double>(DeltaSeconds) * 1000.0;
        ++P.FrameCount;
    }
    P.Clock += static_cast<double>(DeltaSeconds) * 1000.0;
    if (P.Done >= P.Count && P.Count > 0)
    {
        LatencyProbeReport();
        LatencyProbe.Reset();
        if (FParse::Param(SaCommandLine(), TEXT("SaLatencyProbeExit")))
        {
            EndRun(TEXT("the latency probe ended"));
        }
    }
}

void ASaBootstrapGameMode::LatencyProbeReport()
{
    if (!LatencyProbe)
    {
        return;
    }
    const FLatencyProbe& P = *LatencyProbe;
    const auto Summary = [](const TArray<double>& Ms, const TArray<int32>& Frames)
    {
        if (Ms.IsEmpty())
        {
            return FString(TEXT("not seen"));
        }
        double Sum = 0.0, Min = Ms[0], Max = Ms[0];
        int32 FrameSum = 0;
        for (int32 I = 0; I < Ms.Num(); ++I)
        {
            Sum += Ms[I];
            Min = FMath::Min(Min, Ms[I]);
            Max = FMath::Max(Max, Ms[I]);
            FrameSum += Frames[I];
        }
        return FString::Printf(TEXT("mean %.1f ms (min %.1f, max %.1f), mean %.2f frames, n=%d"), Sum / Ms.Num(), Min, Max,
            static_cast<double>(FrameSum) / Ms.Num(), Ms.Num());
    };
    UE_LOG(LogSaLatency, Display, TEXT("Latency probe result (%s, sim %d Hz, mean frame %.2f ms): ped %s; camera %s."), *P.Kind, SimHz,
        P.FrameCount > 0 ? P.FrameMsSum / P.FrameCount : 0.0, *Summary(P.PedMs, P.PedFrames), *Summary(P.CameraMs, P.CameraFrames));
}
