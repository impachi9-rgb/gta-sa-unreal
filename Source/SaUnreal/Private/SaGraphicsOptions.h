#pragma once

#include "CoreMinimal.h"
#include "Engine/Scene.h"
#include "GraphicsSettings.h"
#include "UObject/StrongObjectPtr.h"

class APlayerController;
class APostProcessVolume;
class UWorld;

// The port's graphics options in the game (docs/notes/graphics-settings.ru.md,
// docs/notes/ue-graphics.ru.md): applies the live options of the graphics settings
// (SaGraphicsSettings.h). Their screen is the game menu's Graphics tab (GameMenu.h, ADR 0164).
//
// The live options are Unreal's: post effects the executable does not have, anti-aliasing,
// render scale, upscalers, frame pacing. Each value 0 is the level's post process volume and the
// project's console variables exactly as they were, so the executable's look stays the
// reference; "Original" sets them all to it. The anti-aliasing is the exception: the renderer is
// deferred only (docs/adr/0159-deferred-only.ru.md), so r.AntiAliasingMethod is always set, and
// Original's "Game menu" follows the original Display menu's level (SetMenuAntialiasing). The
// options read at start reach their systems as switches (SaGraphicsSettings::RunSwitches).
//
// F10 opens the game menu at its Graphics tab. Unattended options:
// -SaGfx=<id>:<value>,... sets options for one run without saving them; -SaGfxMenu opens the
// screen at start, -SaGfxMenuAt=<seconds> that much later (for a capture with -SaCaptureHud); -SaGfxKeys=<key>,... presses the screen's
// keys one by one after it opens; -SaGfxBench[=<seconds per state>] steps through every effect's
// values after a warm-up and logs the frame and GPU time of each (Saved/SaGfxBench.txt).
class FSaGraphicsOptions
{
public:
    FSaGraphicsOptions();
    ~FSaGraphicsOptions();

    void Start(UWorld* World, const FString& UserFilesDirectory);
    // Every drawn frame, before the game reads its input: F10, -SaGfxMenu, the bench.
    void Frame(APlayerController* Player, float DeltaSeconds);
    // The screen of ADR 0154 is now the game menu's Graphics tab: nothing of its own is open.
    bool IsOpen() const { return false; }
    bool TakesInput() const { return false; }
    // The classic menu's entry: the mode and its switch.
    bool IsModern() const;
    void SetMode(sa::gfx::Mode Mode, const TCHAR* Why);
    // Opens the game menu's Graphics tab (OpenGameMenu); -SaGfxKeys= goes to GameMenuKeys.
    void OpenScreen(APlayerController* Player, const TCHAR* Why);
    TFunction<void(const TCHAR*)> OpenGameMenu;
    TFunction<void(const FString&)> GameMenuKeys;
    // The player's profile changed (the game menu applied it): the live options, then the file.
    void ProfileApplied(const TCHAR* Why);
    // False for a vendor upscaler or frame generation whose plugin is not loaded.
    bool IsValueAvailable(const sa::gfx::Setting& Setting, int32 Value) const;
    // "frame 8.31 ms   GPU 5.20 ms", every half second.
    const FString& LiveFrameText() const { return LiveText; }
    // The original Display menu's antialiasing level is on (more than one sample): "Game menu"
    // draws SMAA, else no anti-aliasing (ASaBootstrapGameMode::ApplyAntialiasing).
    void SetMenuAntialiasing(bool bOn);

private:
    struct FOption
    {
        FString Key;
        TArray<FString> Values;
        int32 Value = 0;
    };
    struct FVolume
    {
        TWeakObjectPtr<APostProcessVolume> Volume;
        FPostProcessSettings Original;
    };

    // The profile's values in effect, then ApplyValues.
    void Apply();
    void ApplyValues();
    void ApplyConsoleVariable(const TCHAR* Name, bool bSet, float Value);
    // False for a vendor upscaler or frame generation whose plugin is not loaded.
    bool IsAvailable(int32 Option, int32 Value) const;
    void BenchFrame(float DeltaSeconds);
    TArray<FOption> Options;
    TArray<FVolume> Volumes;
    TMap<FString, float> Originals;
    // The live frame and GPU times shown on the screen, averaged over half a second.
    double WindowSeconds = 0.0;
    int32 WindowFrames = 0;
    double WindowGpuMs = 0.0;
    FString LiveText;
    float LoggedAutoFraction = -1.f;
    // SetMenuAntialiasing: the menu's level is above off.
    bool bMenuAntialiasing = false;
    bool bOpenAtStart = false;
    double OpenAtSeconds = 0.0;
    double RunSeconds = 0.0;
    // -SaGfxKeys=.
    TArray<FString> ScriptKeys;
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
