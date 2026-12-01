#pragma once

#include "CoreMinimal.h"
#include "Engine/Scene.h"

class APlayerController;
class APostProcessVolume;
class UCanvas;
class UWorld;

// "Unreal graphics" (docs/notes/ue-graphics.ru.md): Unreal post effects the executable does not
// have, offered for fun on an overlay menu (F10). Every option is off by default, and off means
// the level's post process volume and the project's console variables exactly as they were, so
// the executable's look stays the reference. A deliberate deviation, only when the player turns
// it on. Only effects that change a picture of unlit materials are offered; the note lists the
// rest and why.
//
// The choice is kept in the port's own file (SaUnrealGraphics.ini in the user files), not in
// gta_sa.set. Unattended options: -SaGfx=<key>:<value>,... sets options for one run without
// saving them; -SaGfxMenu opens the menu at start (for a capture with -SaCaptureHud);
// -SaGfxBench[=<seconds per state>] steps through every option's values after a warm-up and
// logs the frame and GPU time of each (written to Saved/SaGfxBench.txt).
class FSaGraphicsOptions
{
public:
    void Start(UWorld* World, const FString& UserFilesDirectory);
    // Every drawn frame, before the game reads its input: F10 opens and closes the menu, the
    // arrows and Enter change options while it is open.
    void Frame(APlayerController* Player, float DeltaSeconds);
    void Draw(UCanvas* Canvas) const;
    // The menu takes the keyboard while it is open.
    bool IsOpen() const { return bOpen; }

private:
    struct FOption
    {
        const TCHAR* Key;
        const TCHAR* Label;
        TArray<const TCHAR*> Values; // value 0 is "as the game is"
        TArray<const TCHAR*> Costs;  // measured off screen per value (docs/notes/ue-graphics.ru.md)
        int32 Value = 0;
    };
    struct FVolume
    {
        TWeakObjectPtr<APostProcessVolume> Volume;
        FPostProcessSettings Original;
    };

    void Apply();
    void ApplyConsoleVariable(const TCHAR* Name, bool bSet, float Value, float& Original, bool& bCaptured);
    void Load();
    void Save() const;
    bool ParseCommandLine();
    void BenchFrame(float DeltaSeconds);

    TArray<FOption> Options;
    TArray<FVolume> Volumes;
    FString SettingsPath;
    bool bSaving = true;
    bool bOpen = false;
    int32 Selected = 0;
    // The console variables' values before an option changed them, restored when it is off.
    float OriginalAntiAliasing = 0.f;
    bool bCapturedAntiAliasing = false;
    float OriginalSharpen = 0.f;
    bool bCapturedSharpen = false;
    float OriginalMaxFps = 0.f;
    bool bCapturedMaxFps = false;
    float OriginalVSync = 0.f;
    bool bCapturedVSync = false;
    float OriginalScreenPercentage = 0.f;
    bool bCapturedScreenPercentage = false;
    float OriginalDynamicResMode = 0.f;
    bool bCapturedDynamicResMode = false;
    float OriginalDynamicResBudget = 0.f;
    bool bCapturedDynamicResBudget = false;
    float OriginalDynamicResMin = 0.f;
    bool bCapturedDynamicResMin = false;
    float OriginalDynamicResMax = 0.f;
    bool bCapturedDynamicResMax = false;
    // The live frame and GPU times shown in the menu's title, averaged over half a second.
    double WindowSeconds = 0.0;
    int32 WindowFrames = 0;
    double WindowGpuMs = 0.0;
    FString LiveText;
    float LoggedAutoFraction = -1.f;
    // -SaGfxBench.
    struct FBenchState
    {
        int32 Option = -1; // -1: everything as the game is
        int32 Value = 0;
    };
    TArray<FBenchState> BenchStates;
    int32 BenchIndex = -1;
    double BenchClock = 0.0;
    double BenchSeconds = 5.0;
    double BenchWarmup = 20.0;
    double BenchFrameMs = 0.0;
    double BenchGpuMs = 0.0;
    int32 BenchFrames = 0;
    TArray<FString> BenchLines;
    TArray<double> BenchGpu; // per finished state, in BenchStates' order
};
