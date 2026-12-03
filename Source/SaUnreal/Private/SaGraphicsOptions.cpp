#include "SaGraphicsOptions.h"
#include "SaGraphicsSettings.h"
#include "SaScenarioSequence.h"
#include "SaSunLight.h"
#include "SaUserFiles.h"

#include "Engine/Engine.h"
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
#include "Modules/ModuleManager.h"
#include "Performance/LatencyMarkerModule.h"
#include "Performance/MaxTickRateHandlerModule.h"
#include "RHI.h"
#include "UObject/Class.h"
#include "UObject/UnrealType.h"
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
    // ADR 0171: the vendor's frame pacing (NVIDIA Reflex).
    LowLatency,
    OptionCount
};
// The graphics settings' ids of the options above (GraphicsSettingsCatalog.cpp).
const TCHAR* const OptionIds[OptionCount] = {TEXT("aa"), TEXT("bloom"), TEXT("lensflares"), TEXT("motionblur"), TEXT("sharpen"),
    TEXT("tonecurve"), TEXT("vivid"), TEXT("vignette"), TEXT("filmgrain"), TEXT("fringe"), TEXT("scale"), TEXT("upscaler"),
    TEXT("framegen"), TEXT("framelimit"), TEXT("vsync"), TEXT("lowlatency")};
// The "light" option's "Sun RT" value (GraphicsSettingsCatalog.cpp; the option itself is a restart
// option the sun host reads, SaSunLight.h).
constexpr int32 LightSunRayTraced = 2;
// The "reflections" value "RT" (GraphicsSettingsCatalog.cpp, ADR 0184).
constexpr int32 ReflectionsRayTraced = 1;
// The "localshadows" value "RT" (GraphicsSettingsCatalog.cpp, ADR 0197).
constexpr int32 LocalShadowsRayTraced = 1;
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
// "Auto" below 100 % with an anti-aliasing that has no upscale of its own (SMAA, Off, the game
// menu's): TSR instead of the spatial upscale (docs/adr/0153-render-scale.ru.md).
constexpr bool bAutoUpscalerIsTsr = true;

// r.AntiAliasingMethod (EAntiAliasingMethod) of each "aa" value, sa::gfx::AntiAliasing's order.
// DLAA is the DLSS plugin replacing the temporal pass, so it needs a temporal method (TSR) under it.
// The game menu's is chosen by MenuAntialiasing: SMAA with a level, none without.
constexpr float AntiAliasingMethods[] = {4.f, 4.f, 2.f, 5.f, 0.f, 0.f};
static_assert(UE_ARRAY_COUNT(AntiAliasingMethods) == sa::gfx::kAaGameMenu + 1, "one method per aa value");
constexpr float AaNone = 0.f;
constexpr float AaTaa = 2.f;
constexpr float AaTsr = 4.f;
constexpr float AaSmaa = 5.f;
bool IsTemporalMethod(float Method)
{
    return Method == AaTaa || Method == AaTsr;
}

// A vendor upscaler and frame generation plugin a developer installs locally
// (docs/notes/upscalers.ru.md): none may be in the repository or the package, their licences are
// not GPL-compatible. The port only sets their console variables, which exist while the plugin
// is loaded, so nothing is compiled against them.
struct FVendorPlugin
{
    const TCHAR* UpscalerVariable;
    const TCHAR* FrameGenerationVariable;
    const TCHAR* LatencyVariable; // the latency reduction its frame generation requires
    const TCHAR* NativeVariable;  // its anti-aliasing at 100 % (DLAA), where the plugin has a switch for it
};
// The names: XeSS and FSR from their vendors' documentation (GameTechDev/XeSSUnrealPlugin
// README, gpuopen.com/learn/ue-fsr); DLSS, DLSS-G, Reflex and DLAA from NVIDIA's forum, not
// confirmed by a primary document. Start() logs which of them exist in a run.
constexpr FVendorPlugin VendorPlugins[] = {
    {TEXT("r.NGX.DLSS.Enable"), TEXT("r.Streamline.DLSSG.Enable"), TEXT("t.Streamline.Reflex.Enable"), TEXT("r.NGX.DLAA.Enable")},
    {TEXT("r.FidelityFX.FSR.Enabled"), TEXT("r.FidelityFX.FI.Enabled"), nullptr, nullptr},
    {TEXT("r.XeSS.Enabled"), TEXT("r.XeFG.Enabled"), TEXT("r.XeLL.Enabled"), nullptr},
};
constexpr int32 VendorDlss = 0;

bool HasConsoleVariable(const TCHAR* Name)
{
    return Name && IConsoleManager::Get().FindConsoleVariable(Name) != nullptr;
}

// DLAA runs here: NVIDIA's DLSS plugin is installed (its console variable exists) and says the
// card runs it. The plugin is never compiled against (its licence, docs/notes/upscalers.ru.md), so
// its UDLSSLibrary::IsDLSSSupported is called through reflection; a plugin without that class is
// asked nothing and the card decides: NVIDIA and "RTX" in the adapter's name. Asked once per
// process, after the RHI and the plugin's modules are up (FSaGraphicsOptions::Start).
bool DlssSupported(FString* How = nullptr)
{
    static TOptional<bool> Cached;
    static FString Reason;
    if (!Cached.IsSet())
    {
        bool bSupported = false;
        if (!HasConsoleVariable(VendorPlugins[VendorDlss].UpscalerVariable))
        {
            Reason = TEXT("the DLSS plugin is not installed");
        }
        else if (UClass* Library = FindObject<UClass>(nullptr, TEXT("/Script/DLSSBlueprint.DLSSLibrary")))
        {
            UFunction* Function = Library->FindFunctionByName(TEXT("IsDLSSSupported"));
            const FBoolProperty* Result = Function ? CastField<FBoolProperty>(Function->GetReturnProperty()) : nullptr;
            if (Result)
            {
                uint8* Parameters = static_cast<uint8*>(FMemory_Alloca(FMath::Max<int32>(Function->ParmsSize, 1)));
                FMemory::Memzero(Parameters, Function->ParmsSize);
                Library->GetDefaultObject()->ProcessEvent(Function, Parameters);
                bSupported = Result->GetPropertyValue_InContainer(Parameters);
                Reason = bSupported ? TEXT("the DLSS plugin says the card runs it") : TEXT("the DLSS plugin says this card or driver cannot run it");
            }
            else
            {
                Reason = TEXT("the DLSS plugin has no IsDLSSSupported");
            }
        }
        else
        {
            bSupported = GRHIVendorId == 0x10DE && GRHIAdapterName.Contains(TEXT("RTX"));
            Reason = FString::Printf(TEXT("the DLSS plugin has no blueprint library; adapter %s"), *GRHIAdapterName);
        }
        Cached = bSupported;
    }
    if (How)
    {
        *How = Reason;
    }
    return Cached.GetValue();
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

FSaFrameLimiter& SaFrameLimiter()
{
    static FSaFrameLimiter Limiter;
    return Limiter;
}

// ADR 0171: the frame pacing handlers of vendor plugins (NVIDIA Reflex, Unreal's own plugin
// Engine/Plugins/Runtime/Nvidia/Reflex): every IMaxTickRateHandlerModule but the port's limiter.
// The engine asks them in registration order and the first that handles the frame waits; Reflex
// registers at its module's start, before the port's limiter, so while it is enabled it paces
// the frames (NvAPI_D3D_Sleep, with the frame limit as its minimum interval) and the port's
// limiter only paces when it is off.
TArray<IMaxTickRateHandlerModule*> VendorTickRateHandlers()
{
    TArray<IMaxTickRateHandlerModule*> Handlers = IModularFeatures::Get().GetModularFeatureImplementations<IMaxTickRateHandlerModule>(
        IMaxTickRateHandlerModule::GetModularFeatureName());
    Handlers.Remove(&SaFrameLimiter());
    return Handlers;
}

bool VendorLowLatencyAvailable()
{
    for (IMaxTickRateHandlerModule* Handler : VendorTickRateHandlers())
    {
        if (Handler->GetAvailable())
        {
            return true;
        }
    }
    return false;
}
}

void FSaGraphicsOptions::Start(UWorld* World, const FString& UserFilesDirectory)
{
    // The options and their values are the graphics settings' (SaGraphicsSettings.h,
    // GraphicsSettingsCatalog.cpp); the indices below are the enum's. Costs are on the values.
    Options.SetNum(OptionCount);
    for (int32 Index = 0; Index < OptionCount; ++Index)
    {
        FOption& Option = Options[Index];
        Option.Key = OptionIds[Index];
        const sa::gfx::Setting* Setting = SaGraphicsSettings::Registry().Find(TCHAR_TO_UTF8(OptionIds[Index]));
        checkf(Setting, TEXT("graphics option %s is not registered"), OptionIds[Index]);
        for (const sa::gfx::Value& Value : Setting->values)
        {
            Option.Values.Add(UTF8_TO_TCHAR(Value.name.c_str()));
        }
    }

    FString Vendors;
    for (const FVendorPlugin& Plugin : VendorPlugins)
    {
        for (const TCHAR* Name : {Plugin.UpscalerVariable, Plugin.FrameGenerationVariable, Plugin.LatencyVariable, Plugin.NativeVariable})
        {
            if (HasConsoleVariable(Name))
            {
                Vendors += FString(TEXT(" ")) + Name;
            }
        }
    }
    UE_LOG(LogSaGraphics, Display, TEXT("Unreal graphics: vendor plugin variables:%s."), Vendors.IsEmpty() ? TEXT(" none") : *Vendors);

    // ADR 0209: the modern anti-aliasing is DLAA where it runs, else TSR; a profile that names
    // its own keeps it. Decided once per process: the plugin and the card do not change.
    static bool bDefaultChosen = false;
    if (!bDefaultChosen)
    {
        bDefaultChosen = true;
        FString How;
        const bool bDlaa = DlssSupported(&How);
        const int32 Default = sa::gfx::ChooseModernAa(bDlaa);
        SaGraphicsSettings::SetModernDefault(TEXT("aa"), Default);
        UE_LOG(LogSaGraphics, Display, TEXT("Unreal graphics: the modern anti-aliasing default is %s (%s)."),
            *Options[AntiAliasing].Values[Default], *How);
    }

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
    static bool bLimiterRegistered = false;
    if (!bLimiterRegistered)
    {
        // Unreal's Reflex plugin (SaUnreal.uproject); a package whose project file predates it
        // has the module linked but not started. Started here, before the port's limiter, so
        // that it comes first among the frame pacing handlers.
        if (!FModuleManager::Get().IsModuleLoaded(TEXT("Reflex")) && FModuleManager::Get().ModuleExists(TEXT("Reflex")))
        {
            FModuleManager::Get().LoadModule(TEXT("Reflex"));
        }
        IModularFeatures::Get().RegisterModularFeature(IMaxTickRateHandlerModule::GetModularFeatureName(), &SaFrameLimiter());
        bLimiterRegistered = true;
        UE_LOG(LogSaGraphics, Display, TEXT("Unreal graphics: low latency (Reflex) %s; %d vendor frame pacing handler(s)."),
            VendorLowLatencyAvailable() ? TEXT("available") : TEXT("not available on this GPU/driver/RHI"), VendorTickRateHandlers().Num());
    }
    // -SaGfxMenu: the screen opens on the first frame with a player.
    // -SaGfxMenuAt=<seconds>: that much later, once the scene is there (the screen pauses the game).
    bOpenAtStart = FParse::Param(SaCommandLine(), TEXT("SaGfxMenu"));
    FParse::Value(SaCommandLine(), TEXT("SaGfxMenuAt="), OpenAtSeconds);
    FString Keys;
    if (FParse::Value(SaCommandLine(), TEXT("SaGfxKeys="), Keys, false))
    {
        Keys.ParseIntoArray(ScriptKeys, TEXT(","));
    }
    Apply();

    BenchStates.Reset();
    BenchIndex = -1;
    if (FParse::Param(SaCommandLine(), TEXT("SaGfxBench")) || FParse::Value(SaCommandLine(), TEXT("SaGfxBench="), BenchSeconds))
    {
        FParse::Value(SaCommandLine(), TEXT("SaGfxBenchWarmup="), BenchWarmup);
        BenchSeconds = FMath::Max(BenchSeconds, 2.0);
        SaGraphicsSettings::SetSaving(false);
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
    // At the game's override level; a command line (or -ini: [ConsoleVariables]) still wins.
    SaNoteConsoleVariable(Variable);
    Variable->Set(bSet ? Value : *Original, ECVF_SetByGameOverride);
}

bool FSaGraphicsOptions::IsAvailable(int32 Option, int32 Value) const
{
    if (Option == AntiAliasing && Value == sa::gfx::kAaDlaa)
    {
        return DlssSupported();
    }
    if (Option == Upscaler && Value >= UpscalerDlss)
    {
        return HasConsoleVariable(VendorPlugins[Value - UpscalerDlss].UpscalerVariable);
    }
    if (Option == FrameGeneration && Value > FrameGenerationOff)
    {
        return HasConsoleVariable(VendorPlugins[Value - FrameGenerationDlss].FrameGenerationVariable);
    }
    if (Option == LowLatency && Value > 0)
    {
        return VendorLowLatencyAvailable();
    }
    return true;
}

void FSaGraphicsOptions::SetMenuAntialiasing(bool bOn)
{
    if (bMenuAntialiasing == bOn)
    {
        return;
    }
    bMenuAntialiasing = bOn;
    // Before Start the options are not read yet; Start applies them with this value.
    if (Options.Num() == OptionCount && Options[AntiAliasing].Value == sa::gfx::kAaGameMenu)
    {
        ApplyValues();
    }
}

void FSaGraphicsOptions::Apply()
{
    const sa::gfx::Profile& Profile = SaGraphicsSettings::Profile();
    for (FOption& Option : Options)
    {
        Option.Value = FMath::Max(0, Profile.Value(TCHAR_TO_UTF8(*Option.Key)));
    }
    ApplyValues();
}

void FSaGraphicsOptions::ApplyValues()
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

    // r.AntiAliasingMethod (docs/adr/0159-deferred-only.ru.md): always set, the renderer is
    // deferred and has no MSAA, so no value means "the project's". The engine upscales temporally
    // only after a temporal method (TAA 2 with r.TemporalAA.Upsampling, TSR 4) and spatially
    // otherwise (SceneRendering.cpp, "Automatic screen percentage fallback"); a vendor plugin's
    // upscaler (DLSS, FSR, XeSS, and DLAA, which is DLSS at the output resolution) replaces the
    // temporal pass, so it needs one too.
    int32 Aa = Options[AntiAliasing].Value;
    if (!IsAvailable(AntiAliasing, Aa))
    {
        UE_LOG(LogSaGraphics, Warning, TEXT("Unreal graphics: anti-aliasing %s needs NVIDIA's plugin and an RTX card (docs/notes/upscalers.ru.md); TSR instead."),
            *Options[AntiAliasing].Values[Aa]);
        Aa = sa::gfx::kAaTsr;
    }
    float AaMethod = Aa == sa::gfx::kAaGameMenu ? (bMenuAntialiasing ? AaSmaa : AaNone) : AntiAliasingMethods[Aa];
    int32 Upscale = Options[Upscaler].Value;
    if (!IsAvailable(Upscaler, Upscale))
    {
        UE_LOG(LogSaGraphics, Warning, TEXT("Unreal graphics: upscaler %s is not installed (docs/notes/upscalers.ru.md); Auto instead."),
            *Options[Upscaler].Values[Upscale]);
        Upscale = UpscalerAuto;
    }
    const bool bScaled = Scale != 0;
    // The vendor plugin that draws this frame: the upscaler's own choice, else DLAA's DLSS.
    int32 VendorUpscaler = Upscale >= UpscalerDlss ? Upscale - UpscalerDlss : -1;
    bool bSpatial = false;
    if (Upscale == UpscalerTsr || VendorUpscaler >= 0)
    {
        AaMethod = AaTsr;
    }
    else if (Upscale == UpscalerSpatial)
    {
        // TSR (and DLAA's plugin) always upscale temporally; a spatial upscale keeps TAA under it.
        bSpatial = bScaled;
        AaMethod = AaMethod == AaTsr ? AaTaa : AaMethod;
    }
    else
    {
        VendorUpscaler = Aa == sa::gfx::kAaDlaa ? VendorDlss : -1;
        if (bScaled && bAutoUpscalerIsTsr && !IsTemporalMethod(AaMethod))
        {
            AaMethod = AaTsr;
        }
    }
    ApplyConsoleVariable(TEXT("r.AntiAliasingMethod"), true, AaMethod);
    // ADR 0209: TSR keeps its history at the output resolution instead of the engine's 200 %
    // (2.5 ms of TSR at 2560x1440 on an RTX 5070); the wires keep their pixel through wire AA
    // (ADR 0203). -SaTsrHistory200 keeps the engine's history.
    ApplyConsoleVariable(TEXT("r.TSR.History.ScreenPercentage"), !SaRunParam(TEXT("SaTsrHistory200")), 100.f);
    ApplyConsoleVariable(TEXT("r.TemporalAA.Upsampling"), bSpatial, 0.f);
    int32 Generation = Options[FrameGeneration].Value;
    if (!IsAvailable(FrameGeneration, Generation))
    {
        UE_LOG(LogSaGraphics, Warning, TEXT("Unreal graphics: frame generation %s is not installed (docs/notes/upscalers.ru.md); off."),
            *Options[FrameGeneration].Values[Generation]);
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
            ApplyConsoleVariable(Plugin.UpscalerVariable, true, VendorUpscaler == Vendor ? 1.f : 0.f);
        }
        if (HasConsoleVariable(Plugin.NativeVariable))
        {
            // Its anti-aliasing mode at 100 % (DLAA), where the plugin keeps a switch for it.
            ApplyConsoleVariable(Plugin.NativeVariable, true, VendorUpscaler == Vendor && !bScaled ? 1.f : 0.f);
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
    {
        // ADR 0171: as UReflexBlueprintLibrary::SetReflexMode does (flags: 1 low latency, 2 boost),
        // to the vendor handlers only, and the vendor's latency markers on with it.
        const int32 Mode = IsAvailable(LowLatency, Options[LowLatency].Value) ? Options[LowLatency].Value : 0;
        for (IMaxTickRateHandlerModule* Handler : VendorTickRateHandlers())
        {
            Handler->SetEnabled(Mode != 0);
            Handler->SetFlags(Mode == 0 ? 0u : Mode == 1 ? 1u : 3u);
        }
        if (Mode != 0)
        {
            for (ILatencyMarkerModule* Markers : IModularFeatures::Get().GetModularFeatureImplementations<ILatencyMarkerModule>(
                     ILatencyMarkerModule::GetModularFeatureName()))
            {
                Markers->SetEnabled(true);
            }
        }
    }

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
        Summary += FString::Printf(TEXT(" %s=%s"), *Option.Key, *Option.Values[Option.Value]);
    }
    UE_LOG(LogSaGraphics, Display, TEXT("Unreal graphics:%s"), *Summary);
}

FSaGraphicsOptions::FSaGraphicsOptions() = default;

FSaGraphicsOptions::~FSaGraphicsOptions() = default;

bool FSaGraphicsOptions::IsModern() const
{
    return SaGraphicsSettings::Profile().GetMode() == sa::gfx::Mode::Modern;
}

void FSaGraphicsOptions::SetMode(sa::gfx::Mode Mode, const TCHAR* Why)
{
    sa::gfx::Profile& Profile = SaGraphicsSettings::Profile();
    Profile.SetMode(Mode);
    UE_LOG(LogSaGraphics, Display, TEXT("Graphics settings: mode %s (%s)."), Mode == sa::gfx::Mode::Original ? TEXT("original") : TEXT("modern"), Why);
    ProfileApplied(Why);
}

void FSaGraphicsOptions::ProfileApplied(const TCHAR* Why)
{
    // The game menu's Graphics tab (or the classic menu's mode entry) changed the player's
    // profile: apply the live options and save it.
    sa::gfx::Profile& Live = SaGraphicsSettings::Profile();
    Apply();
    SaGraphicsSettings::Save();
    FString Pending;
    for (const std::string& Id : Live.PendingRestart(SaGraphicsSettings::RunningProfile()))
    {
        Pending += FString(Pending.IsEmpty() ? TEXT(" ") : TEXT(", ")) + UTF8_TO_TCHAR(Id.c_str());
    }
    UE_LOG(LogSaGraphics, Display, TEXT("Graphics settings: applied (%s), %s%s%s."), Why, *SaGraphicsSettings::Describe(Live),
        Pending.IsEmpty() ? TEXT("") : TEXT("; after a restart:"), *Pending);
}

bool FSaGraphicsOptions::IsValueAvailable(const sa::gfx::Setting& Setting, int32 Value) const
{
    // ADR 0180: the sun with ray-traced shadows ("light" value "Sun RT") only where the run can
    // trace rays; a saved "Sun RT" elsewhere falls back to the cascades (SaBootstrapSunLight.cpp).
    if (Setting.id == "light" && Value == LightSunRayTraced)
    {
        return SaSunLight::RayTracingAvailable();
    }
    // ADR 0184: ray-traced reflections the same way; their need of the sun is the registry's
    // (sa::gfx::ValueNeedsMet), checked by the screen against the edited profile.
    if (Setting.id == "reflections" && Value == ReflectionsRayTraced)
    {
        return SaSunLight::RayTracingAvailable();
    }
    // ADR 0196: ray-traced GI and AO the same way (their "RT" is value 1 too).
    if ((Setting.id == "gi" || Setting.id == "ao") && Value == ReflectionsRayTraced)
    {
        return SaSunLight::RayTracingAvailable();
    }
    // ADR 0197: ray-traced shadows of local lights ("localshadows" value "RT") the same way.
    if (Setting.id == "localshadows" && Value == LocalShadowsRayTraced)
    {
        return SaSunLight::RayTracingAvailable();
    }
    for (int32 Index = 0; Index < Options.Num(); ++Index)
    {
        if (Options[Index].Key.Equals(UTF8_TO_TCHAR(Setting.id.c_str())))
        {
            return IsAvailable(Index, Value);
        }
    }
    return true;
}

void FSaGraphicsOptions::OpenScreen(APlayerController* Player, const TCHAR* Why)
{
    // The modern graphics screen is the game menu's Graphics tab (ADR 0166).
    if (OpenGameMenu)
    {
        OpenGameMenu(Why);
        return;
    }
    static bool bLogged = false;
    if (!bLogged)
    {
        bLogged = true;
        UE_LOG(LogSaGraphics, Display, TEXT("Graphics screen: it is the game menu's Graphics tab, which -SaClassicMenu turns off (%s)."), Why);
    }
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
    RunSeconds += DeltaSeconds;
    if (bOpenAtStart && RunSeconds >= OpenAtSeconds)
    {
        bOpenAtStart = false;
        OpenScreen(Player, TEXT("-SaGfxMenu"));
        // -SaGfxKeys=: the screen's keys, pressed in the game menu's Graphics tab.
        if (!ScriptKeys.IsEmpty() && GameMenuKeys)
        {
            TArray<FString> Keys;
            for (const FString& Key : ScriptKeys)
            {
                Keys.Add(Key.Equals(TEXT("next"), ESearchCase::IgnoreCase) ? FString(TEXT("pagedown"))
                    : Key.Equals(TEXT("prev"), ESearchCase::IgnoreCase) ? FString(TEXT("pageup")) : Key);
            }
            GameMenuKeys(FString::Join(Keys, TEXT(",")));
            ScriptKeys.Reset();
        }
        return;
    }
    if (Player->WasInputKeyJustPressed(EKeys::F10))
    {
        OpenScreen(Player, TEXT("F10"));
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
        ApplyValues();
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
        FString::Printf(TEXT("%s=%s"), *Options[State.Option].Key, *Options[State.Option].Values[State.Value]);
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
            const FString Key = FString::Printf(TEXT("%s=%s"), *Options[Each.Option].Key, *Options[Each.Option].Values[Each.Value]);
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
