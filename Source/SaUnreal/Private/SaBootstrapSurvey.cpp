// -SaSurvey=<file>: frames of many places, clocks and weathers in one off-screen run, for the
// colour survey against the original (tools/colour_survey.py, docs/notes/colour-survey.ru.md).
//
// The file has the shot lines of FrameCapture.asi (tools/capture_original.ps1):
//   name x y z lookX lookY lookZ hour minute weather [flags...]
// in GTA metres; "#" comments, "wait" and "slot" lines (the original's) are skipped. For every
// shot the spectator moves to the eye and looks at the target (the world streams around it, as
// with -SaCamera/-SaLookAt), the clock is set and held (as FrameCapture holds the original's with
// SetGameClock) and the weather forced (CWeather::ForceWeatherNow), and after -SaSurveySeconds
// (8 by default) of real time the frame is saved as Saved/Screenshots/<prefix><name>.png. The
// timecycle values of the frame go to the log ("Survey shot ..."). The run exits after the last.
// "filterlight=<x>" (tools/colour_survey.py takes it from the original's log) gives the colour
// filter the original's smoothed player lighting of that frame: the spectator has no player.
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"

#include "HAL/PlatformMisc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "GameFramework/HUD.h"
#include "UnrealClient.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaSurvey, Log, All);

void ASaBootstrapGameMode::LoadSurvey()
{
    FString Path;
    if (!FParse::Value(SaCommandLine(), TEXT("SaSurvey="), Path))
    {
        return;
    }
    TArray<FString> Lines;
    if (!FFileHelper::LoadFileToStringArray(Lines, *Path))
    {
        UE_LOG(LogSaSurvey, Error, TEXT("Survey: could not read %s."), *Path);
        return;
    }
    FParse::Value(SaCommandLine(), TEXT("SaSurveySeconds="), SurveyWaitSeconds);
    FParse::Value(SaCommandLine(), TEXT("SaSurveyPrefix="), SurveyPrefix);
    for (const FString& Raw : Lines)
    {
        const FString Line = Raw.TrimStartAndEnd();
        if (Line.IsEmpty() || Line.StartsWith(TEXT("#")) || Line.StartsWith(TEXT("wait")) || Line.StartsWith(TEXT("slot")))
        {
            continue;
        }
        TArray<FString> Parts;
        Line.ParseIntoArrayWS(Parts);
        if (Parts.Num() < 10)
        {
            UE_LOG(LogSaSurvey, Error, TEXT("Survey: a shot needs 10 fields: %s"), *Line);
            continue;
        }
        FSurveyShot Shot;
        Shot.Name = Parts[0];
        Shot.Eye = FVector3f(FCString::Atof(*Parts[1]), FCString::Atof(*Parts[2]), FCString::Atof(*Parts[3]));
        Shot.Look = FVector3f(FCString::Atof(*Parts[4]), FCString::Atof(*Parts[5]), FCString::Atof(*Parts[6]));
        Shot.Hour = FCString::Atoi(*Parts[7]);
        Shot.Minute = FCString::Atoi(*Parts[8]);
        Shot.Weather = FCString::Atoi(*Parts[9]);
        for (int32 Index = 10; Index < Parts.Num(); ++Index)
        {
            FString Value;
            if (Parts[Index].Split(TEXT("filterlight="), nullptr, &Value))
            {
                Shot.FilterLight = FCString::Atof(*Value);
            }
        }
        SurveyShots.Add(Shot);
    }
    UE_LOG(LogSaSurvey, Display, TEXT("Survey: %d shots from %s, %.1f s each."), SurveyShots.Num(), *Path, SurveyWaitSeconds);
}

bool ASaBootstrapGameMode::SurveyActive() const
{
    return SurveyShots.Num() > 0 && SurveyIndex < SurveyShots.Num();
}

void ASaBootstrapGameMode::HoldSurveyShot()
{
    if (!SurveyActive() || SurveyIndex < 0)
    {
        return;
    }
    const FSurveyShot& Shot = SurveyShots[SurveyIndex];
    // SetGameClock and ForceWeatherNow every step, as FrameCapture.asi does for the original.
    Clock.SetTime(static_cast<std::uint8_t>(Shot.Hour), static_cast<std::uint8_t>(Shot.Minute), Clock.State().weekday,
        Timer.State().timeInMilliseconds);
    GameWeather.ForceWeatherNow(static_cast<std::int16_t>(FMath::Clamp(Shot.Weather, 0, sa::kWeatherCount - 1)));
    APlayerController* Player = GetWorld()->GetFirstPlayerController();
    if (APawn* Pawn = Player ? Player->GetPawn() : nullptr)
    {
        const auto ToUnreal = [this](const FVector3f& G)
        {
            return FVector((G.X - GtaOrigin.x) * 100.0, -(G.Y - GtaOrigin.y) * 100.0, (G.Z - GtaOrigin.z) * 100.0);
        };
        const FVector Eye = ToUnreal(Shot.Eye);
        Pawn->SetActorLocation(Eye);
        Player->SetControlRotation((ToUnreal(Shot.Look) - Eye).Rotation());
    }
    // The original's frames hide the HUD (FrameCapture patches CHud::Draw and DrawAfterFade).
    if (AHUD* Hud = Player ? Player->GetHUD() : nullptr)
    {
        Hud->bShowHUD = false;
    }
}

void ASaBootstrapGameMode::StepSurvey(float DeltaSeconds)
{
    if (SurveyShots.Num() == 0)
    {
        return;
    }
    if (SurveyIndex >= SurveyShots.Num())
    {
        return;
    }
    if (SurveyIndex < 0)
    {
        SurveyIndex = 0;
        SurveyShotSeconds = 0;
        HoldSurveyShot();
        return;
    }
    if (bSurveyScreenshotPending)
    {
        if (FScreenshotRequest::IsScreenshotRequested())
        {
            return;
        }
        bSurveyScreenshotPending = false;
        ++SurveyIndex;
        SurveyShotSeconds = 0;
        if (SurveyIndex >= SurveyShots.Num())
        {
            UE_LOG(LogSaSurvey, Display, TEXT("Survey: done."));
            EndRun(TEXT("the survey ended"), TEXT("SaSurvey"));
            return;
        }
        HoldSurveyShot();
        return;
    }
    HoldSurveyShot();
    SurveyShotSeconds += DeltaSeconds;
    if (SurveyShotSeconds < SurveyWaitSeconds)
    {
        return;
    }
    const FSurveyShot& Shot = SurveyShots[SurveyIndex];
    const FString File = FPaths::ProjectSavedDir() / TEXT("Screenshots") / (SurveyPrefix + Shot.Name + TEXT(".png"));
    FScreenshotRequest::RequestScreenshot(File, false, false);
    bSurveyScreenshotPending = true;
    const sa::ColourSet& C = TimeCycle.Current();
    UE_LOG(LogSaSurvey, Display,
        TEXT("Survey shot %s: %02d:%02d weather %d, DNBalance %.4f, ambient %.4f %.4f %.4f, ambientObj %.4f %.4f %.4f, ")
        TEXT("skyTop %d %d %d, skyBottom %d %d %d, postFx1 %.1f %.1f %.1f %.1f, postFx2 %.1f %.1f %.1f %.1f, ")
        TEXT("fogStart %.1f, farClip %.1f, sunCore %d %d %d, sunCorona %d %d %d, sunSize %.4f, ")
        TEXT("beforeBrightness %.4f %.4f %.4f, toSun %.4f %.4f %.4f, colour filter light %.4f -> %s"),
        *Shot.Name, Shot.Hour, Shot.Minute, Shot.Weather, DNBalance, C.ambientRed, C.ambientGreen, C.ambientBlue,
        C.ambientRedObj, C.ambientGreenObj, C.ambientBlueObj, int32(C.skyTopRed), int32(C.skyTopGreen), int32(C.skyTopBlue),
        int32(C.skyBottomRed), int32(C.skyBottomGreen), int32(C.skyBottomBlue), C.postFx1Red, C.postFx1Green, C.postFx1Blue,
        C.postFx1Alpha, C.postFx2Red, C.postFx2Green, C.postFx2Blue, C.postFx2Alpha, C.fogStart, C.farClip,
        int32(C.sunCoreRed), int32(C.sunCoreGreen), int32(C.sunCoreBlue), int32(C.sunCoronaRed), int32(C.sunCoronaGreen),
        int32(C.sunCoronaBlue), C.sunSize, C.ambientBeforeBrightnessRed, C.ambientBeforeBrightnessGreen,
        C.ambientBeforeBrightnessBlue, TimeCycle.VectorToSun().x, TimeCycle.VectorToSun().y, TimeCycle.VectorToSun().z,
        ColourFilterLight.smoothed, *File);
}
