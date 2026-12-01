#include "SaGraphicsOptions.h"
#include "SaScenarioSequence.h"
#include "SaUserFiles.h"

#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/World.h"
#include "DynamicResolutionState.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "InputCoreTypes.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Performance/MaxTickRateHandlerModule.h"
#include "RHI.h"
#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <windows.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogSaGraphics, Log, All);

namespace
{
// The options' indices in FSaGraphicsOptions::Options.
enum : int32
{
    AntiAliasing,
    Bloom,
    LensFlares,
    MotionBlur,
    Sharpen,
    ToneCurve,
    Vivid,
    Vignette,
    FilmGrain,
    Fringe,
    // Render below the output resolution and upscale (docs/adr/0153-render-scale.ru.md).
    RenderScale,
    Upscaler,
    FrameGeneration,
    // Bug 280: frame pacing, the player's choice only (off: the frame rate is not limited).
    FrameLimit,
    VSync,
    OptionCount
};
// The first "Auto" value of the render scale option (dynamic resolution).
constexpr int32 FirstAutoScale = 6;
// The upscaler's values; the vendor ones follow VendorPlugins' order.
enum : int32
{
    UpscalerAuto,
    UpscalerSpatial,
    UpscalerTsr,
    UpscalerDlss,
};
// Frame generation's values, in VendorPlugins' order after "Off".
enum : int32
{
    FrameGenerationOff,
    FrameGenerationDlss,
};
// "Auto" below 100 %: TSR instead of MSAA with the spatial upscale (docs/adr/0153-render-scale.ru.md).
constexpr bool bAutoUpscalerIsTsr = true;

// A vendor upscaler and frame generation plugin a developer installs locally
// (docs/notes/upscalers.ru.md): none may be in the repository or the package, their licences are
// not GPL-compatible. The port only sets their console variables, which exist while the plugin
// is loaded, so nothing is compiled against them.
struct FVendorPlugin
{
    const TCHAR* UpscalerVariable;
    const TCHAR* FrameGenerationVariable;
    const TCHAR* LatencyVariable; // the latency reduction its frame generation requires
};
// The names: XeSS and FSR from their vendors' documentation (GameTechDev/XeSSUnrealPlugin
// README, gpuopen.com/learn/ue-fsr); DLSS, DLSS-G and Reflex from NVIDIA's forum, not confirmed
// by a primary document. Start() logs which of them exist in a run.
constexpr FVendorPlugin VendorPlugins[] = {
    {TEXT("r.NGX.DLSS.Enable"), TEXT("r.Streamline.DLSSG.Enable"), TEXT("t.Streamline.Reflex.Enable")},
    {TEXT("r.FidelityFX.FSR.Enabled"), TEXT("r.FidelityFX.FI.Enabled"), nullptr},
    {TEXT("r.XeSS.Enabled"), TEXT("r.XeFG.Enabled"), TEXT("r.XeLL.Enabled")},
};

bool HasConsoleVariable(const TCHAR* Name)
{
    return Name && IConsoleManager::Get().FindConsoleVariable(Name) != nullptr;
}

double GpuFrameMs()
{
    return FPlatformTime::ToMilliseconds64(RHIGetGPUFrameCycles(0));
}

// Bug 280: the frame limit (t.MaxFPS) on a fixed grid of frame starts. The engine's own wait is
// 1/rate minus the frame's length, so a long frame is followed by a short one: at 120 FPS frames
// alternated 7 and 10 ms (docs/notes/frame-evenness.ru.md). Here each frame starts one period
// after the previous frame's start on the grid; a frame that ran past its slot starts the grid
// again from now instead of catching up. Waits on a high-resolution waitable timer to 0.5 ms
// before the slot, then yields until it: Sleep keeps the system timer's resolution, which Windows
// 11 does not raise to 1 ms for a process without a visible window (a 3 ms Sleep took 12-15 ms
// off screen), so the engine's wait (Sleep beyond 5 ms) overshoots there too.
// -SaEngineFrameLimiter keeps the engine's wait. Only acts while a limit is set.
class FSaFrameLimiter final : public IMaxTickRateHandlerModule
{
public:
    virtual void Initialize() override {}
    virtual void SetEnabled(bool bInEnabled) override { bEnabled = bInEnabled; }
    virtual bool GetEnabled() override { return bEnabled; }
    virtual bool GetAvailable() override { return true; }
    virtual void SetFlags(uint32 InFlags) override { Flags = InFlags; }
    virtual uint32 GetFlags() override { return Flags; }
    virtual bool HandleMaxTickRate(float DesiredMaxTickRate) override
    {
        if (!bEnabled || DesiredMaxTickRate <= 0.f || SaRunParam(TEXT("SaEngineFrameLimiter")))
        {
            NextStart = 0.0;
            return false;
        }
        const double Period = 1.0 / DesiredMaxTickRate;
        double Now = FPlatformTime::Seconds();
        NextStart = NextStart > 0.0 ? NextStart + Period : Now;
        if (Now >= NextStart)
        {
            // Late (or the first frame): no wait, the grid restarts here.
            NextStart = Now;
            return true;
        }
        if (NextStart - Now > 0.0005)
        {
            WaitFor(NextStart - Now - 0.0005);
        }
        while (FPlatformTime::Seconds() < NextStart)
        {
            FPlatformProcess::SleepNoStats(0.f);
        }
        return true;
    }

    ~FSaFrameLimiter()
    {
#if PLATFORM_WINDOWS
        if (Timer)
        {
            CloseHandle(Timer);
        }
#endif
    }

private:
    void WaitFor(double Seconds)
    {
#if PLATFORM_WINDOWS
        if (!Timer)
        {
            Timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        }
        if (Timer)
        {
            LARGE_INTEGER Due;
            Due.QuadPart = -static_cast<LONGLONG>(Seconds * 1.0e7); // relative, in 100 ns
            if (SetWaitableTimer(Timer, &Due, 0, nullptr, nullptr, 0))
            {
                WaitForSingleObject(Timer, INFINITE);
                return;
            }
        }
#endif
        // Elsewhere (or without the timer): yield the time slice until then.
        const double End = FPlatformTime::Seconds() + Seconds;
        while (FPlatformTime::Seconds() < End)
        {
            FPlatformProcess::SleepNoStats(0.f);
        }
    }

    bool bEnabled = true;
    uint32 Flags = 0;
    double NextStart = 0.0;
#if PLATFORM_WINDOWS
    HANDLE Timer = nullptr;
#endif
};
}

void FSaGraphicsOptions::Start(UWorld* World, const FString& UserFilesDirectory)
{
    // Costs: the change of the GPU frame time against everything off, measured off screen by
    // -SaGfxBench (3 rounds) at 2560x1440 over Grove Street on an RTX 5070, frame ~2.9 ms
    // (docs/notes/ue-graphics.ru.md). The noise is about 0.1 ms: "~0" is a mean within it.
    // Value 0 costs nothing by definition.
    Options.SetNum(OptionCount);
    Options[AntiAliasing] = {TEXT("aa"), TEXT("Anti-aliasing"), {TEXT("Game menu (MSAA)"), TEXT("FXAA"), TEXT("TAA"), TEXT("TSR")},
        {TEXT(""), TEXT("~0 ms"), TEXT("~0 ms"), TEXT("+0.05 ms")}};
    Options[Bloom] = {TEXT("bloom"), TEXT("Bloom"), {TEXT("Off"), TEXT("Soft"), TEXT("Strong")}, {TEXT(""), TEXT("+0.10 ms"), TEXT("+0.05 ms")}};
    Options[LensFlares] = {TEXT("lensflares"), TEXT("Lens flares"), {TEXT("Off"), TEXT("On")}, {TEXT(""), TEXT("~0 ms")}};
    Options[MotionBlur] = {TEXT("motionblur"), TEXT("Motion blur"), {TEXT("Off"), TEXT("On"), TEXT("Strong")},
        {TEXT(""), TEXT("+0.11 ms"), TEXT("+0.11 ms")}};
    Options[Sharpen] = {TEXT("sharpen"), TEXT("Sharpen"), {TEXT("Off"), TEXT("On")}, {TEXT(""), TEXT("~0 ms")}};
    Options[ToneCurve] = {TEXT("tonecurve"), TEXT("Filmic tone curve"), {TEXT("Off"), TEXT("On")}, {TEXT(""), TEXT("~0 ms")}};
    Options[Vivid] = {TEXT("vivid"), TEXT("Vivid colours"), {TEXT("Off"), TEXT("On")}, {TEXT(""), TEXT("~0 ms")}};
    Options[Vignette] = {TEXT("vignette"), TEXT("Vignette"), {TEXT("Off"), TEXT("On")}, {TEXT(""), TEXT("+0.10 ms")}};
    Options[FilmGrain] = {TEXT("filmgrain"), TEXT("Film grain"), {TEXT("Off"), TEXT("On")}, {TEXT(""), TEXT("~0 ms")}};
    Options[Fringe] = {TEXT("fringe"), TEXT("Chromatic aberration"), {TEXT("Off"), TEXT("On")}, {TEXT(""), TEXT("~0 ms")}};
    // r.ScreenPercentage: the scene renders at this share of the output's width and height, the
    // upscale follows the anti-aliasing option (docs/adr/0153-render-scale.ru.md); the HUD and
    // menus draw after it at the output resolution. "Auto": dynamic resolution between 50 and
    // 100 % to keep the GPU frame under the budget. Not benchmarked by -SaGfxBench (the frame
    // and the cost depend on the screen, not on the scene): tools\perf_routes.ps1 measures it.
    Options[RenderScale] = {TEXT("scale"), TEXT("Render scale"),
        {TEXT("100 %"), TEXT("85 %"), TEXT("77 %"), TEXT("67 %"), TEXT("58 %"), TEXT("50 %"), TEXT("Auto 60 FPS"), TEXT("Auto 120 FPS")},
        {TEXT(""), TEXT(""), TEXT(""), TEXT(""), TEXT(""), TEXT(""), TEXT(""), TEXT("")}};
    // How the scene reaches the output resolution below 100 % (and which anti-aliasing pass at
    // 100 %): "Auto" is the measured choice, "Spatial" keeps the anti-aliasing option (MSAA) and
    // upscales after it, "TSR" turns on Unreal's temporal upscaler in place of MSAA. The vendor
    // values work only with their plugin installed and are skipped in the menu otherwise.
    Options[Upscaler] = {TEXT("upscaler"), TEXT("Upscaler"), {TEXT("Auto"), TEXT("Spatial"), TEXT("TSR"), TEXT("DLSS"), TEXT("FSR"), TEXT("XeSS")},
        {TEXT(""), TEXT(""), TEXT(""), TEXT(""), TEXT(""), TEXT("")}};
    // Vendor frame generation, with the plugin installed only (Direct3D 12).
    Options[FrameGeneration] = {TEXT("framegen"), TEXT("Frame generation"), {TEXT("Off"), TEXT("DLSS"), TEXT("FSR"), TEXT("XeSS")},
        {TEXT(""), TEXT(""), TEXT(""), TEXT("")}};
    // t.MaxFPS and r.VSync (docs/notes/frame-evenness.ru.md): not effects, so not benchmarked.
    Options[FrameLimit] = {TEXT("framelimit"), TEXT("Frame limit"),
        {TEXT("Off"), TEXT("60"), TEXT("120"), TEXT("144"), TEXT("165"), TEXT("240")}, {TEXT(""), TEXT(""), TEXT(""), TEXT(""), TEXT(""), TEXT("")}};
    Options[VSync] = {TEXT("vsync"), TEXT("VSync"), {TEXT("Off"), TEXT("On")}, {TEXT(""), TEXT("")}};

    FString Vendors;
    for (const FVendorPlugin& Plugin : VendorPlugins)
    {
        for (const TCHAR* Name : {Plugin.UpscalerVariable, Plugin.FrameGenerationVariable, Plugin.LatencyVariable})
        {
            if (HasConsoleVariable(Name))
            {
                Vendors += FString(TEXT(" ")) + Name;
            }
        }
    }
    UE_LOG(LogSaGraphics, Display, TEXT("Unreal graphics: vendor plugin variables:%s."), Vendors.IsEmpty() ? TEXT(" none") : *Vendors);

    Volumes.Reset();
    if (World)
    {
        for (TActorIterator<APostProcessVolume> It(World); It; ++It)
        {
            Volumes.Add({*It, It->Settings});
        }
    }
    if (Volumes.IsEmpty())
    {
        UE_LOG(LogSaGraphics, Warning, TEXT("Unreal graphics: the level has no post process volume; only the console variable options apply."));
    }
    static FSaFrameLimiter Limiter;
    static bool bLimiterRegistered = false;
    if (!bLimiterRegistered)
    {
        IModularFeatures::Get().RegisterModularFeature(IMaxTickRateHandlerModule::GetModularFeatureName(), &Limiter);
        bLimiterRegistered = true;
    }
    SettingsPath = FPaths::Combine(UserFilesDirectory, TEXT("SaUnrealGraphics.ini"));
    FParse::Value(SaCommandLine(), TEXT("SaGfxSettings="), SettingsPath);
    Load();
    // A run with -SaGfx= tries options without changing the player's file.
    bSaving = !ParseCommandLine();
    bOpen = FParse::Param(SaCommandLine(), TEXT("SaGfxMenu"));
    Apply();

    BenchStates.Reset();
    BenchIndex = -1;
    if (FParse::Param(SaCommandLine(), TEXT("SaGfxBench")) || FParse::Value(SaCommandLine(), TEXT("SaGfxBench="), BenchSeconds))
    {
        FParse::Value(SaCommandLine(), TEXT("SaGfxBenchWarmup="), BenchWarmup);
        BenchSeconds = FMath::Max(BenchSeconds, 2.0);
        bSaving = false;
        // Every state between two "all off" states, its cost against their mean: the scene
        // around the standing camera (traffic, peds, the clock) drifts by a few tenths of a
        // millisecond over a minute. -SaGfxBenchRounds=N repeats the whole sequence.
        int32 Rounds = 1;
        FParse::Value(SaCommandLine(), TEXT("SaGfxBenchRounds="), Rounds);
        BenchStates.Add({});
        for (int32 Round = 0; Round < FMath::Max(Rounds, 1); ++Round)
        {
            for (int32 Option = 0; Option < RenderScale; ++Option)
            {
                for (int32 Value = 1; Value < Options[Option].Values.Num(); ++Value)
                {
                    BenchStates.Add({Option, Value});
                    BenchStates.Add({});
                }
            }
        }
        BenchClock = 0.0;
        UE_LOG(LogSaGraphics, Display, TEXT("Unreal graphics bench: %d states of %.1f s after %.1f s."), BenchStates.Num(), BenchSeconds, BenchWarmup);
    }
}

void FSaGraphicsOptions::ApplyConsoleVariable(const TCHAR* Name, bool bSet, float Value)
{
    IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name);
    if (!Variable)
    {
        UE_LOG(LogSaGraphics, Warning, TEXT("Unreal graphics: no console variable %s."), Name);
        return;
    }
    const float* Original = Originals.Find(Name);
    if (!Original)
    {
        if (!bSet)
        {
            return; // never changed: nothing to restore
        }
        Original = &Originals.Add(Name, Variable->GetFloat());
    }
    // At the game's override level, like the menu's MSAA count; a command line still wins.
    SaNoteConsoleVariable(Variable);
    Variable->Set(bSet ? Value : *Original, ECVF_SetByGameOverride);
}

bool FSaGraphicsOptions::IsAvailable(int32 Option, int32 Value) const
{
    if (Option == Upscaler && Value >= UpscalerDlss)
    {
        return HasConsoleVariable(VendorPlugins[Value - UpscalerDlss].UpscalerVariable);
    }
    if (Option == FrameGeneration && Value > FrameGenerationOff)
    {
        return HasConsoleVariable(VendorPlugins[Value - FrameGenerationDlss].FrameGenerationVariable);
    }
    return true;
}

void FSaGraphicsOptions::Apply()
{
    // Render scale: a fixed share sets r.ScreenPercentage; "Auto" lets dynamic resolution
    // choose it every frame from the GPU time against the budget (r.DynamicRes.OperationMode 2:
    // regardless of the game user settings), between 50 and 100 %.
    static constexpr float ScreenPercentages[] = {100.f, 85.f, 77.f, 67.f, 58.f, 50.f, 100.f, 100.f};
    static constexpr float FrameBudgets[] = {0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 1000.f / 60.f, 1000.f / 120.f};
    const int32 Scale = Options[RenderScale].Value;
    const bool bAutoScale = Scale >= FirstAutoScale;
    ApplyConsoleVariable(TEXT("r.ScreenPercentage"), Scale != 0 && !bAutoScale, ScreenPercentages[Scale]);
    ApplyConsoleVariable(TEXT("r.DynamicRes.OperationMode"), bAutoScale, 2.f);
    ApplyConsoleVariable(TEXT("r.DynamicRes.FrameTimeBudget"), bAutoScale, FrameBudgets[Scale]);
    ApplyConsoleVariable(TEXT("r.DynamicRes.MinScreenPercentage"), bAutoScale, 50.f);
    ApplyConsoleVariable(TEXT("r.DynamicRes.MaxScreenPercentage"), bAutoScale, 100.f);

    // r.AntiAliasingMethod: 3 is the project's MSAA (its count from the game menu's level,
    // ASaBootstrapGameMode::ApplyAntialiasing); the others resolve without multisampling. The
    // engine upscales temporally only after a temporal method (TAA 2, TSR 4) and spatially
    // otherwise (SceneRendering.cpp, "Automatic screen percentage fallback"); a vendor plugin's
    // upscaler replaces the temporal pass, so it needs one too.
    static constexpr float AntiAliasingMethods[] = {3.f, 1.f, 2.f, 4.f};
    const int32 Aa = Options[AntiAliasing].Value;
    float AaMethod = AntiAliasingMethods[Aa];
    int32 Upscale = Options[Upscaler].Value;
    if (!IsAvailable(Upscaler, Upscale))
    {
        UE_LOG(LogSaGraphics, Warning, TEXT("Unreal graphics: upscaler %s is not installed (docs/notes/upscalers.ru.md); Auto instead."),
            Options[Upscaler].Values[Upscale]);
        Upscale = UpscalerAuto;
    }
    const bool bScaled = Scale != 0;
    if (Upscale == UpscalerTsr || Upscale >= UpscalerDlss || (Upscale == UpscalerAuto && bScaled && bAutoUpscalerIsTsr))
    {
        AaMethod = 4.f;
    }
    ApplyConsoleVariable(TEXT("r.AntiAliasingMethod"), AaMethod != 3.f, AaMethod);
    int32 Generation = Options[FrameGeneration].Value;
    if (!IsAvailable(FrameGeneration, Generation))
    {
        UE_LOG(LogSaGraphics, Warning, TEXT("Unreal graphics: frame generation %s is not installed (docs/notes/upscalers.ru.md); off."),
            Options[FrameGeneration].Values[Generation]);
        Generation = FrameGenerationOff;
    }
    // Vendor plugins (never in the repository, docs/adr/0153-render-scale.ru.md): each is
    // switched by its own console variables, which exist only while it is installed. They are
    // set off explicitly when not chosen: a plugin may turn itself on by default.
    for (int32 Vendor = 0; Vendor < UE_ARRAY_COUNT(VendorPlugins); ++Vendor)
    {
        const FVendorPlugin& Plugin = VendorPlugins[Vendor];
        if (HasConsoleVariable(Plugin.UpscalerVariable))
        {
            ApplyConsoleVariable(Plugin.UpscalerVariable, true, Upscale == UpscalerDlss + Vendor ? 1.f : 0.f);
        }
        const bool bGeneration = Generation == FrameGenerationDlss + Vendor;
        if (HasConsoleVariable(Plugin.FrameGenerationVariable))
        {
            ApplyConsoleVariable(Plugin.FrameGenerationVariable, true, bGeneration ? 1.f : 0.f);
        }
        if (HasConsoleVariable(Plugin.LatencyVariable))
        {
            // The vendor's latency reduction, which its frame generation requires.
            ApplyConsoleVariable(Plugin.LatencyVariable, true, bGeneration ? 1.f : 0.f);
        }
    }
    if (Generation != FrameGenerationOff && GDynamicRHI && FCString::Strcmp(GDynamicRHI->GetName(), TEXT("D3D12")) != 0)
    {
        UE_LOG(LogSaGraphics, Warning, TEXT("Unreal graphics: frame generation needs Direct3D 12; this run uses %s."), GDynamicRHI->GetName());
    }
    ApplyConsoleVariable(TEXT("r.Tonemapper.Sharpen"), Options[Sharpen].Value != 0, 1.f);
    static constexpr float FrameLimits[] = {0.f, 60.f, 120.f, 144.f, 165.f, 240.f};
    ApplyConsoleVariable(TEXT("t.MaxFPS"), Options[FrameLimit].Value != 0, FrameLimits[Options[FrameLimit].Value]);
    ApplyConsoleVariable(TEXT("r.VSync"), Options[VSync].Value != 0, 1.f);

    for (const FVolume& Entry : Volumes)
    {
        APostProcessVolume* Volume = Entry.Volume.Get();
        if (!Volume)
        {
            continue;
        }
        FPostProcessSettings& S = Volume->Settings;
        const FPostProcessSettings& O = Entry.Original;
        // Off restores exactly what the level's volume had (tools/ue_world_scene.py: bloom,
        // vignette and the tone curve at 0, manual exposure).
#define SA_RESTORE(Field) S.bOverride_##Field = O.bOverride_##Field; S.Field = O.Field
#define SA_SET(Field, Value) S.bOverride_##Field = true; S.Field = Value
        SA_RESTORE(BloomMethod);
        SA_RESTORE(BloomIntensity);
        SA_RESTORE(BloomThreshold);
        if (Options[Bloom].Value != 0)
        {
            // The scene is unlit and at most 1 after the decode: a threshold of -1 (every pixel
            // blooms) gives the soft glow; the standard method.
            SA_SET(BloomMethod, BM_SOG);
            SA_SET(BloomIntensity, Options[Bloom].Value == 1 ? 0.675f : 2.f);
            SA_SET(BloomThreshold, -1.f);
        }
        SA_RESTORE(LensFlareIntensity);
        SA_RESTORE(LensFlareThreshold);
        SA_RESTORE(LensFlareBokehSize);
        if (Options[LensFlares].Value != 0)
        {
            // The default threshold (8) is never reached by an unlit scene in [0, 1], and 0.85
            // made no visible flare at noon over Grove Street (mean pixel change 0.04/255): the
            // bright sky and the lights make the flares.
            SA_SET(LensFlareIntensity, 1.f);
            SA_SET(LensFlareThreshold, 0.6f);
            SA_SET(LensFlareBokehSize, 3.f);
        }
        SA_RESTORE(MotionBlurAmount);
        SA_RESTORE(MotionBlurMax);
        if (Options[MotionBlur].Value != 0)
        {
            SA_SET(MotionBlurAmount, Options[MotionBlur].Value == 1 ? 0.5f : 1.f);
            SA_SET(MotionBlurMax, Options[MotionBlur].Value == 1 ? 5.f : 10.f);
        }
        SA_RESTORE(ToneCurveAmount);
        if (Options[ToneCurve].Value != 0)
        {
            SA_SET(ToneCurveAmount, 1.f);
        }
        SA_RESTORE(ColorSaturation);
        SA_RESTORE(ColorContrast);
        if (Options[Vivid].Value != 0)
        {
            SA_SET(ColorSaturation, FVector4(1.25, 1.25, 1.25, 1.0));
            SA_SET(ColorContrast, FVector4(1.1, 1.1, 1.1, 1.0));
        }
        SA_RESTORE(VignetteIntensity);
        if (Options[Vignette].Value != 0)
        {
            SA_SET(VignetteIntensity, 0.5f);
        }
        SA_RESTORE(FilmGrainIntensity);
        if (Options[FilmGrain].Value != 0)
        {
            SA_SET(FilmGrainIntensity, 0.4f);
        }
        SA_RESTORE(SceneFringeIntensity);
        if (Options[Fringe].Value != 0)
        {
            SA_SET(SceneFringeIntensity, 3.f);
        }
#undef SA_RESTORE
#undef SA_SET
    }
    FString Summary;
    for (const FOption& Option : Options)
    {
        Summary += FString::Printf(TEXT(" %s=%s"), Option.Key, Option.Values[Option.Value]);
    }
    UE_LOG(LogSaGraphics, Display, TEXT("Unreal graphics:%s"), *Summary);
}

void FSaGraphicsOptions::Load()
{
    FString Text;
    if (!FFileHelper::LoadFileToString(Text, *SettingsPath))
    {
        return;
    }
    TArray<FString> Lines;
    Text.ParseIntoArrayLines(Lines);
    for (const FString& Line : Lines)
    {
        FString Key, Value;
        if (!Line.Split(TEXT("="), &Key, &Value))
        {
            continue;
        }
        Key.TrimStartAndEndInline();
        Value.TrimStartAndEndInline();
        for (FOption& Option : Options)
        {
            if (Key.Equals(Option.Key, ESearchCase::IgnoreCase))
            {
                const int32 Index = Option.Values.IndexOfByPredicate([&](const TCHAR* Name) { return Value.Equals(Name, ESearchCase::IgnoreCase); });
                if (Index >= 0)
                {
                    Option.Value = Index;
                }
            }
        }
    }
    UE_LOG(LogSaGraphics, Display, TEXT("Unreal graphics: read %s."), *SettingsPath);
}

void FSaGraphicsOptions::Save() const
{
    if (!bSaving)
    {
        return;
    }
    FString Text = TEXT("; SA-Unreal: Unreal post effects (F10 in the game). Not part of the original game.\n");
    for (const FOption& Option : Options)
    {
        Text += FString::Printf(TEXT("%s=%s\n"), Option.Key, Option.Values[Option.Value]);
    }
    if (!SaUserFiles::MayWrite(SettingsPath, TEXT("Unreal graphics")) || !FFileHelper::SaveStringToFile(Text, *SettingsPath))
    {
        UE_LOG(LogSaGraphics, Warning, TEXT("Unreal graphics: could not write %s."), *SettingsPath);
    }
}

bool FSaGraphicsOptions::ParseCommandLine()
{
    // -SaGfx=aa:tsr,bloom:soft,scale:67,... (value names as in the menu, without spaces:
    // "gamemenu(msaa)" is not needed, value 0 is the default anyway; an index works too:
    // bloom:2; a percentage without its sign: scale:67).
    FString List;
    if (!FParse::Value(SaCommandLine(), TEXT("SaGfx="), List, false))
    {
        return false;
    }
    TArray<FString> Items;
    List.ParseIntoArray(Items, TEXT(","));
    for (const FString& Item : Items)
    {
        FString Key, Value;
        if (!Item.Split(TEXT(":"), &Key, &Value))
        {
            Key = Item;
            Value = TEXT("1");
        }
        bool bFound = false;
        for (FOption& Option : Options)
        {
            if (!Key.Equals(Option.Key, ESearchCase::IgnoreCase))
            {
                continue;
            }
            // Without spaces, and without the percent sign: scale:67 is "67 %".
            int32 Index = Option.Values.IndexOfByPredicate([&](const TCHAR* Name) {
                const FString Compact = FString(Name).Replace(TEXT(" "), TEXT(""));
                return Compact.Equals(Value, ESearchCase::IgnoreCase) || Compact.Replace(TEXT("%"), TEXT("")).Equals(Value, ESearchCase::IgnoreCase); });
            if (Index < 0 && Value.IsNumeric())
            {
                Index = FCString::Atoi(*Value);
            }
            if (Option.Values.IsValidIndex(Index))
            {
                Option.Value = Index;
                bFound = true;
            }
        }
        if (!bFound)
        {
            UE_LOG(LogSaGraphics, Warning, TEXT("Unreal graphics: -SaGfx item %s is not an option and value."), *Item);
        }
    }
    return true;
}

void FSaGraphicsOptions::Frame(APlayerController* Player, float DeltaSeconds)
{
    WindowSeconds += DeltaSeconds;
    WindowGpuMs += GpuFrameMs();
    ++WindowFrames;
    if (WindowSeconds >= 0.5)
    {
        LiveText = FString::Printf(TEXT("frame %.2f ms   GPU %.2f ms"), WindowSeconds * 1000.0 / WindowFrames, WindowGpuMs / WindowFrames);
        if (GEngine && Options[RenderScale].Value >= FirstAutoScale)
        {
            // "Auto": the share dynamic resolution chose (an approximation, read off the render thread).
            FDynamicResolutionStateInfos Infos;
            GEngine->GetDynamicResolutionCurrentStateInfos(Infos);
            const float Fraction = Infos.ResolutionFractionApproximations[GDynamicPrimaryResolutionFraction];
            LiveText += FString::Printf(TEXT("   scale %.0f %%"), Fraction * 100.f);
            if (FMath::Abs(Fraction - LoggedAutoFraction) >= 0.05f)
            {
                LoggedAutoFraction = Fraction;
                UE_LOG(LogSaGraphics, Display, TEXT("Unreal graphics: auto render scale %.0f %%."), Fraction * 100.f);
            }
        }
        WindowSeconds = 0.0;
        WindowGpuMs = 0.0;
        WindowFrames = 0;
    }
    if (!BenchStates.IsEmpty())
    {
        BenchFrame(DeltaSeconds);
    }
    if (!Player)
    {
        return;
    }
    if (Player->WasInputKeyJustPressed(EKeys::F10))
    {
        bOpen = !bOpen;
        return;
    }
    if (!bOpen)
    {
        return;
    }
    if (Player->WasInputKeyJustPressed(EKeys::Up))
    {
        Selected = (Selected + Options.Num() - 1) % Options.Num();
    }
    if (Player->WasInputKeyJustPressed(EKeys::Down))
    {
        Selected = (Selected + 1) % Options.Num();
    }
    int32 Step = 0;
    if (Player->WasInputKeyJustPressed(EKeys::Right) || Player->WasInputKeyJustPressed(EKeys::Enter))
    {
        Step = 1;
    }
    if (Player->WasInputKeyJustPressed(EKeys::Left))
    {
        Step = -1;
    }
    if (Step != 0)
    {
        FOption& Option = Options[Selected];
        // Values of plugins that are not installed are skipped; value 0 always is.
        do
        {
            Option.Value = (Option.Value + Option.Values.Num() + Step) % Option.Values.Num();
        } while (!IsAvailable(Selected, Option.Value));
        Apply();
        Save();
    }
}

void FSaGraphicsOptions::BenchFrame(float DeltaSeconds)
{
    const auto SetState = [this](int32 Index)
    {
        for (FOption& Option : Options)
        {
            Option.Value = 0;
        }
        if (BenchStates.IsValidIndex(Index) && BenchStates[Index].Option >= 0)
        {
            Options[BenchStates[Index].Option].Value = BenchStates[Index].Value;
        }
        Apply();
    };
    BenchClock += DeltaSeconds;
    if (BenchIndex < 0)
    {
        if (BenchClock < BenchWarmup)
        {
            return;
        }
        BenchIndex = 0;
        BenchClock = 0.0;
        BenchLines.Add(TEXT("state\tframe ms\tGPU ms\tframes"));
        SetState(0);
        return;
    }
    if (BenchIndex >= BenchStates.Num())
    {
        return;
    }
    if (BenchClock >= 1.0) // the first second of a state settles (targets, history)
    {
        BenchFrameMs += DeltaSeconds * 1000.0;
        BenchGpuMs += GpuFrameMs();
        ++BenchFrames;
    }
    if (BenchClock < BenchSeconds)
    {
        return;
    }
    const FBenchState& State = BenchStates[BenchIndex];
    const FString Name = State.Option < 0 ? FString(TEXT("all off")) :
        FString::Printf(TEXT("%s=%s"), Options[State.Option].Key, Options[State.Option].Values[State.Value]);
    const FString Line = FString::Printf(TEXT("%s\t%.3f\t%.3f\t%d"), *Name, BenchFrames ? BenchFrameMs / BenchFrames : 0.0,
        BenchFrames ? BenchGpuMs / BenchFrames : 0.0, BenchFrames);
    BenchLines.Add(Line);
    BenchGpu.Add(BenchFrames ? BenchGpuMs / BenchFrames : 0.0);
    UE_LOG(LogSaGraphics, Display, TEXT("Unreal graphics bench: %s"), *Line);
    BenchFrameMs = BenchGpuMs = 0.0;
    BenchFrames = 0;
    BenchClock = 0.0;
    ++BenchIndex;
    SetState(BenchIndex); // past the last state: everything off again
    if (BenchIndex >= BenchStates.Num())
    {
        // The summary: each value's GPU time against the mean of the "all off" states around
        // it, averaged over the rounds, with the smallest and largest of the rounds.
        BenchLines.Add(TEXT(""));
        BenchLines.Add(TEXT("value\tmean delta GPU ms\tmin\tmax\trounds"));
        TMap<FString, TArray<double>> Deltas;
        TArray<FString> Order;
        for (int32 Index = 1; Index + 1 < BenchStates.Num(); ++Index)
        {
            const FBenchState& Each = BenchStates[Index];
            if (Each.Option < 0)
            {
                continue;
            }
            const FString Key = FString::Printf(TEXT("%s=%s"), Options[Each.Option].Key, Options[Each.Option].Values[Each.Value]);
            if (!Deltas.Contains(Key))
            {
                Order.Add(Key);
            }
            Deltas.FindOrAdd(Key).Add(BenchGpu[Index] - 0.5 * (BenchGpu[Index - 1] + BenchGpu[Index + 1]));
        }
        for (const FString& Key : Order)
        {
            const TArray<double>& Values = Deltas[Key];
            double Sum = 0.0, Min = Values[0], Max = Values[0];
            for (const double Value : Values)
            {
                Sum += Value;
                Min = FMath::Min(Min, Value);
                Max = FMath::Max(Max, Value);
            }
            const FString Summary = FString::Printf(TEXT("%s\t%+.3f\t%+.3f\t%+.3f\t%d"), *Key, Sum / Values.Num(), Min, Max, Values.Num());
            BenchLines.Add(Summary);
            UE_LOG(LogSaGraphics, Display, TEXT("Unreal graphics bench summary: %s"), *Summary);
        }
        const FString Path = FPaths::ProjectSavedDir() / TEXT("SaGfxBench.txt");
        FFileHelper::SaveStringToFile(FString::Join(BenchLines, TEXT("\n")) + TEXT("\n"), *Path);
        UE_LOG(LogSaGraphics, Display, TEXT("Unreal graphics bench: done, %s."), *Path);
    }
}

void FSaGraphicsOptions::Draw(UCanvas* Canvas) const
{
    if (!bOpen || !Canvas || !GEngine)
    {
        return;
    }
    // A plain panel like the -SaFps one: the engine's large font at its own size, scaled by
    // whole steps with the screen height.
    UFont* Font = GEngine->GetLargeFont();
    const float Scale = FMath::Max(1.f, FMath::FloorToFloat(Canvas->ClipY / 1080.f));
    const FString Title = FString::Printf(TEXT("Unreal graphics (not in the original)   %s"), *LiveText);
    const FString Help = TEXT("Up/Down choose   Left/Right/Enter change   F10 close   cost: GPU ms, measured");
    float LabelWidth = 0, ValueWidth = 0, LineHeight = 0, Width = 0, Height = 0;
    for (const FOption& Option : Options)
    {
        Canvas->StrLen(Font, Option.Label, Width, Height);
        LabelWidth = FMath::Max(LabelWidth, Width);
        for (const TCHAR* Value : Option.Values)
        {
            Canvas->StrLen(Font, Value, Width, Height);
            ValueWidth = FMath::Max(ValueWidth, Width);
        }
        LineHeight = FMath::Max(LineHeight, Height);
    }
    float TitleWidth = 0, HelpWidth = 0;
    Canvas->StrLen(Font, Title, TitleWidth, Height);
    Canvas->StrLen(Font, Help, HelpWidth, Height);
    const float Gap = 24.f;
    const float CostWidth = 120.f;
    const float Pad = 12.f * Scale;
    const float Row = (LineHeight + 4.f) * Scale;
    const float PanelWidth = FMath::Max3(TitleWidth, HelpWidth, 20.f + LabelWidth + Gap + ValueWidth + Gap + CostWidth) * Scale + Pad * 2;
    const float PanelHeight = Row * (Options.Num() + 3) + Pad * 2;
    const FVector2D Origin(16.f * Scale, Canvas->ClipY * 0.12f);
    FCanvasTileItem Box(Origin, FVector2D(PanelWidth, PanelHeight), FLinearColor(0.f, 0.f, 0.f, 0.7f));
    Box.BlendMode = SE_BLEND_Translucent;
    Canvas->DrawItem(Box);
    const auto Text = [&](const FString& String, float X, float Y, const FLinearColor& Colour)
    {
        FCanvasTextItem Item(FVector2D(X, Y), FText::FromString(String), Font, Colour);
        Item.Scale = FVector2D(Scale, Scale);
        Item.EnableShadow(FLinearColor(0.f, 0.f, 0.f, 0.8f), FVector2D(Scale, Scale));
        Canvas->DrawItem(Item);
    };
    float Y = Origin.Y + Pad;
    const float X = Origin.X + Pad;
    Text(Title, X, Y, FLinearColor(1.f, 0.85f, 0.4f));
    Y += Row * 1.5f;
    for (int32 Index = 0; Index < Options.Num(); ++Index)
    {
        const FOption& Option = Options[Index];
        const bool bSelected = Index == Selected;
        const FLinearColor Colour = bSelected ? FLinearColor(1.f, 1.f, 1.f) : FLinearColor(0.7f, 0.75f, 0.8f);
        if (bSelected)
        {
            Text(TEXT(">"), X, Y, Colour);
        }
        Text(Option.Label, X + 20.f * Scale, Y, Colour);
        Text(Option.Values[Option.Value], X + (20.f + LabelWidth + Gap) * Scale, Y,
            Option.Value != 0 ? FLinearColor(0.5f, 1.f, 0.5f) : Colour);
        if (Option.Costs.IsValidIndex(Option.Value) && *Option.Costs[Option.Value])
        {
            Text(Option.Costs[Option.Value], X + (20.f + LabelWidth + Gap + ValueWidth + Gap) * Scale, Y, Colour);
        }
        Y += Row;
    }
    Y += Row * 0.5f;
    Text(Help, X, Y, FLinearColor(0.6f, 0.6f, 0.6f));
}
