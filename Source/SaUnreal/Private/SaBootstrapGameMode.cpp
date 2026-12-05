#include "SaBootstrapGameMode.h"
#include "SaRuntimeTexture.h"
#include "SaScenarioSequence.h"
#include "SaProfile.h"
#include "SaProfileSystems.h"
#include "SaHitchMark.h"
#include "SaInputLatency.h"
#include "SaShaderWarmup.h"
#include "MapData.h"
#include "SaScriptEntities.h"
#include "Async/Async.h"
#include "Async/ParallelFor.h"

#include "Engine/PostProcessVolume.h"

#include <algorithm>

#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerInput.h"
#include "Components/PoseableMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "GameFramework/GameUserSettings.h"
#include "EngineUtils.h"
#include "SceneView.h"
#include "Engine/LocalPlayer.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpectatorPawn.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Logging/LogMacros.h"
#include "Materials/MaterialParameterCollection.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "EntityLighting.h"
#include "AnimBlendClump.h"
#include "AnimManagerMoveAnims.h"
#include "MenuSettings.h"
#include "Gamma.h"
#include "ObjectData.h"
#include "FirstPersonCamera.h"
#include "HAL/IConsoleManager.h"
#include "SaGraphicsOptions.h"
#include "SaDebugMenu.h"
#include "SaLoadingWarmup.h"
#include "SaUserFiles.h"
#include "ProceduralMeshComponent.h"

#include <array>
#include "SaClothesContent.h"
#include "SaControls.h"
#include "SaVehicle.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/Texture2D.h"
#include "TextureResource.h"
#include "PedClimb.h"
#include "PedFall.h"
#include "PedJump.h"
#include "Misc/FileHelper.h"
#include "CameraCollision.h"
#include "FollowCamera.h"
#include "WeaponFire.h"
#include "SaGltfAnimations.h"
#include "SaWorldBatch.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UnrealClient.h"
#include "SaHud.h"
#include "Hud.h"
#include "SaVehicle.h"
#include "SaInterface.h"
#include "Kismet/GameplayStatics.h"
#include "RemoveBodyPart.h"
#include "SaRenderOnly.h"
#include "SaReflections.h"
#include "SaLocalShadows.h"
#include "SaSunLight.h"
#include "SaWireAA.h"

#include <cmath>
#include <string_view>

void SaStartBreakModelScan(const FString& ContentRoot); // SaBootstrapBreakObjects.cpp

DEFINE_LOG_CATEGORY_STATIC(LogSaBootstrap, Log, All);

namespace {

// Scene scripts tag one actor with the GTA position (metres) of the level origin.
constexpr TCHAR OriginTag[] = TEXT("SaGtaOrigin=");

FLinearColor GameBytes(float Red, float Green, float Blue, float Alpha = 255.f)
{
    // Game bytes as 0..1, without colour-space conversion: materials work in byte space.
    return FLinearColor(Red / 255.f, Green / 255.f, Blue / 255.f, Alpha / 255.f);
}

}

ASaBootstrapGameMode::ASaBootstrapGameMode()
{
    PrimaryActorTick.bCanEverTick = true;
    DefaultPawnClass = ASpectatorPawn::StaticClass();
    HUDClass = ASaHud::StaticClass();
}

FString ASaBootstrapGameMode::UserFilesDirectory()
{
    // The port's own "SA-Unreal User Files" (SaUserFiles.h): the original's files are only read.
    return SaUserFiles::Directory();
}

void ASaBootstrapGameMode::ApplyBrightness()
{
    // CGamma::SetGamma (0x747200): m_PrefsBrightness becomes the exponent of the display's
    // gamma ramp (sa::GammaRamp), applied to the final picture (docs/notes/brightness.ru.md).
    // M_GtaDisplayDecode reads it as the scalar BrightnessExponent.
    // IDirect3DDevice9::SetGammaRamp changes the display only in exclusive fullscreen: in a window
    // (the reference installation runs borderless) the executable's brightness does nothing and the
    // picture keeps the identity ramp (docs/notes/point-lights.ru.md, "Яркость кадра"). The port's
    // window counts the same way: only Unreal's exclusive fullscreen applies the ramp.
    // -SaBrightnessInWindow applies it in any window (a deviation, the port's earlier behaviour).
    UMaterialInstanceDynamic* Instance = Cast<UMaterialInstanceDynamic>(DisplayDecode);
    const bool bRampInWindow = SaRunParam(TEXT("SaBrightnessInWindow"));
    // The window mode the game runs in: -windowed, else the user settings' (DefaultGameUserSettings:
    // windowed fullscreen, a borderless window). An off-screen run's SWindow reports fullscreen,
    // so the window itself is not asked.
    bool bExclusive = false;
    if (!FParse::Param(SaCommandLine(), TEXT("windowed")) && GEngine && GEngine->GetGameUserSettings())
    {
        bExclusive = GEngine->GetGameUserSettings()->GetFullscreenMode() == EWindowMode::Fullscreen;
    }
    const int32 Ramp = (bExclusive || bRampInWindow) ? 1 : 0;
    if (!Instance || (AppliedBrightness == MenuSettings.brightness && AppliedBrightnessRamp == Ramp))
    {
        return;
    }
    AppliedBrightness = MenuSettings.brightness;
    AppliedBrightnessRamp = Ramp;
    const float Exponent = Ramp ? sa::GammaExponent(MenuSettings.brightness) : 1.0f;
    float Current = 0.f;
    if (Instance->GetScalarParameterValue(FName(TEXT("BrightnessExponent")), Current))
    {
        Instance->SetScalarParameterValue(TEXT("BrightnessExponent"), Exponent);
        UE_LOG(LogSaBootstrap, Display, TEXT("Brightness %d: gamma exponent %.4f (%s)."), MenuSettings.brightness, Exponent,
            Ramp ? (bExclusive ? TEXT("exclusive fullscreen") : TEXT("-SaBrightnessInWindow")) : TEXT("a window: no gamma ramp, as D3D9 in a window"));
    }
    else
    {
        static TSaPerRun<bool> bLogged;
        if (!bLogged)
        {
            bLogged = true;
            UE_LOG(LogSaBootstrap, Warning, TEXT("M_GtaDisplayDecode has no BrightnessExponent: brightness %d (gamma exponent %.4f) is not applied."),
                MenuSettings.brightness, Exponent);
        }
    }
}

void ASaBootstrapGameMode::LoadMenuSettings()
{
    FString& Path = MenuSettingsPath;
    if (!FParse::Value(SaCommandLine(), TEXT("SaSettings="), Path))
    {
        // Deviation: the port's settings are sa_unreal.set (gta_sa.set's format) in its own folder.
        Path = SaUserFiles::SettingsFile();
    }
    TArray<uint8>& Bytes = MenuSettingsFile;
    std::string Error;
    const bool bRead = FFileHelper::LoadFileToArray(Bytes, *Path, FILEREAD_Silent);
    if (!bRead)
    {
        UE_LOG(LogSaBootstrap, Display, TEXT("Settings: %s not found; the game's defaults apply."), *Path);
    }
    // CControllerConfigManager::LoadSettings runs inside CMenuManager::LoadSettings before the
    // menu's markers are checked (0x57C990): a file whose markers are wrong keeps its key table.
    LoadControls();
    if (bRead && !sa::LoadMenuSettings(std::span<const std::uint8_t>(Bytes.GetData(), Bytes.Num()), MenuSettings, &Error))
    {
        UE_LOG(LogSaBootstrap, Warning, TEXT("Settings: %s: %hs; the game's defaults apply."), *Path, Error.c_str());
        Bytes.Reset();
    }
    LoadSettingsIni();
    // Checks: -SaFxQuality=<0..3> sets the menu's effects quality for this run (not saved), as
    // FrameCapture's fx= sets Fx_c::m_fxQuality in the original.
    if (int32 Fx = -1; FParse::Value(SaCommandLine(), TEXT("SaFxQuality="), Fx) && Fx >= 0 && Fx <= 3)
    {
        MenuSettings.fxQuality = Fx;
        UE_LOG(LogSaBootstrap, Display, TEXT("Settings: effects quality %d from -SaFxQuality."), Fx);
    }
    ApplyAntialiasing();
    ApplyAnisotropy();
    ApplyBrightness();
    UE_LOG(LogSaBootstrap, Display,
        TEXT("Settings: mouse %.7f, invert %s, draw distance %.3f, antialiasing %d, widescreen %d."),
        MenuSettings.mouseAccelHorizontal, MenuSettings.invertMouseY ? TEXT("off") : TEXT("on"), MenuSettings.drawDistance,
        MenuSettings.antialiasing, MenuSettings.widescreen ? 1 : 0);
}

void ASaBootstrapGameMode::LoadSettingsIni()
{
    // The port's own settings file (docs/notes/game-menu.ru.md): SaUnrealSettings.ini beside
    // sa_unreal.set. The first run imports what sa_unreal.set holds (itself copied once from the
    // original's gta_sa.set, SaUserFiles.h) and writes the ini; from then on the ini is read and the
    // game menu writes it. -SaSettings=<file> keeps the gta_sa.set format only, as before.
    SettingsIniPath.Empty();
    FString Ignored;
    if (FParse::Value(SaCommandLine(), TEXT("SaSettings="), Ignored))
    {
        return;
    }
    SettingsIniPath = FPaths::Combine(FPaths::GetPath(SaUserFiles::SettingsFile()), TEXT("SaUnrealSettings.ini"));
    FString Text;
    if (!FFileHelper::LoadFileToString(Text, *SettingsIniPath))
    {
        UE_LOG(LogSaBootstrap, Display, TEXT("Settings: %s is new; it takes the settings of %s."), *SettingsIniPath,
            MenuSettingsFile.IsEmpty() ? TEXT("the game's defaults") : *MenuSettingsPath);
        SaveSettingsIni();
        return;
    }
    const std::vector<std::string> Warnings = sa::menu::ReadSettingsIni(TCHAR_TO_UTF8(*Text), MenuSettings, PlayerControls);
    for (const std::string& Line : Warnings)
    {
        UE_LOG(LogSaBootstrap, Warning, TEXT("Settings: %s: ignored line \"%hs\"."), *SettingsIniPath, Line.c_str());
    }
    UE_LOG(LogSaBootstrap, Display, TEXT("Settings: read %s."), *SettingsIniPath);
}

void ASaBootstrapGameMode::SaveSettingsIni()
{
    if (SettingsIniPath.IsEmpty() || !SaUserFiles::MayWrite(SettingsIniPath, TEXT("Settings")))
    {
        return;
    }
    const FString Text = UTF8_TO_TCHAR(sa::menu::WriteSettingsIni(MenuSettings, PlayerControls).c_str());
    FString Previous;
    if (FFileHelper::LoadFileToString(Previous, *SettingsIniPath) && Previous == Text)
    {
        return;
    }
    if (!FFileHelper::SaveStringToFile(Text, *SettingsIniPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
    {
        UE_LOG(LogSaBootstrap, Warning, TEXT("Settings: could not write %s."), *SettingsIniPath);
        return;
    }
    UE_LOG(LogSaBootstrap, Display, TEXT("Settings saved to %s."), *SettingsIniPath);
}

void ASaBootstrapGameMode::ApplyAntialiasing()
{
    if (AppliedAntialiasing == MenuSettings.antialiasing)
    {
        return;
    }
    AppliedAntialiasing = MenuSettings.antialiasing;
    // RwD3D9ChangeMultiSamplingLevels: the executable passes the menu's antialiasing level as the
    // D3DMULTISAMPLE_TYPE (1 is off), SilentPatch 1 << (level - 1) (FSaInterface::SilentPatchAntialiasing);
    // either steps down to a count the device supports (2, 4 or 8 on any current card).
    constexpr uint32 DeviceSampleCounts = (1u << 2) | (1u << 4) | (1u << 8);
    const uint32 Type = FSaInterface::SilentPatchAntialiasing()
        ? sa::SilentPatchMultiSampleType(MenuSettings.antialiasing)
        : static_cast<uint32>(MenuSettings.antialiasing);
    const int32 Samples = static_cast<int32>(sa::MultiSampleCount(static_cast<int32>(Type), DeviceSampleCounts));
    // Deviation (docs/adr/0159-deferred-only.ru.md): the renderer is deferred only and has no MSAA.
    // The level is kept and saved as the executable keeps it; F10's "Game menu" anti-aliasing (the
    // Original mode's) draws SMAA, an edge-only method of one frame like multisampling, for any level
    // above off, and nothing for off. The sample count itself has no equivalent.
    if (GraphicsOptions)
    {
        GraphicsOptions->SetMenuAntialiasing(Samples > 1);
    }
    UE_LOG(LogSaBootstrap, Display, TEXT("Antialiasing level %d (%dx in the executable): F10's \"Game menu\" anti-aliasing draws %s."),
        MenuSettings.antialiasing, Samples, Samples > 1 ? TEXT("SMAA") : TEXT("none"));
}

void ASaBootstrapGameMode::ApplyAnisotropy()
{
    // RwTextureGtaStreamRead (0x730F79..0x730FAF): with D3DPRASTERCAPS_ANISOTROPY (0x748C5B) and
    // g_fx quality above medium, every texture read from a TXD gets D3DCAPS9.MaxAnisotropy
    // (0x748F20); RwD3D9SetTexture (0x7FDE70) then samples it anisotropically, linear between
    // mip levels (entry 7 of 0x884950). The world textures are TF_Default in the World LOD group
    // (tools/ue_world_texture_mips.py), sampled with r.MaxAnisotropy. 16 is the Direct3D 11
    // maximum, which the caps of current hardware report. Not ported: at low and medium quality
    // the exe keeps each TXD's filter mode (linear without mips for mode 2, point between levels
    // for mode 4); here every world texture is then trilinear (anisotropy 1). The exe sets the
    // value when a texture is read, so a change reaches only textures streamed in afterwards;
    // here it applies at once.
    const int32 Anisotropy = MenuSettings.fxQuality > 1 ? 16 : 1;
    if (AppliedAnisotropy == Anisotropy)
    {
        return;
    }
    if (AppliedAnisotropy < 0)
    {
        UE_LOG(LogSaBootstrap, Display,
            TEXT("Texture anisotropy: TXD filter modes at low/medium effects quality are not ported (trilinear instead)."));
    }
    AppliedAnisotropy = Anisotropy;
    if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(TEXT("r.MaxAnisotropy")))
    {
        // Scalability sets it at SetByScalability; the menu outranks that, a command line still wins.
        SaNoteConsoleVariable(Variable);
        Variable->Set(Anisotropy, ECVF_SetByGameOverride);
    }
    UE_LOG(LogSaBootstrap, Display, TEXT("Effects quality %d: texture anisotropy %d."), MenuSettings.fxQuality, Anisotropy);
}

void ASaBootstrapGameMode::SaveMenuSettings()
{
    if (!SettingsIniPath.IsEmpty())
    {
        // The port's ini holds everything, the key table too; sa_unreal.set is left as it was.
        SaveSettingsIni();
        return;
    }
    // SaveSettings rewrites the whole file; the controller bindings, pad flags, user track and
    // RenderWare subsystem are not ported, so a file is written only over one LoadSettings
    // accepted, keeping those parts.
    if (MenuSettingsFile.IsEmpty())
    {
        UE_LOG(LogSaBootstrap, Display, TEXT("Settings: no valid %s to save over; the changes stay in memory."),
            *MenuSettingsPath);
        return;
    }
    std::vector<std::uint8_t> Bytes;
    std::string Error;
    if (!sa::SaveMenuSettings(std::span<const std::uint8_t>(MenuSettingsFile.GetData(), MenuSettingsFile.Num()),
            MenuSettings, Bytes, &Error))
    {
        UE_LOG(LogSaBootstrap, Warning, TEXT("Settings: %hs; not saved."), Error.c_str());
        return;
    }
    TArray<uint8> File(Bytes.data(), static_cast<int32>(Bytes.size()));
    if (File == MenuSettingsFile)
    {
        return;
    }
    if (!SaUserFiles::MayWrite(MenuSettingsPath, TEXT("Settings")))
    {
        return;
    }
    if (!FFileHelper::SaveArrayToFile(File, *MenuSettingsPath))
    {
        UE_LOG(LogSaBootstrap, Warning, TEXT("Settings: could not write %s."), *MenuSettingsPath);
        return;
    }
    MenuSettingsFile = MoveTemp(File);
    UE_LOG(LogSaBootstrap, Display, TEXT("Settings saved to %s."), *MenuSettingsPath);
}

namespace
{
// -SaStatusFile=<file>: start-up facts appended as lines, in every build configuration. A Shipping
// build compiles UE_LOG away (docs/notes/shipping.ru.md); this is how its start is checked.
void SaStatusNote(const FString& Line)
{
    FString Path;
    if (FParse::Value(SaCommandLine(), TEXT("SaStatusFile="), Path) && !Path.IsEmpty())
    {
        FFileHelper::SaveStringToFile(Line + TEXT("\n"), *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
            &IFileManager::Get(), FILEWRITE_Append);
    }
}
}

void ASaBootstrapGameMode::StartPlay()
{
    // CTimer runs on the host's high-resolution counter, like the QueryPerformanceCounter path.
    const auto TicksPerMillisecond = static_cast<std::uint32_t>(1.0 / (FPlatformTime::GetSecondsPerCycle64() * 1000.0));
    Timer.Initialise(FPlatformTime::Cycles64(), FMath::Max<std::uint32_t>(TicksPerMillisecond, 1));
    InitPlayerStats();
    Clock.Initialise(1000, Timer.State().timeInMilliseconds);
    ElapsedMilliseconds = 0;
    ScenarioTurnFrames = ScenarioPitchFrames = 0.f;
    DaysPassed = 0;
    const TCHAR* CommandLine = SaCommandLine();
    FString ClockText;
    // The last -SaClock= counts, as -SaWeather=: a scenario's own overrides the common
    // -SaClock=12:00 of tools/scenarios.json (FParse::Value alone reads the first one).
    const TCHAR* LastClock = nullptr;
    for (const TCHAR* At = FCString::Strifind(CommandLine, TEXT("SaClock=")); At; At = FCString::Strifind(At + 1, TEXT("SaClock=")))
    {
        LastClock = At;
    }
    if (LastClock && FParse::Value(LastClock, TEXT("SaClock="), ClockText))
    {
        FString Hours, Minutes;
        if (ClockText.Split(TEXT(":"), &Hours, &Minutes))
        {
            Clock.SetTime(static_cast<std::uint8_t>(FCString::Atoi(*Hours)),
                static_cast<std::uint8_t>(FCString::Atoi(*Minutes)), Clock.State().weekday,
                Timer.State().timeInMilliseconds);
        }
    }
    BalanceOverridden = FParse::Value(CommandLine, TEXT("SaDNBalance="), BalanceOverride);
    LoadSurvey();
    FParse::Value(CommandLine, TEXT("SaBootstrapSmokeSeconds="), SmokeSeconds);
    // -SaSimHz=<n>: the game's fixed steps per second, 60 by default; 30 is the rate the game
    // was tuned for (docs/notes/sim-rate.ru.md).
    SimHz = 60;
    FParse::Value(CommandLine, TEXT("SaSimHz="), SimHz);
    SimHz = FMath::Clamp(SimHz, 1, 1000);
    // Step-rate independence (docs/notes/sim-rate.ru.md): the executable's per-frame code is
    // turned into each step's share of a 30 FPS frame whenever the step is not 1/30 s.
    bSimRateScaled = (SimHz != 30 || FParse::Param(CommandLine, TEXT("SaSimRateScaled"))) &&
        !FParse::Param(CommandLine, TEXT("SaSimRateExe"));
    Rate = sa::StepRate{};
    RateFrameMsCarry = 0.0;
    // At most 5 steps a frame at 30 Hz (167 ms, as before), 8 above it (133 ms at 60 Hz, 67 ms at
    // 120 Hz); a longer frame drops the rest, as CTimer clips a long frame.
    MaxStepsPerFrame = SimHz <= 30 ? 5 : FMath::Clamp(FMath::CeilToInt(SimHz / 6.0), 5, 8);
    SimAccumulator = 0.0;
    SimSteps = 0;
    InterfaceAccumulator = 0.0;
    InterfaceTicks = 0;
    InterfacePauseMs = 1;
    InterfacePauseMsExact = 0.0;
    // The drawn frames' CTimer: the camera's time step and clock.
    FrameTimer.Initialise(0, 1);
    FrameMouseX = FrameMouseY = 0.f;
    UE_LOG(LogSaBootstrap, Display, TEXT("Fixed step: %d Hz, time step %.4f, at most %d steps a frame, sim-rate %s."), SimHz,
        StepTimeStep(), MaxStepsPerFrame, bSimRateScaled ? TEXT("scaled to 30 FPS frames") : TEXT("off (per-frame code as the exe)"));
    ReadWeaponTickOptions(CommandLine);
    CaptureScreenshot = FParse::Param(CommandLine, TEXT("SaBootstrapCapture"));
    ScreenshotPending = false;
    Super::StartPlay();

    WorldParameters = LoadObject<UMaterialParameterCollection>(
        nullptr, TEXT("/Game/SaMaterials/World/MPC_GtaWorld.MPC_GtaWorld"));
    if (!WorldParameters)
    {
        UE_LOG(LogSaBootstrap, Warning, TEXT("MPC_GtaWorld is missing; world colours are not driven."));
    }
    SaStatusNote(FString::Printf(TEXT("Map: %s"), *GetWorld()->GetMapName()));
    SaStatusNote(FString::Printf(TEXT("MPC_GtaWorld: %s"), WorldParameters ? TEXT("loaded") : TEXT("missing")));
    SaApplyWireAA(*GetWorld());
    for (TActorIterator<AActor> It(GetWorld()); It; ++It)
    {
        for (const FName& Tag : It->Tags)
        {
            const FString Text = Tag.ToString();
            TArray<FString> Parts;
            if (Text.StartsWith(OriginTag) && Text.Mid(UE_ARRAY_COUNT(OriginTag) - 1).ParseIntoArray(Parts, TEXT(",")) == 3)
            {
                GtaOrigin = {FCString::Atof(*Parts[0]), FCString::Atof(*Parts[1]), FCString::Atof(*Parts[2])};
            }
        }
    }
    // The scene materials leave their colours in the display's encoding (tools/ue_display_space.py,
    // docs/notes/seams-aa.ru.md): the resolved frame is decoded once, before Unreal's post process.
    if (UMaterialInterface* Decode = LoadObject<UMaterialInterface>(nullptr,
            TEXT("/Game/SaMaterials/World/M_GtaDisplayDecode.M_GtaDisplayDecode"), nullptr, LOAD_NoWarn | LOAD_Quiet))
    {
        // The brightness (ApplyBrightness) is a parameter of an instance of the decode.
        UMaterialInstanceDynamic* Instance = UMaterialInstanceDynamic::Create(Decode, this);
        UMaterialInterface* Blendable = Instance ? static_cast<UMaterialInterface*>(Instance) : Decode;
        DisplayDecode = Blendable;
        ApplyBrightness();
        int32 Volumes = 0;
        for (TActorIterator<APostProcessVolume> It(GetWorld()); It; ++It)
        {
            It->Settings.AddBlendable(Blendable, 1.f);
            ++Volumes;
        }
        UE_LOG(LogSaBootstrap, Display, TEXT("Display decode: added to %d post process volumes."), Volumes);
        SaStatusNote(FString::Printf(TEXT("Display decode: added to %d post process volumes."), Volumes));
    }
    else
    {
        UE_LOG(LogSaBootstrap, Warning, TEXT("M_GtaDisplayDecode is missing: run tools/ue_display_space.py."));
        SaStatusNote(TEXT("Display decode: M_GtaDisplayDecode missing"));
    }
    // The Unreal post effects keep the volume's settings (with the decode) as their "off".
    GraphicsOptions = MakeShared<FSaGraphicsOptions>();
    GraphicsOptions->Start(GetWorld(), UserFilesDirectory());
    // The debug menu (F8, docs/notes/debug-menu.ru.md); -SaNoDebugMenu turns it off.
    bDebugFreezeClock = bDebugNoHaze = false;
    DebugMenu.Reset();
    if (!FParse::Param(CommandLine, TEXT("SaNoDebugMenu")))
    {
        DebugMenu = MakeShared<FSaDebugMenu>(*this);
    }
    PlaceCamera();
    if (APlayerController* Controller = GetWorld()->GetFirstPlayerController(); Controller && Controller->GetPawn())
    {
        // The spectator's own movement bindings would fight the free camera.
        Controller->GetPawn()->DisableInput(Controller);
    }
    FParse::Value(CommandLine, TEXT("SaFlythrough="), FlythroughSeconds);
    bFpsOverlay = FParse::Param(CommandLine, TEXT("SaFps"));
    // USaLocalPlayer comes from -ini: (Development) or -SaLocalPlayer (any build, SaUnrealModule.cpp).
    UE_LOG(LogSaBootstrap, Display, TEXT("Local player class: %s."),
        GEngine ? *GetNameSafe(GEngine->LocalPlayerClass.Get()) : TEXT("no engine"));
    SaStatusNote(FString::Printf(TEXT("Local player class: %s"), GEngine ? *GetNameSafe(GEngine->LocalPlayerClass.Get()) : TEXT("no engine")));
    // The engine's on-screen debug messages (and its "'DisableAllScreenMessages' to suppress"
    // line) are not part of the game; -SaScreenMessages keeps them for debugging.
    if (!FParse::Param(CommandLine, TEXT("SaScreenMessages")))
    {
        GAreScreenMessagesEnabled = false;
    }
    bWindowAspect = FParse::Param(CommandLine, TEXT("SaWindowAspect"));
    bUniformMouse = FParse::Param(CommandLine, TEXT("SaMouseUniform"));
    InitCameraTransition();
    InitTrace();
    InitLatencyProbe();
    SaInputLatency::Start();
    if (FlythroughSeconds > 0 && SmokeSeconds <= 0)
    {
        SmokeSeconds = FlythroughSeconds;
    }
    if (FParse::Value(CommandLine, TEXT("SaPerf="), PerfName))
    {
        float Warmup = 5.f;
        FParse::Value(CommandLine, TEXT("SaPerfWarmup="), Warmup);
        Recorder.Start(Warmup);
    }
    // -SaProfileSystems: the frame's cost per system (bug 154, docs/notes/frame-amortization.ru.md).
    SaProfileSystems::Start(CommandLine, PerfName);
    // The hitch-mark key's report (F9, SaHitchMark.h): where the player is and what is streaming.
    SaHitchMark::SetWhere([Self = TWeakObjectPtr<ASaBootstrapGameMode>(this)]() -> FString
    {
        const ASaBootstrapGameMode* Mode = Self.Get();
        if (!Mode)
        {
            return FString(TEXT("no game mode"));
        }
        const sa::Vector3& P = Mode->PedPhysics.matrix.position;
        const sa::Vector3& C = Mode->DrawnCameraPosition;
        FString Text = FString::Printf(TEXT("CJ %.1f, %.1f, %.1f; camera %.1f, %.1f, %.1f; area %d"), P.x, P.y, P.z, C.x, C.y, C.z,
            static_cast<int32>(Mode->CurrArea));
        if (Mode->Vehicle && Mode->PlayerInVehicle)
        {
            const sa::Vector3& V = Mode->Vehicle->Physics().matrix.position;
            const sa::Vector3& S = Mode->Vehicle->Physics().moveSpeed;
            Text += FString::Printf(TEXT("; in a vehicle at %.1f, %.1f, %.1f, %.1f m/s"), V.x, V.y, V.z,
                FMath::Sqrt(S.x * S.x + S.y * S.y + S.z * S.z) * 50.f);
        }
        if (const FStreamedState* State = Mode->Streamed.Get())
        {
            Text += FString::Printf(TEXT("; ambient peds %d, ped models loaded %d, reading %d; traffic cars %d"),
                State->AmbientPeds.Num(), State->PedMeshes.Num(), State->PedMeshReads.Num(), State->TrafficCars.Num());
        }
        return Text;
    });
    // Bug 168: the materials' shaders before the first frame, the PSO cache's fast mode.
    SaShaderWarmup::Start();
    LoadTimeCycle();
    LoadCullZones();
    LoadOccluders();
    LoadWater();
    // CMenuManager::LoadSettings: the player's settings (the port's sa_unreal.set in
    // "SA-Unreal User Files", seeded once from the original's gta_sa.set, or -SaSettings=<file>). CRenderer::ms_lodDistScale is its draw distance;
    // -SaDrawDistance= overrides it.
    LoadMenuSettings();
    LodDistScale = MenuSettings.drawDistance;
    FParse::Value(CommandLine, TEXT("SaDrawDistance="), LodDistScale);
    BuildRenderer();
    // CGame::Initialise reads the zones before main.scm sets their population.
    LoadPopulationZones();
    BuildCollision();
    SpawnPed();
    LoadInterface();
    SpawnVehicle();
    LoadTrains();
    StartAudio();
    StartCutscenePlayer();
    Cheats = MakeUnique<FSaCheats>(*this);
    // CWeather::Init and the start-of-game SetWeatherToAppropriateTypeNow at the player's
    // position; -SaWeather=N acts like a script ForceWeatherNow. The last one counts, so a
    // scenario's own overrides the common -SaWeather=0 of tools/scenarios.json.
    GameWeather.Init();
    int32 WeatherValue = 0;
    const TCHAR* LastWeather = nullptr;
    for (const TCHAR* At = FCString::Strifind(CommandLine, TEXT("SaWeather=")); At; At = FCString::Strifind(At + 1, TEXT("SaWeather=")))
    {
        LastWeather = At;
    }
    if (LastWeather && FParse::Value(LastWeather, TEXT("SaWeather="), WeatherValue))
    {
        GameWeather.ForceWeatherNow(static_cast<std::int16_t>(FMath::Clamp(WeatherValue, 0, sa::kWeatherCount - 1)));
    }
    else
    {
        GameWeather.SetWeatherToAppropriateTypeNow(GtaCamera(nullptr));
    }
    // -SaWeathers=old,new (checks, bug 347): the two weathers of the blend, written once and not
    // forced, as FrameCapture's weathers=o,n; CWeather::Update then runs on its own.
    FString WeathersValue;
    if (FParse::Value(CommandLine, TEXT("SaWeathers="), WeathersValue, false))
    {
        FString OldText, NewText;
        if (WeathersValue.Split(TEXT(","), &OldText, &NewText))
        {
            auto& WeatherState = GameWeather.MutableState();
            WeatherState.oldWeatherType = static_cast<std::int16_t>(FMath::Clamp(FCString::Atoi(*OldText), 0, sa::kWeatherCount - 1));
            WeatherState.newWeatherType = static_cast<std::int16_t>(FMath::Clamp(FCString::Atoi(*NewText), 0, sa::kWeatherCount - 1));
            WeatherState.forcedWeatherType = -1;
        }
    }
    UE_LOG(LogSaBootstrap, Display, TEXT("Start weather %d (region %d, forced %d)."),
        GameWeather.State().newWeatherType, static_cast<int>(GameWeather.State().weatherRegion),
        GameWeather.State().forcedWeatherType);
    // CVehicleModelInfo::CreateInstance's rule 2 (only when raining) reads the weather.
    ASaVehicle::ComponentWeather = {GameWeather.State().oldWeatherType, GameWeather.State().newWeatherType};
    // The game opens in the main menu and starts main.scm when New Game or a save is chosen
    // there; the unattended options start it at once (SaBootstrapFrontend.cpp).
    StartFrontend();
    if (bFrontend)
    {
        StartLoadingScreen();
    }
    else
    {
        SaShaderWarmup::LoadingScreenDone();
        StartScripts();
        // No front end: the game runs at once; the loading tune never starts.
        if (Audio)
        {
            Audio->InitialisePostLoading();
        }
        GameRunning();
    }
    StartSaveGame();
    TakeFrontendLoad();
    UE_LOG(LogSaBootstrap, Display, TEXT("Standalone clock started at %02u:%02u; no original game process is used."),
        static_cast<unsigned>(Clock.State().hours), static_cast<unsigned>(Clock.State().minutes));
}

void ASaBootstrapGameMode::PlaceCamera()
{
    // CCamera's default FOV is 70 degrees; -SaFov= overrides it.
    if (APlayerController* Controller = GetWorld()->GetFirstPlayerController(); Controller && Controller->PlayerCameraManager)
    {
        float Fov = 70.f;
        FParse::Value(SaCommandLine(), TEXT("SaFov="), Fov);
        Controller->PlayerCameraManager->SetFOV(Fov);
    }
    // -SaCamera=x,y,z and -SaLookAt=x,y,z in GTA metres move the spectator for captures.
    FString CameraText, LookText;
    APlayerController* Player = GetWorld()->GetFirstPlayerController();
    if (!Player || !Player->GetPawn() || !FParse::Value(SaCommandLine(), TEXT("SaCamera="), CameraText, false))
    {
        return;
    }
    const auto ToUnreal = [this](const FString& Text, FVector& Out)
    {
        TArray<FString> Parts;
        if (Text.ParseIntoArray(Parts, TEXT(",")) != 3)
        {
            return false;
        }
        Out = FVector((FCString::Atof(*Parts[0]) - GtaOrigin.x) * 100.0, -(FCString::Atof(*Parts[1]) - GtaOrigin.y) * 100.0,
            (FCString::Atof(*Parts[2]) - GtaOrigin.z) * 100.0);
        return true;
    };
    FVector Location, Target;
    if (!ToUnreal(CameraText, Location))
    {
        UE_LOG(LogSaBootstrap, Error, TEXT("-SaCamera= needs x,y,z."));
        return;
    }
    Player->GetPawn()->SetActorLocation(Location);
    if (FParse::Value(SaCommandLine(), TEXT("SaLookAt="), LookText, false) && ToUnreal(LookText, Target))
    {
        Player->SetControlRotation((Target - Location).Rotation());
    }
}

void ASaBootstrapGameMode::BuildCollision()
{
    // CFileLoader::LoadCollisionFile[FirstTime] binds each COL record to the model with
    // its name. Every converted .col file is read; the first record of a name wins.
    FString ContentRoot;
    if (!FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), ContentRoot))
    {
        return;
    }
    if (Streamer)
    {
        // The streamed world adds and removes its buildings as IPLs stream (FSaWorldStreamer).
        return;
    }
    TArray<FString> Files;
    const FString Folder = FPaths::Combine(ContentRoot, TEXT("collision"));
    IFileManager::Get().FindFiles(Files, *FPaths::Combine(Folder, TEXT("*.col")), true, false);
    Files.Sort();
    TMap<FString, sa::ColModel> ByName;
    int32 Records = 0;
    for (const FString& File : Files)
    {
        TArray<uint8> Bytes;
        std::vector<sa::ColFileEntry> Entries;
        std::string Error;
        if (!FFileHelper::LoadFileToArray(Bytes, *FPaths::Combine(Folder, File)) ||
            !sa::LoadCollisionFile(std::span<const std::uint8_t>(Bytes.GetData(), Bytes.Num()), Entries, &Error))
        {
            UE_LOG(LogSaBootstrap, Error, TEXT("Collision file %s: %hs"), *File, Error.c_str());
            continue;
        }
        for (auto& Entry : Entries)
        {
            ++Records;
            const FString Name = FString(UTF8_TO_TCHAR(Entry.name.c_str())).ToUpper();
            if (!ByName.Contains(Name))
            {
                ByName.Add(Name, std::move(Entry.model));
            }
        }
    }
    // data/object.dat: models with a row are CDummyObjects in the IPL and become CObjects
    // near the player (CPopulation::ManageDummy). Deviation: ManageDummy's distance, zone and
    // visibility tests are not ported and CollisionWorld cannot remove entities, so every
    // such placement of the level is an object from the start.
    FString ObjectDataText;
    FFileHelper::LoadFileToString(ObjectDataText, *FPaths::Combine(ContentRoot, TEXT("data"), TEXT("object.dat")));
    const auto ObjectData = sa::LoadObjectData(TCHAR_TO_UTF8(*ObjectDataText));
    PendingObjects.Reset();
    // CWorld::Add for every non-big building whose model has collision volumes
    // (LoadObjectInstance clears m_bUsesCollision otherwise; big buildings sit in the LOD
    // lists the collision queries do not scan).
    TMap<FString, int32> Models;
    int32 Added = 0;
    for (int32 Index = 0; Index < EntityModelNames.Num(); ++Index)
    {
        const auto& Entity = Renderer.Entities()[Index];
        const FString Name = EntityModelNames[Index].ToUpper();
        const sa::ColModel* Model = ByName.Find(Name);
        if (Entity.bigBuilding || !Model)
        {
            continue;
        }
        int32* ModelIndex = Models.Find(Name);
        if (!ModelIndex)
        {
            ModelIndex = &Models.Add(Name, Collision.AddModel(*Model));
        }
        sa::Matrix Matrix;
        Matrix.right = Entity.right;
        Matrix.forward = Entity.forward;
        Matrix.up = Entity.up;
        Matrix.position = Entity.position;
        const auto Row = ObjectData.find(std::string(TCHAR_TO_UTF8(*EntityModelNames[Index].ToLower())));
        if (Row != ObjectData.end())
        {
            int32 ObjectModel = *ModelIndex;
            const std::uint8_t Special = Row->second.specialColResponseCase;
            if (Special == 6 || Special == 7)
            {
                // CObject::Init (0x59F930): doors drop their collision spheres.
                const FString DoorName = Name + TEXT("#DOOR");
                int32* DoorIndex = Models.Find(DoorName);
                if (!DoorIndex)
                {
                    sa::ColModel Door = *Model;
                    Door.spheres.clear();
                    DoorIndex = &Models.Add(DoorName, Collision.AddModel(std::move(Door)));
                }
                ObjectModel = *DoorIndex;
            }
            // CFileLoader::LoadObjectInstance: a model with object.dat data is a CDummyObject;
            // CPopulation turns it into a CObject near the player (DummyObjects).
            const std::int32_t ObjectEntity = Collision.AddDummy({ObjectModel, Matrix, Model->hasCollisionVolumes},
                {false, Row->second.cameraAvoid});
            PendingObjects.Add({ObjectEntity, ObjectModel, Row->second, Index});
        }
        else
        {
            Collision.AddBuilding({*ModelIndex, Matrix, Model->hasCollisionVolumes});
        }
        ++Added;
    }
    bool Found = false;
    const float Ground = Collision.FindGroundZFor3DCoord({GtaOrigin.x, GtaOrigin.y, 100.f}, &Found);
    UE_LOG(LogSaBootstrap, Display,
        TEXT("Collision: %d records in %d files, %d entities added (%d objects); ground at %.1f,%.1f is %s%.3f."),
        Records, Files.Num(), Added, PendingObjects.Num(), GtaOrigin.x, GtaOrigin.y, Found ? TEXT("") : TEXT("missing, "), Ground);
}

namespace {

// A transform in GTA axes (right-handed, metres) to Unreal's (left-handed, centimetres) in
// this level: GTA (x, y, z) is Unreal (x, -y, z) * 100, the mirror turns rotations about x
// and z the other way.
FTransform GtaToUnreal(const FTransform& Gta)
{
    const FQuat Q = Gta.GetRotation();
    const FVector T = Gta.GetTranslation();
    // The scale is kept: the removed head's bones (CPed::PreRenderAfterTest) are scaled down,
    // and without it the skin matrix kept only the shrunken translation, which moved the head
    // by its bind offset instead of collapsing it (bug 132: a stretched head). The y mirror
    // does not change a uniform scale.
    return FTransform(FQuat(-Q.X, Q.Y, -Q.Z, Q.W), FVector(T.X, -T.Y, T.Z) * 100.0, Gta.GetScale3D());
}

FTransform GtaTransform(const sa::Quaternion& q, const sa::Vector3& t)
{
    return FTransform(FQuat(q.x, q.y, q.z, q.w), FVector(t.x, t.y, t.z));
}

// RwMatrix rows (right, up, at, pos) are row vectors, as FMatrix rows.
FTransform GtaTransform(const sa::AnimRwMatrix& m)
{
    const FVector Right(m.right.x, m.right.y, m.right.z), Up(m.up.x, m.up.y, m.up.z), At(m.at.x, m.at.y, m.at.z),
        Pos(m.pos.x, m.pos.y, m.pos.z);
    FMatrix Matrix = FMatrix::Identity;
    Matrix.SetAxes(&Right, &Up, &At, &Pos);
    return FTransform(Matrix);
}

FTransform GtaTransform(const sa::Matrix& M)
{
    return GtaTransform(sa::AnimRwMatrix{M.right, M.forward, M.up, M.position});
}

sa::AnimRwMatrix GtaRwMatrix(const FTransform& Transform)
{
    const FMatrix Matrix = Transform.ToMatrixWithScale();
    const auto Row = [&](EAxis::Type Axis)
    {
        const FVector V = Matrix.GetScaledAxis(Axis);
        return sa::Vector3{static_cast<float>(V.X), static_cast<float>(V.Y), static_cast<float>(V.Z)};
    };
    sa::AnimRwMatrix Out;
    Out.right = Row(EAxis::X);
    Out.up = Row(EAxis::Y);
    Out.at = Row(EAxis::Z);
    const FVector Pos = Matrix.GetOrigin();
    Out.pos = {static_cast<float>(Pos.X), static_cast<float>(Pos.Y), static_cast<float>(Pos.Z)};
    return Out;
}

}

void ASaBootstrapGameMode::SpawnPed()
{
    FString ContentRoot;
    FString Model;
    if (!FParse::Value(SaCommandLine(), TEXT("SaPed="), Model))
    {
        if (!FParse::Param(SaCommandLine(), TEXT("SaPed")))
        {
            return;
        }
        Model = TEXT("cj");
    }
    if (!FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), ContentRoot))
    {
        UE_LOG(LogSaBootstrap, Error, TEXT("Ped: -SaPed needs -SaContentRoot."));
        return;
    }
    // -SaPed=cj: the player, dressed by the ported clothes builder on player.glb's skeleton.
    const bool Cj = Model == TEXT("cj");
    const FString FileModel = Cj ? FString(TEXT("player")) : Model;
    USkeletalMesh* Mesh = nullptr;
    if (!Cj)
    {
        const FString Folder = Model == TEXT("player") ? FString(TEXT("Player")) : Model;
        const FString MeshPath = FString::Printf(TEXT("/Game/Peds/%s/%s/SkeletalMeshes/%s.%s"), *Folder, *Model, *Model, *Model);
        Mesh = LoadObject<USkeletalMesh>(nullptr, *MeshPath);
        if (!Mesh)
        {
            UE_LOG(LogSaBootstrap, Error, TEXT("Ped: %s is not cooked (tools/ue_ped_import.py)."), *MeshPath);
            return;
        }
    }
    const FString ModelPath = FPaths::Combine(ContentRoot, TEXT("peds"), FileModel + TEXT(".glb"));
    TMap<FString, FTransform> Rest;
    TMap<int32, FString> BoneNodes;
    TArray<FSaSkinJoint> Joints;
    FString Error;
    FString SurfaceText, SurfaceInfoText;
    if (!SaLoadGltfRestPose(ModelPath, Rest, BoneNodes, Error) || !SaLoadGltfSkin(ModelPath, Joints, Error))
    {
        UE_LOG(LogSaBootstrap, Error, TEXT("Ped: %s"), *Error);
        return;
    }
    if (!FFileHelper::LoadFileToString(SurfaceText, *FPaths::Combine(ContentRoot, TEXT("data"), TEXT("surface.dat"))) ||
        !FFileHelper::LoadFileToString(SurfaceInfoText, *FPaths::Combine(ContentRoot, TEXT("data"), TEXT("surfinfo.dat"))))
    {
        UE_LOG(LogSaBootstrap, Error, TEXT("Ped: animgrp.dat, surface.dat or surfinfo.dat is missing."));
        return;
    }
    std::string CoreError;
    if (!LoadPedBaseAnimations(ContentRoot)) return;
    // The "swim" block (swim.ifp), which CTaskSimpleSwim streams in; resident here.
    {
        TMap<FString, sa::AnimClip> SwimClips;
        FString SwimError;
        if (SaLoadGltfAnimations(FPaths::Combine(ContentRoot, TEXT("anims"), TEXT("swim.glb")), {}, SwimClips, SwimError))
        {
            std::vector<sa::AnimBlendHierarchy> SwimBlock;
            for (const auto& Pair : SwimClips)
            {
                sa::AnimBlendHierarchy Hierarchy;
                if (sa::BuildAnimBlendHierarchy(Pair.Value, Hierarchy, &CoreError))
                {
                    SwimBlock.push_back(std::move(Hierarchy));
                }
            }
            PedAnims.LoadAnimBlock("swim", std::move(SwimBlock));
        }
        else
        {
            UE_LOG(LogSaBootstrap, Warning, TEXT("Ped: swim.glb: %s"), *SwimError);
        }
    }
    std::vector<std::string> Problems;
    PedAnims.CreateAnimAssocGroups(&Problems);
    // CWeapon::InitialiseWeapons after CAnimManager (weapon.dat names anim groups).
    LoadWeapons(ContentRoot);
    LoadPickups(ContentRoot);
    BreakContentRoot = ContentRoot;
    SaStartBreakModelScan(ContentRoot); // SaBootstrapBreakObjects.cpp: the glb list, on a worker
    bLogBreakObjects = FParse::Param(SaCommandLine(), TEXT("SaLogBreakObjects"));
    for (const std::string& Problem : Problems)
    {
        UE_LOG(LogSaBootstrap, Warning, TEXT("Ped: %s"), UTF8_TO_TCHAR(Problem.c_str()));
    }
    if (!PedSurfaces.LoadAdhesiveLimits(TCHAR_TO_UTF8(*SurfaceText), &CoreError) ||
        !PedSurfaces.LoadSurfaceInfos(TCHAR_TO_UTF8(*SurfaceInfoText), &CoreError))
    {
        UE_LOG(LogSaBootstrap, Error, TEXT("Ped: surfaces: %s"), UTF8_TO_TCHAR(CoreError.c_str()));
        return;
    }
    // The skinned clump: the 32 ped bones in HAnim order, inverse bind matrices from the skin.
    const auto Bones = sa::PedBones();
    std::vector<sa::AnimSkinBone> SkinBones;
    PedFrameParent.Reset();
    PedInverseBind.Reset();
    for (const sa::PedBone& Bone : Bones)
    {
        const FSaSkinJoint* Joint = Joints.FindByPredicate([&](const FSaSkinJoint& J) { return J.BoneId == Bone.boneId; });
        if (!Joint)
        {
            UE_LOG(LogSaBootstrap, Error, TEXT("Ped: %s has no joint with boneId %d."), *Model, Bone.boneId);
            return;
        }
        sa::AnimSkinBone Skin;
        Skin.boneId = Bone.boneId;
        for (int32 I = 0; I < static_cast<int32>(Bones.size()); ++I)
        {
            if (Bones[I].boneId == Bone.parentBoneId)
            {
                Skin.parent = I;
            }
        }
        Skin.inverseBind = sa::RwMatrixFromGltf(Joint->InverseBind, Joint->InverseBindFlags);
        SkinBones.push_back(Skin);
        PedFrameParent.Add(Skin.parent);
        PedInverseBind.Add(GtaTransform(Skin.inverseBind));
    }
    AbortPedDuck();
    PedClump = sa::AnimBlendClump();
    PedClump.InitSkinned(SkinBones);
    // The player's motion group (CPedClothesDesc::GetDefaultPlayerMotionGroup), standing idle.
    PedAnimGroup = PedControlInputs().defaultPlayerMotionGroup;
    PedAutoWalk = FParse::Param(SaCommandLine(), TEXT("SaPedAutoWalk"));
    PedAutoJump = FParse::Param(SaCommandLine(), TEXT("SaPedAutoJump"));
    PedAutoAim = FParse::Param(SaCommandLine(), TEXT("SaPedAim"));
    PedAutoFight = FParse::Param(SaCommandLine(), TEXT("SaPedFight"));
    PedAutoFire = FParse::Param(SaCommandLine(), TEXT("SaPedFire"));
    PedAimAtPed = FParse::Param(SaCommandLine(), TEXT("SaPedAimAtPed"));
    PedWalkToBody = FParse::Param(SaCommandLine(), TEXT("SaPedWalkToBody"));
    PedAimAtDriver = FParse::Param(SaCommandLine(), TEXT("SaPedAimAtDriver"));
    PedStopAtDeadDriver = FParse::Param(SaCommandLine(), TEXT("SaPedStopAtDeadDriver"));
    PedAimAtHead = FParse::Param(SaCommandLine(), TEXT("SaPedAimAtHead"));
    InitPedDuck();
    PedAnims.AddAnimation(PedClump, PedAnimGroup, sa::move_anim::Idle);

    // CPed at the level origin, 1 m above the ground under it.
    PedPhysicsWorld = MakeUnique<sa::PedPhysicsWorld>(Collision, PedSurfaces);
    PedPhysicsWorld->processFirst = [this](sa::PedPhysicsState& Ped) { PedProcessFirst(Ped); };
    PedIntelligence = MakeUnique<sa::PedIntelligence>();
    PedPhysics.randomSeed = static_cast<std::uint16_t>(FMath::Rand()); // CEntity::m_nRandomSeed
    // The level's CDummyObjects in CDummyPool order; CObject::Init + CObjectData::SetObjectData
    // happen when CPopulation makes them objects. Level objects are atomic models; hydrant,
    // parking meter, SAM site and animated models are not told apart yet (their model flags and
    // ModelIndices are not ported).
    if (!Streamer)
    {
        PedDummies = sa::DummyObjects(); // the streamed world has added its dummies already
    }
    PedPhysicsWorld->objectDamager = [this](std::int32_t Id) { return ObjectDamagerFor(Id); };
    PedPhysicsWorld->imyShashWallModel = ImyShashWallModel();
    for (const FPendingObject& Object : PendingObjects)
    {
        sa::DummyObjects::Placement Placement;
        Placement.entity = Object.Entity;
        Placement.modelId = Object.Model;
        Placement.info = Object.Info;
        PedDummies.Add(Placement, Collision);
        ObjectRenderIndex.Add(Object.Entity, Object.RenderIndex);
    }
    PedPhysics = sa::PedPhysicsState();
    sa::SetRotateZOnly(PedPhysics.matrix, 0.f);
    // CPed::CPed: bDrownsInWater (m_nSecondPedFlags 0x100000 of 0x6100000). CPlayerPed::CPlayerPed:
    // m_fMaxHealth = m_fHealth = STAT_MOD_MAX_HEALTH (STAT_MAX_HEALTH 569 at a new game: 100.144),
    // ResetPlayerBreath (STAT_MOD_AIR_IN_LUNG).
    PedPhysics.pedFlags[1] |= 0x100000;
    PedPhysics.maxHealth = PlayerStats.GetFatAndMuscleModifier(9);
    PedPhysics.health = PedPhysics.maxHealth;
    PedPhysics.breath = PlayerStats.GetFatAndMuscleModifier(8);
    PedPlayer.State().timeCanRun = PlayerStats.GetFatAndMuscleModifier(7);
    // CPed::SetModelIndex (0x5E4880): m_pStats is the ped stat of the model's PEDS.IDE line
    // (model 0, CJ: STAT_PLAYER) and m_fHeadingChangeRate starts as its turn rate (9 degrees
    // per step), not the 15 of an unset CPedStats.
    {
        FString StatsText, IdeText;
        FFileHelper::LoadFileToString(StatsText, *FPaths::Combine(ContentRoot, TEXT("data/pedstats.dat")));
        FFileHelper::LoadFileToString(IdeText, *FPaths::Combine(ContentRoot, TEXT("maps/PEDS.IDE")));
        sa::PedStats Stats;
        std::string StatsError;
        std::vector<sa::PopulationModel> Models;
        if (Stats.LoadPedStats(std::string(TCHAR_TO_UTF8(*StatsText)), &StatsError))
        {
            sa::LoadPedModels(std::string(TCHAR_TO_UTF8(*IdeText)), Stats, Models);
        }
        const sa::PopulationModel* Player = nullptr;
        for (const sa::PopulationModel& Entry : Models)
        {
            Player = Entry.id == 0 ? &Entry : Player;
        }
        const sa::PedStat* Stat = Player ? Stats.GetPedStatByArrayIndex(static_cast<unsigned>(Player->pedStat)) : nullptr;
        if (Stat)
        {
            PedPlayer.State().headingChangeRate = Stat->headingChangeRate;
            PedStatsHeadingChangeRate = Stat->headingChangeRate;
            UE_LOG(LogSaBootstrap, Display, TEXT("Ped: model 0 stat %d, heading change rate %.3f degrees per step."),
                Player->pedStat, Stat->headingChangeRate);
        }
        else
        {
            UE_LOG(LogSaBootstrap, Warning, TEXT("Ped: no ped stat for model 0 in data/pedstats.dat and maps/PEDS.IDE (%hs); the heading change rate stays %.1f."),
                StatsError.c_str(), PedPlayer.State().headingChangeRate);
        }
    }
    bool Found = false;
    const float Ground = Collision.FindGroundZFor3DCoord({GtaOrigin.x, GtaOrigin.y, GtaOrigin.z + 2.f}, &Found);
    PedPhysics.matrix.position = {GtaOrigin.x, GtaOrigin.y, (Found ? Ground : GtaOrigin.z) + 1.0f};
    // -SaPedAt=x,y,heading[,height] (GTA metres, degrees): another start, optionally above the
    // ground, for captures.
    FString StartText;
    if (FParse::Value(SaCommandLine(), TEXT("SaPedAt="), StartText, false))
    {
        TArray<FString> Parts;
        StartText.ParseIntoArray(Parts, TEXT(","));
        if (Parts.Num() == 3 || Parts.Num() == 4)
        {
            const float X = FCString::Atof(*Parts[0]), Y = FCString::Atof(*Parts[1]);
            const float Heading = FMath::DegreesToRadians(FCString::Atof(*Parts[2]));
            bool StartFound = false;
            const float StartGround = Collision.FindGroundZFor3DCoord({X, Y, GtaOrigin.z + 50.f}, &StartFound);
            const float Drop = Parts.Num() == 4 ? FCString::Atof(*Parts[3]) : 0.f;
            PedStartDrop = Drop;
            PedPhysics.matrix.position = {X, Y, (StartFound ? StartGround : GtaOrigin.z) + 1.0f + Drop};
            sa::SetRotateZOnly(PedPhysics.matrix, Heading);
            PedPhysics.currentRotation = Heading;
            PedPlayer.State().currentRotation = Heading;
            PedPlayer.State().aimingRotation = Heading;
        }
    }
    // CPopulation::ManageAllPopulation once the player stands in the world.
    {
        sa::DummyObjects::Inputs Population;
        Population.centre = PedPhysics.matrix.position;
        Population.ped = &PedPhysics;
        Population.currArea = CurrArea; // CEntity::IsInCurrentArea in ManageDummy (0x616008)
        PedDummies.ManageAll(*PedPhysicsWorld, Population);
        UE_LOG(LogSaBootstrap, Display, TEXT("Population: %d of %d dummy objects are objects near the start."),
            static_cast<int32>(PedDummies.converted.size()), PendingObjects.Num());
        PedDummies.converted.clear();
    }
    // TheCamera starts looking the way the ped faces.
    PedCameraForward = PedPhysics.matrix.forward;
    PedCameraOrientation = FMath::Atan2(PedCameraForward.x, PedCameraForward.y); // m_fOrientation
    PedHeading = PedPhysics.currentRotation;
    PedJumpContext = MakeUnique<sa::PedJumpContext>(sa::PedJumpContext{PedPhysics, PedPlayer.State(), &PedPad, PedClump,
        PedAnims, *PedPhysicsWorld, {}});
    PedJumpContext->in.updateSwimmingStats=[this](bool Underwater,bool Fast) {
        if (Rate.Tick()) // once per 30 FPS frame with sim-rate (SyncPlayerStatsInputs)
        {
            PlayerStats.UpdateStatsWhenSwimming(Underwater,Fast);
        }
    };

    PedActor = GetWorld()->SpawnActor<AActor>();
    if (Cj)
    {
        BuildCjBody(ContentRoot);
        UE_LOG(LogSaBootstrap, Display, TEXT("Ped: cj, %d clips in block ped, motion group %d."), static_cast<int32>(PedAnims.GetAnimationBlock("ped")->animations.size()), PedAnimGroup);
        return;
    }
    PedMesh = NewObject<UPoseableMeshComponent>(PedActor);
    PedMesh->SetSkinnedAssetAndUpdate(Mesh);
    PedActor->SetRootComponent(PedMesh);
    MarkNoPedShadow(*PedMesh);
    SaRenderOnly(*PedMesh);
    PedMesh->RegisterComponent();
    SaSunLight::Track(*PedMesh);
    // Unreal's reference pose in component space, and each clump frame's Unreal bone.
    const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
    PedReferenceComponent.SetNum(PedMesh->BoneSpaceTransforms.Num());
    for (int32 Bone = 0; Bone < PedReferenceComponent.Num(); ++Bone)
    {
        const int32 Parent = Skeleton.GetParentIndex(Bone);
        PedReferenceComponent[Bone] = Parent == INDEX_NONE
            ? PedMesh->BoneSpaceTransforms[Bone]
            : PedMesh->BoneSpaceTransforms[Bone] * PedReferenceComponent[Parent];
    }
    PedFrameBones.Reset();
    for (const sa::PedBone& Bone : Bones)
    {
        const FString* Node = BoneNodes.Find(Bone.boneId);
        PedFrameBones.Add(Node ? PedMesh->GetBoneIndex(FName(*Node->Replace(TEXT(" "), TEXT("-")))) : INDEX_NONE);
    }
    UE_LOG(LogSaBootstrap, Display, TEXT("Ped: %s, %d bones, %d clips in block ped, motion group %d."), *Model,
        PedMesh->GetNumBones(), static_cast<int32>(PedAnims.GetAnimationBlock("ped")->animations.size()), PedAnimGroup);
}

void ASaBootstrapGameMode::BuildCjBody(const FString& ContentRoot)
{
    // CClothes::Init (clothes.dat), the player's clothes (the new game's from main.scm until a
    // shop or a save changes them), current body stats, then CClothes::RebuildPlayer with the
    // ported CClothesBuilder.
    CjContentRoot = ContentRoot;
    sa::ClothesLibrary Library;
    int32 Models = 0, Dictionaries = 0;
    FString Error, ClothesDat;
    if (!SaLoadClothesLibrary(FPaths::Combine(ContentRoot, TEXT("clothes")), Library, Models, Dictionaries, Error) ||
        !FFileHelper::LoadFileToString(ClothesDat, *FPaths::Combine(ContentRoot, TEXT("data"), TEXT("clothes.dat"))))
    {
        UE_LOG(LogSaBootstrap, Error, TEXT("CJ: %s"), Error.IsEmpty() ? TEXT("clothes.dat is missing") : *Error);
        return;
    }
    sa::ClothesState State;
    std::string CoreError;
    if (!State.Init(TCHAR_TO_UTF8(*ClothesDat), &CoreError))
    {
        UE_LOG(LogSaBootstrap, Error, TEXT("CJ: clothes.dat: %s"), UTF8_TO_TCHAR(CoreError.c_str()));
        return;
    }
    sa::PedClothesDesc Desc;
    if (const sa::PedClothesDesc* Current = PlayerClothesDesc())
    {
        Desc = *Current;
    }
    else
    {
        sa::SetNewGameClothes(Desc);
    }
    PedWearingBalaclava = Desc.GetIsWearingBalaclava();
    sa::ClothesTextureDictionary Dictionary;
    std::vector<std::string> Problems;
    std::optional<sa::ClothesBody> Body = State.RebuildPlayer(Desc, Dictionary, PlayerStats.GetStatValue(21), PlayerStats.GetStatValue(23), false, Library,
        sa::StockPedBoneIds(), &Problems);
    if (sa::PedClothesDesc* Current = PlayerClothesDesc())
    {
        // CClothes::RebuildPlayer writes CStats fat and muscle into the player's descriptor
        // (m_fFatStat, m_fMuscleStat), which RebuildPlayerIfNeeded (0x5A8390) compares later.
        Current->fatStat = Desc.fatStat;
        Current->muscleStat = Desc.muscleStat;
    }
    for (const std::string& Problem : Problems)
    {
        UE_LOG(LogSaBootstrap, Warning, TEXT("CJ: %s"), UTF8_TO_TCHAR(Problem.c_str()));
    }
    if (!Body)
    {
        UE_LOG(LogSaBootstrap, Error, TEXT("CJ: the clothes builder made no body."));
        return;
    }
    PedBodyMesh = std::move(Body->mesh);
    // Body bone indices follow the player's hierarchy (StockPedBoneIds); the clump's frames
    // follow PedBones. Map one onto the other by boneId.
    PedBodyBoneFrames.Reset();
    const auto Bones = sa::PedBones();
    for (const std::int32_t BoneId : sa::StockPedBoneIds())
    {
        int32 Frame = INDEX_NONE;
        for (int32 I = 0; I < static_cast<int32>(Bones.size()); ++I)
        {
            if (Bones[I].boneId == BoneId)
            {
                Frame = I;
            }
        }
        PedBodyBoneFrames.Add(Frame);
    }
    // One section per material; triangles of material -1 are not drawn. The mirror from GTA to
    // Unreal and the opposite front-face conventions cancel, so the RenderWare order is kept.
    // M_GtaPedVertex draws the vertex colours SkinCjBody lights per vertex, as RenderWare's D3D9
    // skin pipeline does; M_GtaPed (per pixel) is the fallback for content cooked before it.
    UMaterialInterface* Parent = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SaMaterials/Peds/M_GtaPedVertex.M_GtaPedVertex"));
    PedVertexLighting = Parent != nullptr;
    if (!Parent)
    {
        Parent = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SaMaterials/Peds/M_GtaPed.M_GtaPed"));
    }
    // A rebuild replaces the body: the new one takes the old one's place as the actor's root and
    // its attached components (the weapon model).
    UProceduralMeshComponent* OldBody = PedBody;
    PedBody = NewObject<UProceduralMeshComponent>(PedActor);
    PedActor->SetRootComponent(PedBody);
    MarkNoPedShadow(*PedBody);
    SaRenderOnly(*PedBody);
    PedBody->RegisterComponent();
    if (OldBody)
    {
        PedBody->SetWorldTransform(OldBody->GetComponentTransform());
        const TArray<TObjectPtr<USceneComponent>> BodyChildren = OldBody->GetAttachChildren();
        for (USceneComponent* Child : BodyChildren)
        {
            Child->AttachToComponent(PedBody, FAttachmentTransformRules::KeepRelativeTransform);
        }
        OldBody->DestroyComponent();
    }
    PedBodySections.Reset();
    PedBodyTextures.Reset();
    for (int32 MaterialIndex = 0; MaterialIndex < static_cast<int32>(Body->materials.size()); ++MaterialIndex)
    {
        FCjSection Section;
        TMap<int32, int32> Local;
        for (int32 T = 0; T < static_cast<int32>(PedBodyMesh.triangles.size()); ++T)
        {
            if (Body->triangleMaterials[T] != MaterialIndex)
            {
                continue;
            }
            const auto& Triangle = PedBodyMesh.triangles[T];
            for (const int32 Corner : {0, 1, 2})
            {
                const int32 Vertex = Triangle[Corner];
                int32* Existing = Local.Find(Vertex);
                if (!Existing)
                {
                    Existing = &Local.Add(Vertex, Section.Vertices.Num());
                    Section.Vertices.Add(Vertex);
                }
                Section.Triangles.Add(*Existing);
            }
        }
        if (Section.Triangles.IsEmpty())
        {
            PedBodySections.Add(MoveTemp(Section));
            continue;
        }
        TArray<FVector2D> Uvs;
        for (const int32 Vertex : Section.Vertices)
        {
            Uvs.Add(FVector2D(PedBodyMesh.uvs[Vertex][0], PedBodyMesh.uvs[Vertex][1]));
        }
        TArray<FVector> Positions;
        Positions.Init(FVector::ZeroVector, Section.Vertices.Num());
        PedBody->CreateMeshSection_LinearColor(PedBodySections.Num(), Positions, Section.Triangles, TArray<FVector>(), Uvs,
            TArray<FLinearColor>(), TArray<FProcMeshTangent>(), false);
        // The material's texture from the rebuilt player dictionary (B8G8R8A8, one level, bilinear;
        // with its mip chain unless -SaRuntimeMips=off, SaRuntimeTexture.h).
        UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Parent, PedBody);
        if (const sa::ClothesImage* Image = Dictionary.FindNamedTexture(Body->materials[MaterialIndex].texture))
        {
            FSaRuntimeTextureOptions Options;
            Options.Source = TEXT("Clothes");
            UTexture2D* Texture = SaMakeRuntimeTexture(Image->bgra.data(), Image->width, Image->height, Options);
            Material->SetTextureParameterValue(TEXT("BaseColorTexture"), Texture);
            PedBodyTextures.Add(Texture);
        }
        else
        {
            UE_LOG(LogSaBootstrap, Warning, TEXT("CJ: no texture %hs for material %d."),
                Body->materials[MaterialIndex].texture.c_str(), MaterialIndex);
        }
        PedBody->SetMaterial(PedBodySections.Num(), Material);
        PedBodySections.Add(MoveTemp(Section));
    }
    SaSunLight::Track(*PedBody);
    // Diagnostics: each weighted bone should hold its vertex near the bone in the bind pose.
    {
        TMap<int32, int32> FarByBone;
        int32 Unmapped = 0;
        for (int32 V = 0; V < static_cast<int32>(PedBodyMesh.VertexCount()); ++V)
        {
            const auto& P = PedBodyMesh.positions[V];
            float Sum = 0.f;
            for (int32 K = 0; K < 4; ++K)
            {
                const float Weight = PedBodyMesh.weights[V][K];
                Sum += Weight;
                const int32 Bone = PedBodyMesh.boneIndices[V][K];
                const int32 Frame = PedBodyBoneFrames.IsValidIndex(Bone) ? PedBodyBoneFrames[Bone] : INDEX_NONE;
                if (Weight <= 0.f)
                {
                    continue;
                }
                if (Frame == INDEX_NONE)
                {
                    ++Unmapped;
                    continue;
                }
                const FVector InBone = PedInverseBind[Frame].TransformPosition(FVector(P[0], P[1], P[2]));
                if (Weight > 0.3f && InBone.Size() > 0.5)
                {
                    ++FarByBone.FindOrAdd(sa::PedBones()[Frame].boneId);
                }
            }
        }
        FString Far;
        for (const auto& Pair : FarByBone)
        {
            Far += FString::Printf(TEXT(" %d:%d"), Pair.Key, Pair.Value);
        }
        UE_LOG(LogSaBootstrap, Display, TEXT("CJ: %d unmapped weights; vertices far from their bone:%s"), Unmapped,
            Far.IsEmpty() ? TEXT(" none") : *Far);
    }
    UE_LOG(LogSaBootstrap, Display, TEXT("CJ: %d clothing models, %d texture folders; body %d vertices, %d triangles, %d materials."),
        Models, Dictionaries, static_cast<int32>(PedBodyMesh.VertexCount()), static_cast<int32>(PedBodyMesh.triangles.size()),
        static_cast<int32>(Body->materials.size()));
}

void ASaBootstrapGameMode::SkinCjBody(const TArray<FTransform>& Skin, const FQuat& DrawnRotation)
{
    // RpSkin as the exe draws it: each vertex is the weighted sum (weights as stored) of its
    // bones' skin matrices, in the ped's frame; Unreal's component is that frame mirrored.
    const int32 Count = static_cast<int32>(PedBodyMesh.VertexCount());
    TArray<FVector> Positions, Normals;
    TArray<FColor> Colours;
    Positions.SetNumUninitialized(Count);
    Normals.SetNumUninitialized(Count);
    Colours.Init(FColor::White, Count);
    // ADR 0164: the vertices are independent (each reads the skin and the lights and writes its
    // own slot), so they are skinned and lit on worker threads in chunks: the same values.
    constexpr int32 Chunk = 256;
    ParallelFor(TEXT("SaCjSkin"), (Count + Chunk - 1) / Chunk, 1, [&](int32 ChunkIndex)
        {
            const int32 End = FMath::Min(Count, (ChunkIndex + 1) * Chunk);
            for (int32 V = ChunkIndex * Chunk; V < End; ++V)
            {
                const auto& P = PedBodyMesh.positions[V];
                const auto& N = PedBodyMesh.normals[V];
                FVector Position = FVector::ZeroVector, Normal = FVector::ZeroVector;
                for (int32 K = 0; K < 4; ++K)
                {
                    const float Weight = PedBodyMesh.weights[V][K];
                    const int32 Bone = PedBodyMesh.boneIndices[V][K];
                    const int32 Frame = PedBodyBoneFrames.IsValidIndex(Bone) ? PedBodyBoneFrames[Bone] : INDEX_NONE;
                    if (Weight == 0.f || Frame == INDEX_NONE)
                    {
                        continue;
                    }
                    Position += Skin[Frame].TransformPosition(FVector(P[0], P[1], P[2])) * Weight;
                    Normal += Skin[Frame].TransformVector(FVector(N[0], N[1], N[2])) * Weight;
                }
                Positions[V] = FVector(Position.X, -Position.Y, Position.Z) * 100.0;
                Normals[V] = FVector(Normal.X, -Normal.Y, Normal.Z).GetSafeNormal();
                if (PedVertexLighting)
                {
                    // The skinned normal in world axes (the ped's frame turned by its matrix), lit as the
                    // skin pipeline's vertex shader lights it; the colour is the game's bytes. The drawn
                    // rotation (between steps) stands in for the ped's matrix.
                    const FVector Turned = DrawnRotation.RotateVector(Normal);
                    const sa::Vector3 World{static_cast<float>(Turned.X), static_cast<float>(Turned.Y), static_cast<float>(Turned.Z)};
                    const sa::VertexColour Lit = sa::LightPedVertex(PedLights, World);
                    Colours[V] = FColor(static_cast<uint8>(FMath::RoundToInt(Lit.red * 255.f)),
                        static_cast<uint8>(FMath::RoundToInt(Lit.green * 255.f)), static_cast<uint8>(FMath::RoundToInt(Lit.blue * 255.f)), 255);
                }
            }
        });
    for (int32 Index = 0; Index < PedBodySections.Num(); ++Index)
    {
        const FCjSection& Section = PedBodySections[Index];
        if (Section.Triangles.IsEmpty())
        {
            continue;
        }
        TArray<FVector> SectionPositions, SectionNormals;
        TArray<FColor> SectionColours;
        SectionPositions.Reserve(Section.Vertices.Num());
        SectionNormals.Reserve(Section.Vertices.Num());
        SectionColours.Reserve(Section.Vertices.Num());
        for (const int32 Vertex : Section.Vertices)
        {
            SectionPositions.Add(Positions[Vertex]);
            SectionNormals.Add(Normals[Vertex]);
            SectionColours.Add(Colours[Vertex]);
        }
        CSV_CUSTOM_STAT(SaUnreal, ProcSectionsCj, 1, ECsvCustomStatOp::Accumulate);
        PedBody->UpdateMeshSection(Index, SectionPositions, SectionNormals, TArray<FVector2D>(),
            PedVertexLighting ? SectionColours : TArray<FColor>(), TArray<FProcMeshTangent>());
    }
}

void ASaBootstrapGameMode::UpdateMovingObjects()
{
    // Objects in the moving list take their physics pose; one that just left it keeps the pose
    // it came to rest in, so it is drawn once more.
    TSet<std::int32_t> Moving;
    for (const std::int32_t Entity : PedPhysicsWorld->MovingList())
    {
        if (Entity >= 0)
        {
            Moving.Add(Entity);
        }
    }
    TSet<std::int32_t> ToDraw = Moving;
    ToDraw.Append(PedMovingObjects);
    // An object CPopulation turned back into a dummy is drawn at the dummy's placement again.
    for (const std::int32_t Entity : PedDummies.converted)
    {
        ToDraw.Add(Entity);
    }
    TSet<std::int32_t> Converted;
    for (const std::int32_t Entity : PedDummies.converted)
    {
        Converted.Add(Entity);
        HiddenObjects.Remove(Entity);
        // A fresh CObject (or the dummy again) is drawn; one ObjectDamage smashed was not.
        if (const int32* StreamEntity = StreamObjectEntity.Find(Entity); StreamEntity && Streamer)
        {
            const bool* Visible = StreamObjectVisible.Find(Entity);
            Streamer->SetEntityVisible(*StreamEntity, !Visible || *Visible);
        }
    }
    PedDummies.converted.clear();
    // Objects drawn between the last two steps that are not drawn now come to rest at the pose
    // of the step before.
    for (auto It = ObjectPoses.CreateIterator(); It; ++It)
    {
        if (ToDraw.Contains(It.Key()) || (GarageState && GarageState->DoorsPosed.Contains(It.Key())))
        {
            continue; // a garage door's pose is SaBootstrapGarages.cpp's
        }
        SetObjectDrawn(It.Key(), It.Value().Current);
        It.RemoveCurrent();
    }
    for (const std::int32_t Entity : ToDraw)
    {
        FTransform Drawn;
        if (!GetObjectDrawn(Entity, Drawn))
        {
            continue;
        }
        const sa::Matrix& M = PedPhysicsWorld->ObjectMatrix(Entity);
        FTransform Target;
        if (const int32* StreamEntity = StreamObjectEntity.Find(Entity); StreamEntity && Streamer)
        {
            // The streamed world is drawn at GTA's own origin; the renderer culls at the new pose.
            Target = FSaWorldStreamer::ToUnreal(M);
            Streamer->SetEntityMatrix(*StreamEntity, M);
        }
        else
        {
            // GTA to Unreal mirrors y: each axis is mirrored and the y axis also flips sign.
            const FVector XAxis(M.right.x, -M.right.y, M.right.z);
            const FVector YAxis(-M.forward.x, M.forward.y, -M.forward.z);
            const FVector ZAxis(M.up.x, -M.up.y, M.up.z);
            const FVector Location((M.position.x - GtaOrigin.x) * 100.0, -(M.position.y - GtaOrigin.y) * 100.0,
                (M.position.z - GtaOrigin.z) * 100.0);
            const FTransform Physics(FMatrix(XAxis, YAxis, ZAxis, Location));
            Target = FTransform(Physics.GetRotation(), Location, Drawn.GetScale3D());
        }
        // DrawMovingObjects draws between the pose of the step before (where the object stood,
        // or was last drawn) and this one; a dummy that became an object again jumps.
        FObjectPose* Existing = ObjectPoses.Find(Entity);
        FObjectPose& Entry = Existing ? *Existing : ObjectPoses.Add(Entity, {Drawn, Drawn});
        Entry.Previous = Converted.Contains(Entity) ? Target : Entry.Current;
        Entry.Current = Target;
        if (Moving.Contains(Entity) && !PedMovingObjects.Contains(Entity))
        {
            UE_LOG(LogSaBootstrap, Display, TEXT("Ped: object %d starts moving."), Entity);
        }
    }
    PedMovingObjects = MoveTemp(Moving);
    // CGame::Process steps the pieces of broken objects after CWorld::Process.
    StepBreakObjects();
}

bool ASaBootstrapGameMode::GetObjectDrawn(std::int32_t Entity, FTransform& Out) const
{
    if (const int32* StreamEntity = StreamObjectEntity.Find(Entity); StreamEntity && Streamer)
    {
        Out = FSaWorldStreamer::ToUnreal(Streamer->Streaming().EntityMatrix(*StreamEntity));
        return true;
    }
    const int32* RenderIndex = ObjectRenderIndex.Find(Entity);
    if (!RenderIndex || !RenderedInstances.IsValidIndex(*RenderIndex))
    {
        return false;
    }
    const FRenderedInstance& Rendered = RenderedInstances[*RenderIndex];
    Rendered.Batch->GetInstances()->GetInstanceTransform(Rendered.Instance, Out, true);
    return true;
}

void ASaBootstrapGameMode::SetObjectDrawn(std::int32_t Entity, const FTransform& InTransform)
{
    // A smashed object of the level batches (not streamed) is drawn at zero scale.
    const FTransform Transform = HiddenObjects.Contains(Entity) && !StreamObjectEntity.Contains(Entity)
        ? FTransform(InTransform.GetRotation(), InTransform.GetTranslation(), FVector::ZeroVector)
        : InTransform;
    if (const int32* StreamEntity = StreamObjectEntity.Find(Entity); StreamEntity && Streamer)
    {
        Streamer->DrawEntity(*StreamEntity, Transform);
        return;
    }
    const int32* RenderIndex = ObjectRenderIndex.Find(Entity);
    if (RenderIndex && RenderedInstances.IsValidIndex(*RenderIndex))
    {
        const FRenderedInstance& Rendered = RenderedInstances[*RenderIndex];
        Rendered.Batch->GetInstances()->UpdateInstanceTransform(Rendered.Instance, Transform, true, true, true);
    }
}

void ASaBootstrapGameMode::DrawMovingObjects(float Alpha)
{
    for (const auto& Pair : ObjectPoses)
    {
        const FObjectPose& Pose = Pair.Value;
        const FTransform Drawn(FQuat::Slerp(Pose.Previous.GetRotation(), Pose.Current.GetRotation(), Alpha),
            FMath::Lerp(Pose.Previous.GetTranslation(), Pose.Current.GetTranslation(), static_cast<double>(Alpha)),
            Pose.Current.GetScale3D());
        SetObjectDrawn(Pair.Key, Drawn);
    }
    CSV_SCOPED_TIMING_STAT(SaUnreal, DrawBreakObjects);
    DrawBreakObjects(Alpha);
}

void ASaBootstrapGameMode::ManageDummyPopulation()
{
    // CPopulation::ManagePopulation: this frame's slice of objects and dummies around the player
    // (FindPlayerCentreOfWorld: the player's vehicle while in one). Vehicles, which
    // TestSafeForRealObject reads, are none yet; a ped out of the world is not tested.
    if (!PedPhysicsWorld)
    {
        return;
    }
    sa::DummyObjects::Inputs Population;
    const bool bInCar = PlayerInVehicle && Vehicle;
    Population.centre = bInCar ? Vehicle->Physics().matrix.position : PedPhysics.matrix.position;
    Population.ped = PedPhysicsWorld->PedRemoved() ? nullptr : &PedPhysics;
    Population.frameCounter = StepFrameCounter();
    // Bug 265: ManageDummy converts only the dummies of CGame::currArea (0x616008). Without it no
    // interior dummy became an object, and the camera's cone cast, which tests objects and not
    // dummies (CheckCameraCollisionObjects 0x41AB20), went through the door of CJ's house.
    Population.currArea = CurrArea;
    PedDummies.ManagePopulation(*PedPhysicsWorld, Population);
    ManageFlyingParts(Population.centre, Population.frameCounter);
    for (const std::int32_t Entity : PedDummies.converted)
    {
        UE_LOG(LogSaBootstrap, Display, TEXT("Population: entity %d is now a%s."), Entity,
            PedDummies.IsObject(Entity) ? TEXT("n object") : TEXT(" dummy"));
    }
}

sa::PlayerControlInputs ASaBootstrapGameMode::PedControlInputs() const
{
    sa::PlayerControlInputs In;
    In.timeStep = Timer.State().timeStep;
    In.timeInMilliseconds = Timer.State().timeInMilliseconds;
    In.cameraOrientation = PedCameraOrientation;
    In.cameraMode = PedCameraMode; // MODE_FOLLOWPED, or MODE_AIMWEAPON while aiming
    In.animGroup = PedAnimGroup;
    In.adrenalineCheat = CheatActive(sa::cheat::Adrenaline);
    In.timeCanRunMax = PlayerStats.GetFatAndMuscleModifier(7);
    In.statsHeadingChangeRate = PedStatsHeadingChangeRate;
    return In;
}

void ASaBootstrapGameMode::UpdatePed()
{
    if (!PedActor)
    {
        return;
    }
    // Getting into, sitting in and getting out of a vehicle (SaBootstrapVehicle.cpp).
    if (UpdatePedCarTask())
    {
        // CPopulation::ManagePopulation runs every frame, around the player's car now.
        if (!PedSubStep || PedSubStep->last) // once a step with the weapon tick rate's sub-steps
        {
            ManageDummyPopulation();
        }
        AbortPedDuck();
        AbortPedGun();
        AbortPedFight();
        if (!PlayerInVehicle)
        {
            // CTaskComplexEnterCar's align, door and get-in stages keep the on-foot ped state, so
            // CPlayerPed::ProcessControl still reads the pad and switches weapons (bug 210).
            PedPad.Update(StepPadState);
            PedWeaponSwitch();
        }
        if (Audio)
        {
            // CPed::ProcessControl's m_weaponAudio.Service (0x5E9524): bInVehicle stops the loop.
            Audio->PlayerWeaponService(PlayerInVehicle, false, PedWeaponSlots.Active().type);
        }
        return;
    }
    // CPad::Update: the keyboard and mouse through the player's action table as the controller
    // state (StepControls, SaBootstrapControls.cpp), or -SaTraceInput's recorded state.
    sa::ControllerState Pad = StepPadState;
    if (PedAutoWalk)
    {
        Pad.leftStickY = -128;
    }
    // CTimer::ms_fTimeStep * 0.02: the step in seconds, for the animations and the scripted inputs.
    const float StepSecondsGame = Timer.State().timeStep * 0.02f;
    if (PedAutoJump)
    {
        // Press the jump button for a tenth of every two seconds of game time.
        PedAutoJumpClock += StepSecondsGame;
        Pad.buttonSquare = FMath::Fmod(PedAutoJumpClock, 2.f) > 1.9f ? 255 : 0;
    }
    PedDuckPad(Pad);
    PedPad.Update(Pad);
    TracePad = Pad;
    // CWorld::Process: the animations first (CEntity::UpdateAnim, CTimer::ms_fTimeStep * 0.02 s),
    // then the player's on-foot task and CPed::ProcessControl, all with this step's time step:
    // the root's movement and the ped's velocity come from the same step, so the feet keep to
    // the ground.
    PedClump.Update(StepSecondsGame, true);
    {
        // CPed::PlayFootSteps runs in CPed::ProcessControl after the animation update: the bloody
        // feet's count first, then the landing foot's sound and CPed::DoFootLanded's footprint.
        if (Rate.Tick()) // once a frame: sim-rate counts 30 FPS frames (HighFpsFixes bloodyFootprints)
        {
            sa::TickBloodyFootprints(PedPhysics);
        }
        const sa::AudioFootstep Step = FSaAudio::Footstep(PedClump, PedPlayer.State().moveState,
            (PedPhysics.pedFlags[0] & sa::PedFlag::kIsStanding) != 0, false,
            (PedPhysics.pedFlags[0] & sa::gun_ped_flag::Ducking) != 0);
        if (Audio)
        {
            Audio->PlayFootstep(Step);
        }
        PedFootLanded(PedPhysics, PedClump, PedFrameParent, Step.event, TEXT("player"));
    }
    // The primary task: PlayerOnFoot, or the jump while it lives (CTaskComplexJump).
    // The primary tasks: PlayerOnFoot by default; CPedIntelligence holds the jump (primary slot)
    // and the in-air response (CTaskComplexInAirAndLand: fall, get up) while they live.
    // CTaskSimpleJetPack holds the primary slot while CJ flies (SaBootstrapJetPack.cpp).
    // The player's scripted task (a vending machine's sequence, SaScriptPlayerTasks.cpp) holds the
    // primary slot too, except for the walk of its CTaskComplexGoToPointAndStandStill.
    FSaScriptPedHost* ScriptPedHost = ScriptWorld ? ScriptWorld->PedHostPtr() : nullptr;
    const bool Tasked = PedIntelligence->HasActiveTask() || JetPackActive() ||
        (ScriptPedHost && ScriptPedHost->PlayerTaskControlsPed());
    sa::PlayerControlInputs In = PedControlInputs();
    In.inTheAir = (PedPhysics.pedFlags[0] & sa::PedFlag::kIsInTheAir) != 0;
    In.landing = (PedPhysics.pedFlags[0] & sa::PedFlag::kIsLanding) != 0;
    In.activeTaskType = PedIntelligence->ActiveTaskType();
    In.taskUseGun = PedGunTask != nullptr;
    In.taskFighting = PedFightTask != nullptr;
    In.taskDuck = PedDuckTask != nullptr;
    In.taskJetPack = JetPackActive();
    {
        sa::PedPhysicsState DuckCheck = PedPhysics;
        DuckCheck.moveState = 1; // CanPedDuck's move-state check runs after this frame's movement.
        sa::UseGunPed Ped{DuckCheck, PedWeaponSlots, PedIkState, PedClump};
        Ped.weaponSkill = PedWeaponOwner(PedWeaponSlots.Active().type).skill;
        const sa::WeaponInfo* Info = WeaponTable.Get(PedWeaponSlots.Active().type, Ped.weaponSkill);
        In.canDuck = Info && sa::DuckTask::CanPedDuck(Ped, *Info);
    }
    sa::PlayerControlOutputs Out;
    // CTaskComplexEnterCar's walk to the door replaces CTaskSimplePlayerOnFoot (SaBootstrapVehicle.cpp).
    PhoneCommandLine(); // -SaPhoneCall=<start s>,<stop s> (SaBootstrapPhone.cpp)
    if (!Tasked && PedPhoneTask)
    {
        // The scripted CTaskComplexUseMobilePhone is the active task (SaBootstrapPhone.cpp).
        StepPedPhone(In, Out);
    }
    else if (!Tasked && PedGoToCarDoor(In, Out))
    {
    }
    else if (!Tasked && PedGoToEntryExit(In, Out))
    {
        // CTaskComplexGotoDoorAndOpen of an entry/exit (SaBootstrapInteriors.cpp).
    }
    else if (!Tasked && ScriptPedHost && ScriptPedHost->PlayerTaskWalk(In, Out))
    {
        // The walk of a scripted CTaskComplexGoToPointAndStandStill (SaScriptPlayerTasks.cpp).
    }
    else if (!Tasked && PedCarRollOut(In, Out))
    {
    }
    else if (!Tasked)
    {
        // CTaskSimplePlayerOnFoot::ProcessPed: the move state, then the control for the task
        // the ped runs (PlayerControl::ProcessFrame's steps, with the weapon part in between).
        // 0x688827: the move state before it is reset; a run or a sprint, or the chainsaw's
        // sweep (move 4), keeps PlayerControlZelda in a fight.
        const bool bFightRuns = static_cast<int32>(PedPlayer.State().moveState) >= 4 ||
            (PedFightTask && PedWeaponSlots.Active().type == sa::weapon::Chainsaw && PedFightTask->currentMove == 4);
        PedPlayer.State().moveState = sa::PedMoveState::Still;
        if ((PedPhysics.pedFlags[0] & sa::gun_ped_flag::Ducking) != 0)
        {
            ControlPedDuck(false, true);
        }
        else if (PedFightTask && !bFightRuns)
        {
            // PlayerControlFighter (0x687530) instead of PlayerControlZelda: the walk stick steps
            // the fight stance or ends the fight; the move animations are the fight task's
            // (bug 256: Zelda's idle and walk clips no longer blend over the attack).
            Out.duckRequested = PedFighterControl(In);
        }
        else if (PedGunMoves())
        {
            // PlayerControlZeldaWeapon (0x687C20, sa::PlayerControlZeldaWeapon): the walk stick,
            // at most one long, steers the gun task's move animations; a first-person weapon
            // only in its camera (one player, not attached).
            sa::ZeldaWeaponInputs Zelda;
            // CCamera::Using1stPersonWeaponMode (0x50BFF0): m_PlayerWeaponMode 7, 34, 8, 51, 45, 46 or 65.
            Zelda.using1stPersonWeaponMode = PedFirstPersonMode == 7 || PedFirstPersonMode == 34 || PedFirstPersonMode == 8 ||
                PedFirstPersonMode == 51 || PedFirstPersonMode == 45 || PedFirstPersonMode == 46 || PedFirstPersonMode == 65;
            Zelda.canDuck = In.canDuck;
            const sa::ZeldaWeaponOutputs Move = sa::PlayerControlZeldaWeapon(PedGunTask.get(), PedPad, Zelda);
            if (Move.ran && PedSubStep)
            {
                // The weapon tick rate: the aim walk's own frames, the executable's ControlGunMove
                // at moveHz FPS, with SA-MP's step by default (SaBootstrapWeaponTick.cpp).
                if (PedSubStep->moveTick)
                {
                    PedGunTask->ControlGunMove(Move.moveX, Move.moveY,
                        sa::GunMoveTimeStep(PedSubStep->moveTimeStep, WeaponTick.sampGunMove));
                }
            }
            else if (Move.ran && bTraceHighFpsAimWalk)
            {
                // HighFpsFixes (sa-high-fps-fixes aiming_walk.cpp) replaces the FMUL at 0x61E0CA by
                // timeStep * (0.07 / (timeStep / (50 / 30))): 0.07 per 30 FPS frame at any rate.
                const float Ratio = In.timeStep > 0.f ? In.timeStep / (50.f / 30.f) : 1.f;
                PedGunTask->ControlGunMoveStep(Move.moveX, Move.moveY, In.timeStep * (0.07f / Ratio));
            }
            else if (Move.ran)
            {
                PedGunTask->ControlGunMove(Move.moveX, Move.moveY, In.timeStep);
            }
            Out.duckRequested = Move.duckRequested;
        }
        else
        {
            // The adapter commits cached scalars on destruction. End it before Duck's
            // direct association changes, otherwise it restores the old blend deltas.
            sa::AnimManagerMoveAnims MoveAnims(PedAnims, PedClump, PedPlayer, In.statsHeadingChangeRate);
            PedPlayer.PlayerControlZelda(PedPad, In, MoveAnims, Out);
        }
        if (Out.duckRequested)
        {
            if (static_cast<int32>(PedPlayer.State().moveState) < 6)
            {
                ControlPedDuck(true, false);
            }
        }
    }
    if (Out.statsRunning && Rate.Tick()) PlayerStats.UpdateStatsWhenRunning();
    if (Out.statsSprinting && Rate.Tick()) PlayerStats.UpdateStatsWhenSprinting();
    // A threshold crossed during movement already affects this frame's energy update.
    In.timeCanRunMax = PlayerStats.GetFatAndMuscleModifier(7);
    // ProcessPlayerWeapon and the secondary attack task (the gun task), then the heading turn of
    // CPed::ProcessControl and the energy step of CPlayerPed::ProcessControl.
    // ProcessControlInput lets CTaskSimplePlayerOnFoot process an arm-aimed instant-hit weapon.
    // The phone task is CJ's active task: CTaskSimplePlayerOnFoot's ProcessPlayerWeapon does not run.
    UpdatePedWeapons((!Tasked && !PedPhoneTask) || JetPackArmWeapon());
    ProcessPedDuckTask(); // secondary attack slot 0, duck slot 1, IK slot 3
    // CTaskSimpleIKManager::ProcessPed: the LOOK_AT slot, then the arms'.
    ProcessPlayerLookAt();
    ProcessPedArmTasks();
    if (!Tasked)
    {
        if (In.pedState != 0x37)
        {
            PedPlayer.CalculateNewHeading(In);
        }
        PedPlayer.UpdateSprintEnergy(In);
    }
    const sa::PlayerPedState& Control = PedPlayer.State();
    PedPhysics.currentRotation = Control.currentRotation;
    PedPhysics.moveState = static_cast<std::int32_t>(Control.moveState);
    // CPed::UpdatePosition turns the matrix while the ped stands; in the air the exe leaves it.
    // The step's CPed::Say contexts and ped audio events of the tasks and the damage response.
    PedJumpContext->said = -1;
    PedJumpContext->pedAudioEvent = 0;
    PedDamage.said = -1;
    PedJumpContext->in.timeStep = Timer.State().timeStep;
    PedJumpContext->in.rate = Rate;
    PedJumpContext->in.statModifier = PlayerStats.GetFatAndMuscleModifier(2);
    PedJumpContext->in.timeCanRunMax = PlayerStats.GetFatAndMuscleModifier(7);
    PedJumpContext->headZ = PedHeadZ;
    // The water: CWaterLevel with the frame's waves, the camera's front for the PC's mouse
    // steering and CStats' current lung-capacity modifier.
    PedJumpContext->control = &PedPlayer;
    PedJumpContext->damage = &PedDamage;
    const sa::WeatherState& WaterWeather = GameWeather.State();
    const sa::WaterWaveInputs Waves{Timer.State().timeInMilliseconds, 0, WaterWeather.wavyness, WaterWeather.sunGlare};
    PedJumpContext->in.water = WaterLoaded ? &Water : nullptr;
    PedJumpContext->in.waterWaves = Waves;
    PedJumpContext->in.cameraFront = PedCameraForward;
    PedJumpContext->in.airInLung = PlayerStats.GetFatAndMuscleModifier(8);
    PedPhysicsWorld->water = WaterLoaded ? &Water : nullptr;
    PedPhysicsWorld->waterWaves = Waves;
    PedJumpContext->in.timeInMilliseconds = Timer.State().timeInMilliseconds;
    // CTaskSimpleClimb: outdoors (CGame::currArea 0), current body stats, the ped's group.
    PedJumpContext->in.climb.currArea = 0;
    PedJumpContext->in.climb.fatModifier = static_cast<int32>(PlayerStats.GetFatAndMuscleModifier(0));
    PedJumpContext->in.climb.speedModifier = PlayerStats.GetFatAndMuscleModifier(1);
    PedJumpContext->in.climb.animGroup = PedAnimGroup;
    // RpAnimBlendClumpUpdateAnimations writes m_vecAnimMovingShiftLocal.
    PedPhysics.animMovingShiftLocalX = PedClump.movement.x;
    PedPhysics.animMovingShiftLocalY = PedClump.movement.y;
    PedPhysicsWorld->fallDamage.clear();
    sa::PedPhysicsFrameInput Physics;
    Physics.timeStep = Timer.State().timeStep;
    Physics.rate = Rate;
    Physics.headZ = PedHeadBreathZ;
    Physics.airInLung = PedJumpContext->in.airInLung;
    Physics.timeInMilliseconds = Timer.State().timeInMilliseconds;
    // Bug 250: the gun task ran above, before this frame's CPed::ProcessControl, which clears
    // bTestForBlockedPositions before CPedIntelligence::Process (0x5E92CD); the flag it set goes
    // in again after the clear, and the collision tests ms_colModelPed2 for blocked arms.
    Physics.testForBlockedPositions = (PedPhysics.pedFlags[2] & sa::PedFlag::kTestForBlockedPositions) != 0;
    // 0x5E25D3: aiming an arm-aimed weapon in MODE_AIMWEAPON, the player meets the collision
    // turned to the active camera's heading.
    PedPhysics.blockedTestHeading = -1001.f;
    if (PedCameraMode == 53 && PedGunTask && PedGunTask->weaponInfo &&
        PedGunTask->weaponInfo->Has(sa::weapon_flag::AimWithArm))
    {
        PedPhysics.blockedTestHeading = static_cast<float>(
            std::atan2(-static_cast<double>(PedAimCamera.front.x), static_cast<double>(PedAimCamera.front.y)));
    }
    // CWorld::Process over the moving list: the ped and every object that moves, against the
    // vehicles as their last step left them (SyncPedVehicles; docs/notes/ped-vehicles.ru.md).
    SyncPedVehicles();
    PedJumpContext->in.frameCounter = StepFrameCounter();
    SyncPedIgnoredVehicle(PedPhysics, *PedJumpContext);
    PedPhysicsWorld->ProcessWorldFrame(PedPhysics, Physics, [&](sa::PedPhysicsState& Ped, sa::PedPhysicsFrameInput& Frame) {
        // CPedIntelligence::Process: the in-air event scan, then the tasks.
        PedIntelligence->Process(*PedJumpContext);
        StepJetPack(Ped, Frame); // CTaskSimpleJetPack::ProcessPed in the primary slot
        if (Tasked || PedIntelligence->HasActiveTask() || JetPackActive())
        {
            // PlayerOnFoot did not run: CPed::ProcessControl's heading turn and sprint energy.
            sa::PlayerControlInputs Turn = In;
            Turn.inTheAir = (Ped.pedFlags[0] & sa::PedFlag::kIsInTheAir) != 0;
            Turn.landing = (Ped.pedFlags[0] & sa::PedFlag::kIsLanding) != 0;
            PedPlayer.CalculateNewHeading(Turn);
            PedPlayer.UpdateSprintEnergy(Turn);
            Ped.currentRotation = PedPlayer.State().currentRotation;
        }
        // The player's scripted task's ProcessPed: CTaskSimpleSlideToCoord writes the shift.
        if (ScriptPedHost)
        {
            ScriptPedHost->PlayerTaskStep();
        }
        // The head of CPed::CalculateNewVelocity: the animation shift into the world.
        const sa::PedAnimShift Shift = sa::PedAnimShiftToWorld(PedClump.movement.x, PedClump.movement.y,
            Ped.matrix.right, Ped.matrix.forward, Ped.groundNormal);
        Frame.rootShiftX = Shift.x;
        Frame.rootShiftY = Shift.y;
    });
    if (PedJumpContext->jumpLaunched)
    {
        // CTaskSimpleJump::Launch's bloody footprints under both feet.
        PedJumpContext->jumpLaunched = false;
        PedJumpBloodyFootprints(PedPhysics, PedClump, PedFrameParent, TEXT("player"));
    }
    ApplyPedVehicles();
    PedSafeBeforeVehicles = (PedPhysics.entityFlags & sa::PedEntityFlag::kIsInSafePosition) != 0;
    if (Out.jumpRequested)
    {
        // PlayerControlZelda's SetTask: the jump's first ProcessPed runs next frame.
        PedIntelligence->StartJump(*PedJumpContext);
        UE_LOG(LogSaBootstrap, Display, TEXT("Ped: jump at %.2f, %.2f, %.2f."), PedPhysics.matrix.position.x,
            PedPhysics.matrix.position.y, PedPhysics.matrix.position.z);
    }
    const std::int32_t TaskType = PedIntelligence->ActiveTaskType();
    if (TaskType != PedLastTaskType)
    {
        UE_LOG(LogSaBootstrap, Display, TEXT("Ped: active task 0x%X at %.2f, %.2f, %.2f."), TaskType,
            PedPhysics.matrix.position.x, PedPhysics.matrix.position.y, PedPhysics.matrix.position.z);
        PedLastTaskType = TaskType;
    }
    // CPed::ProcessEntityCollision: each landing's CEventDamage, its damage response (health,
    // death) and the ped's event group; CEventHandler answers it next frame.
    const float HealthBefore = PedPhysics.health;
    PedIntelligence->ReceiveLandingDamage(*PedJumpContext, PedDamage);
    if (Audio)
    {
        Audio->PlayerTaskAudio(PedJumpContext->pedAudioEvent, PedJumpContext->said, PedDamage.said);
        // CPed::ProcessControl's m_weaponAudio.Service (0x5E9524).
        sa::PedJumpTask::SwimState Swim;
        const auto* Tree = PedIntelligence->PersistentTask();
        Audio->PlayerWeaponService(PlayerInVehicle, Tree && Tree->Swim(Swim), PedWeaponSlots.Active().type);
    }
    {
        // Each change of CTaskSimpleSwim::m_nSwimState (-1: not swimming) with the height and the
        // breath, for the swim scenarios (docs/notes/ped-water.ru.md).
        static int32 LastSwimState = -1;
        sa::PedJumpTask::SwimState Swim;
        const auto* Tree = PedIntelligence->PersistentTask();
        const int32 SwimState = Tree && Tree->Swim(Swim) ? static_cast<int32>(Swim.state) : -1;
        if (SwimState != LastSwimState)
        {
            UE_LOG(LogSaBootstrap, Display, TEXT("Swim: state %d -> %d at z %.2f, breath %.0f."), LastSwimState,
                SwimState, PedPhysics.matrix.position.z, PedPhysics.breath);
            LastSwimState = SwimState;
        }
    }
    if (!PedSubStep || PedSubStep->last) // CPopulation::ManagePopulation once a step with sub-steps
    {
        ManageDummyPopulation();
    }
    if (PedPhysics.health != HealthBefore)
    {
        UE_LOG(LogSaBootstrap, Display, TEXT("Ped: fall damage, health %.1f -> %.1f."), HealthBefore, PedPhysics.health);
    }
    if (PedJumpContext->deathEvent)
    {
        // CEventDeath: its response sets PEDSTATE_DEAD next step and CGameLogic::Update wastes the
        // player (StepGameLogic, SaBootstrapPlayerDeath.cpp).
        UE_LOG(LogSaBootstrap, Display, TEXT("Ped: dead at %.2f, %.2f, %.2f."), PedPhysics.matrix.position.x,
            PedPhysics.matrix.position.y, PedPhysics.matrix.position.z);
        PedJumpContext->deathEvent = false;
        PlayerDeath().DeathEventPending = true;
    }
    for (std::uint8_t I = 0; I < PedPhysics.numEntitiesCollided && I < PedPhysics.collidedEntities.size(); ++I)
    {
        const std::int32_t Hit = PedPhysics.collidedEntities[I];
        if (Hit >= 0 && Collision.KindAt(Hit) == sa::CollisionWorld::EntityKind::Object && !PedObjectsTouched.Contains(Hit))
        {
            PedObjectsTouched.Add(Hit);
            UE_LOG(LogSaBootstrap, Display, TEXT("Ped: touched object %d at %.2f, %.2f, %.2f."), Hit,
                PedPhysics.matrix.position.x, PedPhysics.matrix.position.y, PedPhysics.matrix.position.z);
        }
    }
    // Standing on a turning object turns the ped too (UpdatePosition): back to PlayerControl.
    PedPlayer.State().currentRotation = PedPhysics.currentRotation;
    // CObject::ObjectDamage calls of this step (ObjectDamage ran in the collision code).
    HandleObjectDamage();
    PedPhysicsWorld->windowCollisions.clear();
    PedPhysicsWorld->objectEffects.clear();
    UpdateMovingObjects();
    PedHeading = PedPlayer.State().currentRotation;
    ReportPlayerAgainstPeds();

    // IKChainManager_c::Update: the look-at's chain (slot 0), then the arms' chains turn the
    // frames the pose is taken from.
    UpdatePlayerLookAtChain();
    UpdatePedArmChains();
    SnapshotPed();
    // CPedIntelligence::ProcessAfterPreRender: the gun task's shots from the new pose's bones.
    PedGunAfterPose();
}

namespace {
// The climb task's camera hooks for a drawn frame between two steps: the target is the steps'
// interpolated one (FPedPose::CameraTarget); the stick modifier is the task's.
struct FDrawnClimbHooks final : sa::PedClimbCameraHooks
{
    using sa::PedClimbCameraHooks::PedClimbCameraHooks;
    TOptional<sa::Vector3> Target;
    void ClimbCameraTargetPos(sa::Vector3& Out) override
    {
        if (Target)
        {
            Out = *Target;
            return;
        }
        sa::PedClimbCameraHooks::ClimbCameraTargetPos(Out);
    }
};
}

void ASaBootstrapGameMode::SnapshotPed()
{
    // The step's pose: the clump's local frames, the ped's position and drawn rotation.
    FPedPose Pose;
    const int32 FrameCount = PedClump.frames.size();
    Pose.Rotations.SetNum(FrameCount);
    Pose.Translations.SetNum(FrameCount);
    TArray<FTransform> Global;
    Global.SetNum(FrameCount);
    for (int32 I = 0; I < FrameCount; ++I)
    {
        const sa::AnimBlendFrame& Frame = PedClump.frames[I];
        Pose.Rotations[I] = FQuat(Frame.rotation.x, Frame.rotation.y, Frame.rotation.z, Frame.rotation.w);
        Pose.Translations[I] = FVector(Frame.translation.x, Frame.translation.y, Frame.translation.z);
        const FTransform Local(Pose.Rotations[I], Pose.Translations[I]);
        Global[I] = PedFrameParent[I] < 0 ? Local : Local * Global[PedFrameParent[I]];
        if (Frame.boneId == 5) // BONE_HEAD, for CPed::GetBonePosition next step
        {
            const sa::Matrix& M = PedPhysics.matrix;
            const FVector H = Global[I].GetTranslation();
            PedHeadZ = M.position.z + static_cast<float>(H.X) * M.right.z + static_cast<float>(H.Y) * M.forward.z +
                static_cast<float>(H.Z) * M.up.z;
            // GetTransformedBonePosition((0, 0, 0.1), BONE_HEAD): 0.1 m along the bone's own z.
            const FVector B = Global[I].TransformPosition(FVector(0.0, 0.0, 0.1));
            PedHeadBreathZ = M.position.z + static_cast<float>(B.X) * M.right.z + static_cast<float>(B.Y) * M.forward.z +
                static_cast<float>(B.Z) * M.up.z;
        }
    }
    const sa::Vector3& P = PedPhysics.matrix.position;
    Pose.Position = FVector(P.x, P.y, P.z);
    // CTaskSimpleSwim::ApplyRollAndPitch (0x68A8E0): the drawn matrix turns about its y axis by
    // m_fTurningRotationY, then about x by m_fRotationX (the torso twist is not ported).
    Pose.Rotation = FQuat(FVector::ZAxisVector, PedHeading);
    // CPed::SetPedPositionInCar copies the vehicle's whole matrix: the seated ped leans with it.
    // So do CTaskSimpleCarWaitToSlowDown and CTaskSimpleCarJumpOut while in the seat.
    // In the step CJ sat down (bug 271) he is drawn as the get-in left him.
    const bool bSeated = Vehicle && VehicleSession && PlayerInVehicle && !VehicleSession->SeatedThisStep;
    if (bSeated && !Vehicle->Model().IsBike &&
        (VehicleSession->CarTask == ESaCarTask::Driving || VehicleSession->CarTask == ESaCarTask::WaitToSlowDown ||
         VehicleSession->CarTask == ESaCarTask::JumpOut))
        Pose.Rotation = GtaTransform(PedPhysics.matrix).GetRotation();
    if (bSeated && Vehicle->Model().IsBike &&
        VehicleSession->CarTask == ESaCarTask::Driving)
    {
        Pose.Rotation = GtaTransform(PedPhysics.matrix).GetRotation();
        Pose.bBikeRider = true;
        Pose.BikeChassis = GtaTransform(Vehicle->RiderChassisMatrix());
        Pose.RiderAnims = VehicleSession->RiderAnims;
    }
    {
        const sa::PedJumpTask* Tree = PedIntelligence->PersistentTask();
        sa::PedJumpTask::SwimState Swim;
        if (Tree && Tree->Swim(Swim))
        {
            Pose.Rotation = Pose.Rotation * FQuat(FVector::YAxisVector, Swim.turningRotationY) *
                FQuat(FVector::XAxisVector, Swim.rotationX);
        }
    }
    // The camera's target as CCam::Process reads it after CWorld::Process (0x527332): with a climb
    // task, CTaskSimpleClimb::GetCameraTargetPos of this step's handhold and animation time.
    Pose.CameraTarget = Pose.Position;
    if (PedIntelligence && PedPhysicsWorld)
    {
        const sa::PedJumpTask* ActiveTree = PedIntelligence->PhysicalTask() ? PedIntelligence->PhysicalTask()
            : PedIntelligence->ResponseTask() ? PedIntelligence->ResponseTask()
            : PedIntelligence->PersistentTask() ? PedIntelligence->PersistentTask() : PedIntelligence->PrimaryTask();
        Pose.bClimbing = sa::PedClimbActive(ActiveTree);
        if (Pose.bClimbing)
        {
            sa::Vector3 Target = PedPhysics.matrix.position;
            sa::PedClimbCameraHooks(ActiveTree, PedPhysics, *PedPhysicsWorld).ClimbCameraTargetPos(Target);
            Pose.CameraTarget = FVector(Target.x, Target.y, Target.z);
        }
    }
    Pose.bValid = true;
    // A jump of more than 5 m (a respawn or a placement) is not drawn as a slide.
    const bool Teleported = PedPoseCurrent.bValid &&
        (FVector::DistSquared(PedPoseCurrent.Position, Pose.Position) > 25.0 ||
            PedPoseCurrent.Rotations.Num() != FrameCount);
    PedPosePrevious = PedPoseCurrent.bValid && !Teleported ? MoveTemp(PedPoseCurrent) : Pose;
    PedPoseCurrent = MoveTemp(Pose);
}

void ASaBootstrapGameMode::DrawPed(float Alpha)
{
    if (!PedActor || !PedPoseCurrent.bValid)
    {
        return;
    }
    // The pose between the last two steps: each frame's rotation slerped, its translation,
    // the ped's position and rotation likewise.
    const FPedPose& From = PedPosePrevious;
    const FPedPose& To = PedPoseCurrent;
    const double T = Alpha;
    if (PedActor)
    {
        PedActor->SetActorHiddenInGame(PlayerDrawHidden());
    }
    // Bones as the exe skins them (RpHAnimHierarchyUpdateMatrices, 0x7C78A0): the global pose
    // G = local key * parent G, the root's parent being the ped's frame, and the skin matrix
    // S = inverse bind * G. Unreal skins with reference^-1 * U, so U = reference * S.
    const int32 FrameCount = To.Rotations.Num();
    TArray<FTransform> Global;
    Global.SetNum(FrameCount);
    TArray<FTransform> Skin;
    Skin.SetNum(FrameCount);
    for (int32 I = 0; I < FrameCount; ++I)
    {
        const FTransform Local(FQuat::Slerp(From.Rotations[I], To.Rotations[I], T).GetNormalized(),
            FMath::Lerp(From.Translations[I], To.Translations[I], T));
        Global[I] = PedFrameParent[I] < 0 ? Local : Local * Global[PedFrameParent[I]];
    }
    const FVector Position = FMath::Lerp(From.Position, To.Position, T);
    FQuat GtaRotation = FQuat::Slerp(From.Rotation, To.Rotation, T).GetNormalized();
    if (bCameraAimHeadingSet)
    {
        // CCam::Process_AimWeapon set the ped's heading this frame (after the world, before
        // the frame is drawn): the drawn ped faces it, not the heading between the steps.
        const FVector Forward = GtaRotation.RotateVector(FVector::YAxisVector);
        const float Drawn = std::atan2(-static_cast<float>(Forward.X), static_cast<float>(Forward.Y));
        GtaRotation = (FQuat(FVector::ZAxisVector, FMath::FindDeltaAngleRadians(Drawn, CameraAimHeading)) * GtaRotation).GetNormalized();
    }
    DrawnPedPosition = {static_cast<float>(Position.X), static_cast<float>(Position.Y), static_cast<float>(Position.Z)};
    {
        const FVector Forward = GtaRotation.RotateVector(FVector::YAxisVector);
        DrawnPedHeading = std::atan2(-static_cast<float>(Forward.X), static_cast<float>(Forward.Y));
    }
    if (PedBody)
    {
        // CPed::PreRenderAfterTest: the player model's breast bones follow the upper arms
        // (CPed::ShoulderBoneRotation) before the skin is drawn.
        const auto Bones = sa::PedBones();
        const auto FrameOf = [&](int BoneId)
        {
            for (int32 I = 0; I < static_cast<int32>(Bones.size()); ++I)
            {
                if (Bones[I].boneId == BoneId)
                {
                    return I;
                }
            }
            return static_cast<int32>(INDEX_NONE);
        };
        for (const auto& [Breast, UpperArm, Clavicle] : {std::array<int, 3>{302, 32, 31}, std::array<int, 3>{301, 22, 21}})
        {
            const int32 B = FrameOf(Breast), U = FrameOf(UpperArm), C = FrameOf(Clavicle);
            if (B != INDEX_NONE && U != INDEX_NONE && C != INDEX_NONE)
            {
                Global[B] = GtaTransform(sa::ShoulderBoneMatrix(GtaRwMatrix(Global[U]), GtaRwMatrix(Global[C])));
            }
        }
    }
    ApplyBikeRiderHands(Global, FTransform(GtaRotation, Position), Alpha);
    {
        // BONE_ROOT and BONE_SPINE1 in the world (GTA metres), as CPed::GetBonePosition reads
        // them for the shadow of PreRenderAfterTest (SaBootstrapPedShadows.cpp).
        const FTransform PedFrame(GtaRotation, Position);
        bool bRoot = false, bSpine = false;
        for (int32 I = 0; I < FrameCount && I < static_cast<int32>(PedClump.frames.size()); ++I)
        {
            const std::int32_t BoneId = PedClump.frames[I].boneId;
            if (BoneId == 0 || BoneId == 3)
            {
                const FVector W = (Global[I] * PedFrame).GetLocation();
                const sa::Vector3 V{static_cast<float>(W.X), static_cast<float>(W.Y), static_cast<float>(W.Z)};
                (BoneId == 0 ? DrawnPedRootBone : DrawnPedSpine1) = V;
                (BoneId == 0 ? bRoot : bSpine) = true;
            }
        }
        DrawnPedBonesSet = bRoot && bSpine;
    }
    for (int32 I = 0; I < FrameCount; ++I)
    {
        Skin[I] = PedInverseBind[I] * Global[I];
    }
    if (PedBody)
    {
        if (FParse::Param(SaCommandLine(), TEXT("SaCjBindPose")))
        {
            // Diagnostics: the body in its bind pose (every skin matrix identity).
            for (FTransform& S : Skin)
            {
                S = FTransform::Identity;
            }
        }
        SkinCjBody(Skin, GtaRotation);
        PlaceWeaponModel(Global);
        PlaceJetPackModel(Global);
    }
    if (PedMesh)
    {
        const FReferenceSkeleton& Skeleton = PedMesh->GetSkinnedAsset()->GetRefSkeleton();
        TArray<FTransform> Component = PedReferenceComponent;
        TArray<bool> Driven;
        Driven.Init(false, Component.Num());
        for (int32 I = 0; I < FrameCount; ++I)
        {
            const int32 Bone = PedFrameBones[I];
            if (Bone != INDEX_NONE)
            {
                Component[Bone] = PedReferenceComponent[Bone] * GtaToUnreal(Skin[I]);
                Driven[Bone] = true;
            }
        }
        for (int32 Bone = 0; Bone < Component.Num(); ++Bone)
        {
            const int32 Parent = Skeleton.GetParentIndex(Bone);
            if (!Driven[Bone] && Parent != INDEX_NONE)
            {
                Component[Bone] = PedMesh->BoneSpaceTransforms[Bone] * Component[Parent];
            }
            PedMesh->BoneSpaceTransforms[Bone] = Parent == INDEX_NONE
                ? Component[Bone] : Component[Bone].GetRelativeTransform(Component[Parent]);
        }
        PedMesh->MarkRefreshTransformDirty();
    }
    // The ped's frame in Unreal: GTA positions mirror y, the heading turns the other way.
    const FTransform Drawn = GtaToUnreal(FTransform(GtaRotation,
        FVector(Position.X - GtaOrigin.x, Position.Y - GtaOrigin.y, Position.Z - GtaOrigin.z)));
    PedActor->SetActorLocationAndRotation(Drawn.GetTranslation(), Drawn.GetRotation());
}

void ASaBootstrapGameMode::StartPedSkinRead(int32 Model)
{
    const FString* Name = Streamed->PedModelNames.Find(Model);
    // A model already tried (valid or not) has its skin; SpawnAmbientPed adds the entry just
    // before it asks, so an untried entry still starts the read (a script's CREATE_CHAR of a model
    // the population never streamed, such as Ammu-Nation's salesman).
    const FStreamedState::FAmbientPedModel* Tried = Streamed->AmbientPedModels.Find(Model);
    if (!Name || Streamed->PedSkinReads.Contains(Model) || (Tried && (Tried->bValid || !Tried->SkinBones.empty())))
    {
        return;
    }
    const FString Path = FPaths::Combine(Streamed->ContentRoot, TEXT("peds"), *Name + TEXT(".glb"));
    Streamed->PedSkinReads.Add(Model, Async(EAsyncExecution::ThreadPool, [Path]()
    {
        TSharedPtr<FPedSkinRead> Read = MakeShared<FPedSkinRead>();
        Read->bOk = SaLoadGltfRestPose(Path, Read->Rest, Read->BoneNodes, Read->Error) &&
            SaLoadGltfSkin(Path, Read->Joints, Read->Error);
        return Read;
    }));
}

AActor* ASaBootstrapGameMode::SpawnAmbientPed(const sa::PopulationPed& Ped, USkeletalMesh* Mesh, int32 InCarAnim, bool bAddToPedWorld,
    int32 InCarGroup)
{
    CSV_SCOPED_TIMING_STAT(SaUnreal, SpawnAmbientPed);
    SA_SYSTEM_SCOPE(Peds);
    CSV_CUSTOM_STAT(SaUnreal, AmbientPedsSpawned, 1, ECsvCustomStatOp::Accumulate);
    // The model's skin, once: the 32 ped bones in HAnim order with the GLB's inverse binds, as
    // for the player's clump, and the cooked mesh's bone for each.
    FStreamedState::FAmbientPedModel& Model = Streamed->AmbientPedModels.FindOrAdd(Ped.model);
    if (!Model.bValid && Model.SkinBones.empty())
    {
        // The read started with the model's mesh (StartPedSkinRead); waited for if it has not
        // finished yet.
        StartPedSkinRead(Ped.model);
        TSharedPtr<FPedSkinRead> Read;
        if (TFuture<TSharedPtr<FPedSkinRead>>* Pending = Streamed->PedSkinReads.Find(Ped.model))
        {
            Read = Pending->Get();
            Streamed->PedSkinReads.Remove(Ped.model);
        }
        if (!Read)
        {
            Read = MakeShared<FPedSkinRead>();
        }
        const TMap<int32, FString>& BoneNodes = Read->BoneNodes;
        const TArray<FSaSkinJoint>& Joints = Read->Joints;
        FString Error = Read->Error;
        const auto Bones = sa::PedBones();
        bool Ok = Read->bOk;
        const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
        for (const sa::PedBone& Bone : Bones)
        {
            const FSaSkinJoint* Joint =
                Ok ? Joints.FindByPredicate([&](const FSaSkinJoint& J) { return J.BoneId == Bone.boneId; }) : nullptr;
            if (!Joint)
            {
                Ok = false;
                break;
            }
            sa::AnimSkinBone Skin;
            Skin.boneId = Bone.boneId;
            for (int32 I = 0; I < static_cast<int32>(Bones.size()); ++I)
            {
                if (Bones[I].boneId == Bone.parentBoneId)
                {
                    Skin.parent = I;
                }
            }
            Skin.inverseBind = sa::RwMatrixFromGltf(Joint->InverseBind, Joint->InverseBindFlags);
            Model.SkinBones.push_back(Skin);
            Model.FrameParent.Add(Skin.parent);
            Model.InverseBind.Add(GtaTransform(Skin.inverseBind));
            const FString* Node = BoneNodes.Find(Bone.boneId);
            Model.FrameBones.Add(Node ? Skeleton.FindBoneIndex(FName(*Node->Replace(TEXT(" "), TEXT("-")))) : INDEX_NONE);
        }
        if (Ok)
        {
            const TArray<FTransform>& RefPose = Skeleton.GetRefBonePose();
            Model.ReferenceComponent.SetNum(RefPose.Num());
            for (int32 Bone = 0; Bone < RefPose.Num(); ++Bone)
            {
                const int32 Parent = Skeleton.GetParentIndex(Bone);
                Model.ReferenceComponent[Bone] =
                    Parent == INDEX_NONE ? RefPose[Bone] : RefPose[Bone] * Model.ReferenceComponent[Parent];
            }
        }
        else
        {
            UE_LOG(LogSaBootstrap, Warning, TEXT("Population: ped model %d has no usable skin: %s"), Ped.model, *Error);
            Model.SkinBones.assign(1, sa::AnimSkinBone{}); // not tried again
        }
        Model.bValid = Ok;
    }
    if (!Model.bValid)
    {
        return nullptr;
    }
    AActor* Actor = GetWorld()->SpawnActor<AActor>();
    if (!Actor)
    {
        return nullptr;
    }
    UPoseableMeshComponent* PoseMesh = NewObject<UPoseableMeshComponent>(Actor);
    PoseMesh->SetSkinnedAssetAndUpdate(Mesh);
    Actor->SetRootComponent(PoseMesh);
    MarkNoPedShadow(*PoseMesh);
    SaRenderOnly(*PoseMesh);
    PoseMesh->RegisterComponent();
    SaSunLight::Track(*PoseMesh);
    // CPed::SetModelIndex: the clump with the model's group, standing idle until it walks.
    TUniquePtr<FStreamedState::FAmbientPed> Ambient = MakeUnique<FStreamedState::FAmbientPed>();
    Ambient->Model = Ped.model;
    Ambient->Mesh = PoseMesh;
    Ambient->Clump.InitSkinned(Model.SkinBones);
    const int32 Group = Streamed->PedModelAnimGroups.FindRef(Ped.model);
    if (InCarAnim >= 0)
    {
        if (!PedAnims.BlendAnimation(Ambient->Clump, InCarGroup, InCarAnim, 1000.f))
        {
            UE_LOG(LogSaBootstrap, Error, TEXT("Traffic: missing in-car animation %d of group %d; model %d not drawn."),
                InCarAnim, InCarGroup, Ped.model);
            Actor->Destroy();
            return nullptr;
        }
        // CCarEnterExit::AddInCarAnim -> CPed::StopNonPartialAnims (0x5DED10).
        for (auto& Association : Ambient->Clump.associations)
            if (!(Association.flags & sa::kAnimPartial)) Association.flags &= ~sa::kAnimPlaying;
    }
    else if (!PedAnims.AddAnimation(Ambient->Clump, Group, sa::move_anim::Idle))
    {
        PedAnims.AddAnimation(Ambient->Clump, sa::move_anim::GroupDefault, sa::move_anim::Idle);
    }
    Streamed->AmbientPeds.Add(Ped.id, MoveTemp(Ambient));
    if (InCarAnim < 0 && bAddToPedWorld)
    {
        // CWorld::Add of the new ped (a car's occupant is in no ped list).
        CreateAmbientPedPhysics(Ped, false);
    }
    return Actor;
}

void ASaBootstrapGameMode::StepAmbientPed(const sa::PopulationPed& Ped, bool bWalking, float StepSeconds)
{
    TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed->AmbientPeds.Find(Ped.id);
    if (!Found)
    {
        return;
    }
    FStreamedState::FAmbientPed& Ambient = **Found;
    // CPed::SetMoveAnim: the group's walk or idle blended in at 4 per time step unit, then
    // CEntity::UpdateAnim (the clip's root movement is extracted and not applied).
    if (bWalking != Ambient.bWalking)
    {
        Ambient.bWalking = bWalking;
        const int32 Group = Streamed->PedModelAnimGroups.FindRef(Ped.model);
        const std::int32_t Anim = bWalking ? sa::move_anim::Walk : sa::move_anim::Idle;
        if (!PedAnims.BlendAnimation(Ambient.Clump, Group, Anim, 4.f))
        {
            PedAnims.BlendAnimation(Ambient.Clump, sa::move_anim::GroupDefault, Anim, 4.f);
        }
    }
    // CTaskSimpleIKManager::ProcessPed (the ped's secondary IK task), the animation, then
    // IKChainManager_c::Update turns the head before the pose is taken (SaBootstrapIkLookAt.cpp).
    ProcessAmbientPedLookAt(Ambient);
    Ambient.Clump.Update(StepSeconds);
    UpdateAmbientPedLookAtChain(Ambient, Ped);
    SnapshotAmbientPed(Ped);
}

// The step's pose of an ambient ped for DrawAmbientPeds: the clump's frames and the ped's place.
void ASaBootstrapGameMode::SnapshotAmbientPed(const sa::PopulationPed& Ped)
{
    TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed->AmbientPeds.Find(Ped.id);
    if (!Found)
    {
        return;
    }
    FStreamedState::FAmbientPed& Ambient = **Found;
    const int32 FrameCount = static_cast<int32>(Ambient.Clump.frames.size());
    // The last step's pose becomes the previous one; the arrays swap and keep their memory.
    Swap(Ambient.PreviousRotations, Ambient.CurrentRotations);
    Swap(Ambient.PreviousTranslations, Ambient.CurrentTranslations);
    Ambient.CurrentRotations.SetNum(FrameCount, EAllowShrinking::No);
    Ambient.CurrentTranslations.SetNum(FrameCount, EAllowShrinking::No);
    for (int32 I = 0; I < FrameCount; ++I)
    {
        const sa::AnimBlendFrame& Frame = Ambient.Clump.frames[I];
        Ambient.CurrentRotations[I] = FQuat(Frame.rotation.x, Frame.rotation.y, Frame.rotation.z, Frame.rotation.w);
        Ambient.CurrentTranslations[I] = FVector(Frame.translation.x, Frame.translation.y, Frame.translation.z);
    }
    Ambient.PreviousPosition = Ambient.CurrentPosition;
    Ambient.PreviousRotation = Ambient.CurrentRotation;
    Ambient.CurrentPosition = FVector(Ped.position.x, Ped.position.y, Ped.position.z);
    Ambient.CurrentRotation = FQuat(FVector::ZAxisVector, Ped.heading);
    if (!Ambient.bPose || Ambient.PreviousRotations.Num() != FrameCount ||
        FVector::DistSquared(Ambient.PreviousPosition, Ambient.CurrentPosition) > 25.0)
    {
        // The first pose (or a jump) is not drawn as a slide.
        Ambient.PreviousRotations = Ambient.CurrentRotations;
        Ambient.PreviousTranslations = Ambient.CurrentTranslations;
        Ambient.PreviousPosition = Ambient.CurrentPosition;
        Ambient.PreviousRotation = Ambient.CurrentRotation;
    }
    Ambient.bPose = true;
}

void ASaBootstrapGameMode::DrawAmbientPeds(float Alpha)
{
    if (!Streamed)
    {
        return;
    }
    // As DrawPed does for a poseable model: the pose between the last two steps, the skin
    // matrices S = inverse bind * G, and Unreal's bones U = reference * S. The bones of each ped
    // are worked out on worker threads into its own component's BoneSpaceTransforms (no other
    // state is touched there), then the components are updated on the game thread in the map's
    // order (bug 254). -SaPedPoseSerial: one thread (diagnostic).
    int32 Posed = 0;
    TMap<int32, int32>& AmbientAlpha = AmbientAlphaScratch;
    AmbientAlpha.Reset();
    for (const sa::PopulationPed& Ped : Streamed->PedPopulation.Peds())
    {
        AmbientAlpha.Add(Ped.id, Ped.alpha);
    }
    struct FPoseJob
    {
        int32 Id;
        FStreamedState::FAmbientPed* Ambient;
        UPoseableMeshComponent* Mesh;
        const FStreamedState::FAmbientPedModel* Model;
        const FReferenceSkeleton* Skeleton;
        bool bHeadRemoved;
        bool bBones; // false: the bones keep the last frame's pose (-SaPedFarPoseRate)
    };
    // Deviation (docs/notes/frame-physics-pools.ru.md), off by default: Unreal's update rate
    // optimisation for far peds. -SaPedFarPoseRate=<n> poses the bones of a ped farther than
    // -SaPedFarPoseDistance=<m> (50) from the camera on every n-th drawn frame only (staggered by
    // its id); its position and heading still follow every frame. The game's state is untouched.
    struct FFarPose
    {
        uint32 Rate = 1;
        double DistanceSquared = 0.0;
    };
    static TSaPerRunOnce<FFarPose> FarPoseOnce;
    const FFarPose& FarPose = FarPoseOnce.Get([]
        {
            FFarPose Out;
            float Metres = 50.f;
            FParse::Value(SaCommandLine(), TEXT("SaPedFarPoseRate="), Out.Rate);
            FParse::Value(SaCommandLine(), TEXT("SaPedFarPoseDistance="), Metres);
            Out.Rate = FMath::Max(Out.Rate, 1u);
            Out.DistanceSquared = FMath::Square(static_cast<double>(Metres) * 100.0);
            if (Out.Rate > 1)
            {
                UE_LOG(LogSaBootstrap, Display, TEXT("Population: peds farther than %.0f m pose their bones every %u drawn frames (deviation, -SaPedFarPoseRate)."),
                    Metres, Out.Rate);
            }
            return Out;
        });
    FVector FarPoseCamera = FVector::ZeroVector;
    if (FarPose.Rate > 1)
    {
        if (const APlayerController* Controller = GetWorld()->GetFirstPlayerController())
        {
            if (Controller->PlayerCameraManager)
            {
                FarPoseCamera = Controller->PlayerCameraManager->GetCameraLocation();
            }
        }
    }
    TArray<FPoseJob, TInlineAllocator<64>> Jobs;
    for (auto& Pair : Streamed->AmbientPeds)
    {
        FStreamedState::FAmbientPed& Ambient = *Pair.Value;
        UPoseableMeshComponent* PoseMesh = Ambient.Mesh.Get();
        const FStreamedState::FAmbientPedModel* Model = Streamed->AmbientPedModels.Find(Ambient.Model);
        if (!PoseMesh || !Model || !Ambient.bPose)
        {
            continue;
        }
        const sa::PedPhysicsState* PedState = AmbientPedState(Pair.Key);
        const bool bBones = FarPose.Rate <= 1 ||
            (GFrameCounter + static_cast<uint64>(Pair.Key)) % FarPose.Rate == 0 ||
            FVector::DistSquared(PoseMesh->GetComponentLocation(), FarPoseCamera) <= FarPose.DistanceSquared;
        Jobs.Add({Pair.Key, &Ambient, PoseMesh, Model, &PoseMesh->GetSkinnedAsset()->GetRefSkeleton(),
            PedState && sa::HeadRemoved(*PedState), bBones});
    }
    static TSaPerRunOnce<bool> SerialOnce;
    const bool bSerial = SerialOnce.Get([] { return FParse::Param(SaCommandLine(), TEXT("SaPedPoseSerial")); });
    ParallelFor(TEXT("SaAmbientPedPoses"), Jobs.Num(), 1, [&Jobs, Alpha](int32 J)
        {
            const FPoseJob& Job = Jobs[J];
            if (!Job.bBones)
            {
                return;
            }
            FStreamedState::FAmbientPed& Ambient = *Job.Ambient;
            const FStreamedState::FAmbientPedModel* Model = Job.Model;
            UPoseableMeshComponent* PoseMesh = Job.Mesh;
            thread_local TArray<FTransform> Global, Component;
            thread_local TArray<bool> Driven;
            const int32 FrameCount = Ambient.CurrentRotations.Num();
            Global.SetNum(FrameCount);
            for (int32 I = 0; I < FrameCount; ++I)
            {
                const FTransform Local(FQuat::Slerp(Ambient.PreviousRotations[I], Ambient.CurrentRotations[I], Alpha).GetNormalized(),
                    FMath::Lerp(Ambient.PreviousTranslations[I], Ambient.CurrentTranslations[I], static_cast<double>(Alpha)));
                Global[I] = Model->FrameParent[I] < 0 ? Local : Local * Global[Model->FrameParent[I]];
            }
            // CPed::PreRenderAfterTest (0x5E6D5F): after the hierarchy's update, a ped that lost its
            // head (RemoveBodyPart.h) scales the matrices of the bones 5, 8, 6 and 7 by zero
            // (rwCOMBINEPRECONCAT): their vertices fall into each bone's origin, the other bones keep
            // theirs. Unreal's bone-space transforms are relative to the parent, so the scale here is
            // a tenth of a millimetre per metre instead of zero (the vertices land within 0.03 mm).
            if (Job.bHeadRemoved)
            {
                const FTransform Collapse(FQuat::Identity, FVector::ZeroVector, FVector(1.0e-4));
                for (int32 I = 0; I < FrameCount && I < static_cast<int32>(Ambient.Clump.frames.size()); ++I)
                {
                    for (const std::int32_t Bone : sa::kRemovedHeadBones)
                    {
                        if (Ambient.Clump.frames[I].boneId == Bone)
                        {
                            Global[I] = Collapse * Global[I];
                        }
                    }
                }
            }
            const FReferenceSkeleton& Skeleton = *Job.Skeleton;
            Component = Model->ReferenceComponent;
            Driven.Init(false, Component.Num());
            for (int32 I = 0; I < FrameCount; ++I)
            {
                const int32 Bone = Model->FrameBones[I];
                if (Bone != INDEX_NONE && Component.IsValidIndex(Bone))
                {
                    Component[Bone] = Model->ReferenceComponent[Bone] * GtaToUnreal(Model->InverseBind[I] * Global[I]);
                    Driven[Bone] = true;
                }
            }
            for (int32 Bone = 0; Bone < Component.Num() && Bone < PoseMesh->BoneSpaceTransforms.Num(); ++Bone)
            {
                const int32 Parent = Skeleton.GetParentIndex(Bone);
                if (!Driven[Bone] && Parent != INDEX_NONE)
                {
                    Component[Bone] = PoseMesh->BoneSpaceTransforms[Bone] * Component[Parent];
                }
                PoseMesh->BoneSpaceTransforms[Bone] =
                    Parent == INDEX_NONE ? Component[Bone] : Component[Bone].GetRelativeTransform(Component[Parent]);
            }
        }, bSerial ? EParallelForFlags::ForceSingleThread : EParallelForFlags::Unbalanced);
    for (const FPoseJob& Job : Jobs)
    {
        FStreamedState::FAmbientPed& Ambient = *Job.Ambient;
        UPoseableMeshComponent* PoseMesh = Job.Mesh;
        const TPair<int32, FStreamedState::FAmbientPed*> Pair(Job.Id, Job.Ambient);
        if (Job.bBones)
        {
            PoseMesh->MarkRefreshTransformDirty();
            ++Posed;
        }
        const FVector Position = FMath::Lerp(Ambient.PreviousPosition, Ambient.CurrentPosition, static_cast<double>(Alpha));
        const FQuat Rotation = FQuat::Slerp(Ambient.PreviousRotation, Ambient.CurrentRotation, Alpha).GetNormalized();
        const FTransform Drawn = GtaToUnreal(
            FTransform(Rotation, FVector(Position.X - GtaOrigin.x, Position.Y - GtaOrigin.y, Position.Z - GtaOrigin.z)));
        if (const ASaVehicle* Car = Ambient.InCarVehicle.Get())
        {
            PoseMesh->SetWorldTransform(Ambient.InCarLocal * Car->DrawnChassis());
        }
        else
        {
            PoseMesh->SetWorldLocationAndRotation(Drawn.GetTranslation(), Drawn.GetRotation());
        }
        // A car's occupant: in the executable CPopulation::AddPedInCar leaves the ped's clump alpha
        // at 255 and CVehicle::RenderDriverAndPassengers draws it with its own (RenderPedCB
        // 0x7335B0), opaque in a fading car; by default (deviation, docs/notes/car-fade.ru.md)
        // it takes its car's drawn alpha, -SaCarFadeExe keeps 255.
        const ASaVehicle* InCar = Ambient.InCarVehicle.Get();
        const int32* PedAlpha = InCar ? nullptr : AmbientAlpha.Find(Pair.Key);
        const int32 DrawnAlpha = InCar ? (SaCarFadeExe() ? 255 : InCar->ClumpAlpha()) : PedAlpha ? *PedAlpha : 255;
        DrawAmbientPedAlpha(Ambient, *PoseMesh, DrawnAlpha);
    }
    CSV_CUSTOM_STAT(SaUnreal, AmbientPedsPosed, Posed, ECsvCustomStatOp::Set);
}

// CVisibilityPlugins::RenderFadingClump for a ped whose clump alpha is below 255: its materials
// alpha-blended, their alpha times the clump alpha (M_GtaPed_Alpha with "Fade" = alpha / 255);
// at 255 the mesh's own materials, at 0 nothing.
void ASaBootstrapGameMode::DrawAmbientPedAlpha(FStreamedState::FAmbientPed& Ambient, UPoseableMeshComponent& Mesh, int32 PedAlpha)
{
    if (Ambient.DrawnAlpha == PedAlpha)
    {
        return;
    }
    Ambient.DrawnAlpha = PedAlpha;
    Mesh.SetVisibility(PedAlpha > 0);
    if (PedAlpha >= 255 || PedAlpha <= 0)
    {
        if (!Ambient.FadeMaterials.IsEmpty())
        {
            Mesh.EmptyOverrideMaterials();
            Ambient.FadeMaterials.Reset();
        }
        return;
    }
    if (!PedFadeMaterial)
    {
        PedFadeMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SaMaterials/Peds/M_GtaPed_Alpha.M_GtaPed_Alpha"),
            nullptr, LOAD_NoWarn | LOAD_Quiet);
        if (!PedFadeMaterial && !bPedFadeMaterialMissingLogged)
        {
            bPedFadeMaterialMissingLogged = true;
            UE_LOG(LogSaBootstrap, Warning, TEXT("Population: M_GtaPed_Alpha is missing (tools/ue_ped_import.py): "
                "peds fading in or out are drawn opaque."));
        }
        if (!PedFadeMaterial)
        {
            return;
        }
    }
    const int32 Slots = Mesh.GetNumMaterials();
    bool bValid = Ambient.FadeMaterials.Num() == Slots;
    for (int32 Slot = 0; bValid && Slot < Slots; ++Slot)
    {
        bValid = Ambient.FadeMaterials[Slot].IsValid();
    }
    if (!bValid)
    {
        Ambient.FadeMaterials.Reset();
        const USkinnedAsset* Asset = Mesh.GetSkinnedAsset();
        for (int32 Slot = 0; Slot < Slots; ++Slot)
        {
            UMaterialInstanceDynamic* Fade = UMaterialInstanceDynamic::Create(PedFadeMaterial, &Mesh);
            const USkeletalMesh* Skeletal = Cast<USkeletalMesh>(Asset);
            UMaterialInterface* Source = Skeletal && Skeletal->GetMaterials().IsValidIndex(Slot)
                ? Skeletal->GetMaterials()[Slot].MaterialInterface.Get() : nullptr;
            if (Source)
            {
                UTexture* Texture = nullptr;
                if (Source->GetTextureParameterValue(FHashedMaterialParameterInfo(TEXT("BaseColorTexture")), Texture) && Texture)
                {
                    Fade->SetTextureParameterValue(TEXT("BaseColorTexture"), Texture);
                }
                FLinearColor Colour;
                if (Source->GetVectorParameterValue(FHashedMaterialParameterInfo(TEXT("BaseColorFactor")), Colour))
                {
                    Fade->SetVectorParameterValue(TEXT("BaseColorFactor"), Colour);
                }
            }
            Mesh.SetMaterial(Slot, Fade);
            Ambient.FadeMaterials.Add(Fade);
        }
    }
    for (const TWeakObjectPtr<UMaterialInstanceDynamic>& Fade : Ambient.FadeMaterials)
    {
        Fade->SetScalarParameterValue(TEXT("Fade"), static_cast<float>(PedAlpha) / 255.f);
    }
}

void ASaBootstrapGameMode::LoadWater()
{
    // WaterLevelInitialise (0x6EAE80) reads DATA\water.dat while m_nWaterConfiguration is 0.
    FString ContentRoot;
    if (!FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), ContentRoot))
    {
        return;
    }
    const FString Path = FPaths::Combine(ContentRoot, TEXT("data"), TEXT("water.dat"));
    TArray<uint8> Bytes;
    std::string Error;
    WaterLoaded = FFileHelper::LoadFileToArray(Bytes, *Path) &&
        Water.ReadWaterLevels(std::string_view(reinterpret_cast<const char*>(Bytes.GetData()), Bytes.Num()), &Error);
    if (WaterLoaded)
    {
        UE_LOG(LogSaBootstrap, Display, TEXT("Water: %d vertices, %d quads, %d triangles from %s."),
            static_cast<int32>(Water.Vertices().size()), static_cast<int32>(Water.Quads().size()),
            static_cast<int32>(Water.Triangles().size()), *Path);
    }
    else
    {
        UE_LOG(LogSaBootstrap, Error, TEXT("Could not load %s: %hs"), *Path, Error.c_str());
    }
}

void ASaBootstrapGameMode::LoadCullZones()
{
    // CFileLoader::LoadLevel runs LoadScene for every IPL line of default.dat, then
    // gta.dat; LoadScene's cull sections feed CCullZones (0x5B4B40).
    Zones.Init();
    FString ContentRoot;
    if (!FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), ContentRoot))
    {
        return;
    }
    int32 Loaded = 0;
    for (const TCHAR* Dat : {TEXT("maps/default.dat"), TEXT("maps/gta.dat")})
    {
        TArray<FString> Lines;
        if (!FFileHelper::LoadFileToStringArray(Lines, *FPaths::Combine(ContentRoot, Dat)))
        {
            UE_LOG(LogSaBootstrap, Error, TEXT("Could not read %s."), Dat);
            continue;
        }
        for (const FString& Line : Lines)
        {
            TArray<FString> Fields;
            Line.ParseIntoArrayWS(Fields);
            if (Fields.Num() < 2 || !Fields[0].Equals(TEXT("IPL"), ESearchCase::IgnoreCase))
            {
                continue;
            }
            TArray<uint8> Bytes;
            const FString Path = FPaths::Combine(ContentRoot, Fields[1]);
            if (!FFileHelper::LoadFileToArray(Bytes, *Path))
            {
                UE_LOG(LogSaBootstrap, Error, TEXT("Could not read %s."), *Path);
                continue;
            }
            std::string Error;
            if (!Zones.LoadIpl(std::string_view(reinterpret_cast<const char*>(Bytes.GetData()), Bytes.Num()), &Error))
            {
                UE_LOG(LogSaBootstrap, Error, TEXT("%s: %hs"), *Path, Error.c_str());
            }
            ++Loaded;
        }
    }
    UE_LOG(LogSaBootstrap, Display, TEXT("Cull zones: %d attribute, %d tunnel, %d mirror zones from %d IPL files."),
        static_cast<int32>(Zones.AttributeZones().size()), static_cast<int32>(Zones.TunnelZones().size()),
        static_cast<int32>(Zones.MirrorZones().size()), Loaded);
}

bool ASaBootstrapGameMode::FollowCameraActive() const
{
    return FlythroughSeconds <= 0 && (PedActor || (Vehicle && PlayerInVehicle));
}

void ASaBootstrapGameMode::PushCameraPose(const sa::FollowCameraOutputs& Out, const sa::Vector3& Target, int32 Mode)
{
    (void)Target;
    FCameraPose Pose;
    Pose.Source = FVector(Out.source.x, Out.source.y, Out.source.z);
    Pose.Front = FVector(Out.front.x, Out.front.y, Out.front.z).GetSafeNormal(UE_SMALL_NUMBER, FVector::XAxisVector);
    Pose.Up = FVector(Out.up.x, Out.up.y, Out.up.z).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
    Pose.Fov = Out.fov;
    Pose.Mode = Mode;
    Pose.bValid = true;
    TraceViewSource = Out.source;
    TraceViewFront = Out.front;
    bCameraJustSwitched = Out.justSwitched;
    // CCam::LookBehind / LookRight replace the view at once, and so does their release.
    if (Out.lookBehind != bCameraLookingAway)
    {
        bCameraLookingAway = Out.lookBehind;
        RequestCameraCut(Out.lookBehind ? TEXT("look behind or aside") : TEXT("look forward again"));
    }
    CameraPrevious = CameraCurrent.bValid ? CameraCurrent : Pose;
    CameraCurrent = Pose;
}

void ASaBootstrapGameMode::StepCamera()
{
    // A replayed trace: each step is a frame of the original, whose camera ran with that
    // frame's time step and mouse after the world (CGame::Process, 0x53BEE0).
    FCameraTick Tick;
    Tick.TimeStep = Timer.State().timeStep;
    Tick.TimeInMilliseconds = Timer.State().timeInMilliseconds;
    Tick.MouseX = StepMouseX;
    Tick.MouseY = StepMouseY;
    ProcessCamera(Tick);
}

void ASaBootstrapGameMode::TickCamera(float Alpha)
{
    // CGame::Process (0x53BEE0) runs CCamera::Process every frame after CWorld::Process, with
    // that frame's CTimer::ms_fTimeStep and the mouse CPad::UpdatePads read at its start. The
    // world here moves in fixed steps and is drawn between the last two; the camera runs once
    // per drawn frame on the target drawn in it, and the steps read the view it left.
    bCameraAimHeadingSet = false;
    const float MouseX = FrameMouseX, MouseY = FrameMouseY;
    FrameMouseX = FrameMouseY = 0.f;
    if (TraceReplaying() || (Interface && Interface->MenuActive()) || (GraphicsOptions && GraphicsOptions->IsOpen()) ||
        CutsceneCameraActive())
    {
        return;
    }
    FCameraTick Tick;
    Tick.TimeStep = FrameTimer.State().timeStep;
    // CTimer::m_snTimeInMilliseconds of the frame: CTimer::Update (0x561B10) adds the frame's
    // milliseconds truncated, so at a high frame rate this clock loses the fraction of each
    // frame and the camera's transitions last longer in real time, as in the executable.
    // -SaCameraSmoothClock (a deviation) takes the game clock of the drawn moment instead
    // (between the last two steps), which keeps real time (docs/notes/frame-camera.ru.md).
    if (bCameraSmoothClock)
    {
        const sa::TimerState& Time = Timer.State();
        Tick.TimeInMilliseconds = Time.previousTimeInMilliseconds +
            static_cast<uint32>(static_cast<float>(Time.timeInMilliseconds - Time.previousTimeInMilliseconds) * Alpha);
    }
    else
    {
        Tick.TimeInMilliseconds = FrameTimer.State().timeInMilliseconds;
    }
    // SET_PLAYER_CONTROL off and a running cutscene take the mouse away, as from the steps.
    const bool bControlOff = (CutscenePlayer && CutscenePlayer->IsProcessing()) || (ScriptWorld && !ScriptWorld->PlayerControl()) ||
        bEnexControlsOff; // CPad::DisablePlayerControls bit 8 of an entry/exit
    Tick.MouseX = bControlOff ? 0.f : MouseX;
    Tick.MouseY = bControlOff ? 0.f : MouseY;
    Tick.Alpha = Alpha;
    Tick.bInterpolated = true;
    ProcessCamera(Tick);
}

void ASaBootstrapGameMode::ProcessCamera(const FCameraTick& Tick)
{
    if (FlythroughSeconds > 0)
    {
        return;
    }
    CameraTimeMs = Tick.TimeInMilliseconds;
    // CCamera::CamControl around the cameras: the cull zone check and the camera view button.
    sa::PadInput CyclePad;
    BeginCameraControl(CyclePad);
    ProcessCameraModes(Tick, CyclePad);
    EndCameraControl(CyclePad);
}

void ASaBootstrapGameMode::ProcessCameraModes(const FCameraTick& Tick, const sa::PadInput& CyclePad)
{
    if (StepVehicleCamera(Tick, CyclePad))
    {
        return;
    }
    if (!PedActor)
    {
        return;
    }
    // CCamera::Process in MODE_FOLLOWPED (CCam::Process_FollowPed_SA), after the ped's update.
    // -SaPedCameraTurn=counts adds counts every 1/30 s of the first second (captures);
    // -SaPedCameraSpin=counts the same all the time (turning the camera for offscreen checks);
    // a step or a drawn frame takes its share of them. The counts are per frame of the exe at
    // 30 FPS, so a scenario turns the camera as far at any SimHz (per step they doubled at 60 Hz).
    // The first second is 30 such frames of game time, not a second of real time: the frames'
    // time steps are capped (CTimer), so a slow first second in a cold process gave less pitch
    // than a warm one and the aim point's height varied by 0.3 m (bug 208).
    constexpr float FrameTimeStep30 = 50.f / 30.f;
    const float Share = (Tick.bInterpolated ? Tick.TimeStep : StepTimeStep()) / FrameTimeStep30;
    const auto TakeFirstSecond = [Share](float& Taken)
    {
        const float Part = FMath::Clamp(30.f - Taken, 0.f, Share);
        Taken += Part;
        return Part;
    };
    float MouseX = Tick.MouseX;
    float MouseYCounts = Tick.MouseY;
    float TurnCounts = 0.f;
    if (FParse::Value(SaCommandLine(), TEXT("SaPedCameraSpin="), TurnCounts))
    {
        MouseX += TurnCounts * Share;
    }
    else if (FParse::Value(SaCommandLine(), TEXT("SaPedCameraTurn="), TurnCounts))
    {
        MouseX += TurnCounts * TakeFirstSecond(ScenarioTurnFrames);
    }
    // -SaPedCameraPitch=counts: the same for the mouse's y (down is positive).
    float PitchCounts = 0.f;
    if (FParse::Value(SaCommandLine(), TEXT("SaPedCameraPitch="), PitchCounts))
    {
        MouseYCounts += PitchCounts * TakeFirstSecond(ScenarioPitchFrames);
    }
    sa::FollowCameraInputs In;
    In.timeStep = Tick.TimeStep;
    In.timeInMilliseconds = Tick.TimeInMilliseconds;
    // CPad::UpdateMouse: DirectInput counts (y grows downwards), negated while the menu's
    // bInvertMouseY is set ("Invert mouse vertically: off").
    In.mouseX = MouseX;
    In.mouseY = -MouseYCounts * (MenuSettings.invertMouseY ? -1.f : 1.f);
    In.mouseAccelHorizontal = MenuSettings.mouseAccelHorizontal;
    In.mouseAccelVertical = AimMouseAccelVertical();
    In.useMouse3rdPerson = MenuSettings.controlMethod == 0;
    In.followRateFix = bCameraFollowRateFix;
    In.targetFilterAnyRate = bSmoothAimStrafe;
    In.cameraForward = PedCameraForward;
    // Bug 265: Process_FollowPed_SA reads CGame::currArea (0x522DA8) for the interior row of its
    // distances and of its collision variables (SetColVarsPed: zoom + 6 instead of + 3).
    In.interior = CurrArea != 0;
    sa::FollowCameraPed Ped;
    Ped.position = PedPhysics.matrix.position;
    Ped.forward = PedPhysics.matrix.forward;
    if (Tick.bInterpolated && PedPoseCurrent.bValid && PedPosePrevious.bValid)
    {
        // The ped as this frame draws it (DrawPed): position lerped, rotation slerped.
        const FVector P = FMath::Lerp(PedPosePrevious.Position, PedPoseCurrent.Position, static_cast<double>(Tick.Alpha));
        const FVector F = FQuat::Slerp(PedPosePrevious.Rotation, PedPoseCurrent.Rotation, Tick.Alpha).GetNormalized()
            .RotateVector(FVector::YAxisVector);
        Ped.position = {static_cast<float>(P.X), static_cast<float>(P.Y), static_cast<float>(P.Z)};
        Ped.forward = {static_cast<float>(F.X), static_cast<float>(F.Y), static_cast<float>(F.Z)};
    }
    Ped.moveSpeed = PedPhysics.moveSpeed;
    Ped.isStanding = PedPhysics.IsStanding();
    Ped.groundNormal = PedPhysics.groundNormal;
    Ped.currentRotation = PedHeading;
    Ped.duckLowersCamera = PedDuckTask && (PedPhysics.pedFlags[0] & sa::gun_ped_flag::Ducking) != 0 &&
        !PedDuckTask->aborting;
    const sa::PedJumpTask* ActiveTree = PedIntelligence->PhysicalTask() ? PedIntelligence->PhysicalTask()
        : PedIntelligence->ResponseTask() ? PedIntelligence->ResponseTask()
        : PedIntelligence->PersistentTask() ? PedIntelligence->PersistentTask() : PedIntelligence->PrimaryTask();
    Ped.climbing = sa::PedClimbActive(ActiveTree);
    Ped.useGunTurnsWithWalkStick = PedGunTask && PedGunTask->weaponInfo &&
        (PedGunTask->lastCommand == sa::gun_command::Fire || PedGunTask->lastCommand == sa::gun_command::FireBurst) &&
        !PedGunTask->weaponInfo->Has(sa::weapon_flag::AimWithArm);
    sa::PedJumpTask::SwimState Swim;
    Ped.swimming = ActiveTree && ActiveTree->Swim(Swim);
    Ped.jetPack = JetPackActive();
    Ped.swimState = Ped.swimming ? Swim.state : 0;
    FDrawnClimbHooks ClimbHooks(ActiveTree, PedPhysics, *PedPhysicsWorld);
    if (Tick.bInterpolated && PedPoseCurrent.bValid && PedPosePrevious.bValid &&
        (PedPoseCurrent.bClimbing || PedPosePrevious.bClimbing))
    {
        // Bug 137: the camera follows the steps' targets (the climb's handhold target while CJ
        // climbs) interpolated like the drawn ped. Taking the climb target of the last step
        // against the drawn ped's position stepped the camera at 30 Hz during the climb and
        // threw it back to the hanging pose for a frame when the climb ended.
        const FVector T = FMath::Lerp(PedPosePrevious.CameraTarget, PedPoseCurrent.CameraTarget, static_cast<double>(Tick.Alpha));
        Ped.position = {static_cast<float>(T.X), static_cast<float>(T.Y), static_cast<float>(T.Z)};
        ClimbHooks.Target = Ped.position;
    }
    CameraZoomPed(CyclePad, Tick.TimeStep);
    // CCollision::CameraConeCastVsWorldCollision over the level's buildings and objects.
    if (!PedCameraCollision)
    {
        PedCameraCollision = MakeUnique<sa::CameraCollision>(Collision);
        PedCameraCollision->camera = &PedCamera;
    }
    // CCamera::CamControl switches Cams[0] to MODE_AIMWEAPON while the player free-aims
    // (CTaskSimplePlayerOnFoot::ProcessPlayerWeapon's SetNewPlayerWeaponMode, PedAimWanted)
    // and back. CCamera::StartTransition restarts the camera and starts the flight to the new
    // view; with -SaCameraNoTransition only the statics restart and the view switches at once.
    // TheCamera.m_PlayerWeaponMode of a first-person weapon (SaBootstrapWeaponEffects.cpp) wins.
    const int16 Mode = PedFirstPersonMode != 0 ? PedFirstPersonMode : PedAimWanted() ? 53 : 4;
    if ((ActiveCameraMode == sa::cam_mode::CamOnAString || ActiveCameraMode == sa::cam_mode::FirstPerson) && VehicleSession)
    {
        // Bug 21: the executable's ped camera after a car is the car's CCam (0x515603: no
        // CCam::Init from MODE_CAM_ON_A_STRING), not the ped camera from before the car.
        sa::CarryOverCam(VehicleSession->Camera.State(), PedCamera.State());
        UE_LOG(LogSaBootstrap, Display, TEXT("Camera: the ped camera takes over the vehicle camera (beta %.3f, alpha %.3f)."),
            PedCamera.State().beta, PedCamera.State().alpha);
    }
    const bool ModeChanged = Mode != PedCameraMode;
    if (ModeChanged)
    {
        PedCameraMode = Mode;
        UE_LOG(LogSaBootstrap, Display, TEXT("Camera: mode %d."), Mode);
    }
    // CCamera::CamControl clears m_bJustCameOutOfGarage every frame (0x527FD6). Bug 253: leaving
    // MODE_AIMWEAPON for MODE_FOLLOWPED with a weapon that aims with the arm (0x5E88E0: the
    // current weapon's info at its skill), not ducking, with the mouse (m_bUseMouse3rdPerson) sets
    // it for the frame (0x52AAF3..0x52ABBF). StartTransition then keeps the aim camera's heading
    // and Process_FollowPed_SA's reset does not turn the camera behind the ped (0x52319F): the
    // view stays where the player aimed, as in the original.
    bCameraJustCameOutOfGarage = false;
    StepGarageCameraOnFoot();
    if (Mode == 4 && ActiveCameraMode == 53 && In.useMouse3rdPerson &&
        (PedPhysics.pedFlags[0] & sa::PedFlag::kIsDucking) == 0)
    {
        const sa::Weapon& Held = PedWeaponSlots.Active();
        const sa::WeaponInfo* HeldInfo = WeaponTable.Get(Held.type, PedWeaponOwner(Held.type).skill);
        bCameraJustCameOutOfGarage = HeldInfo && HeldInfo->Has(sa::weapon_flag::AimWithArm);
    }
    In.justCameOutOfGarage = bCameraJustCameOutOfGarage;
    if (Mode != ActiveCameraMode && (sa::IsFirstPersonWeaponMode(Mode) || sa::IsFirstPersonWeaponMode(ActiveCameraMode)))
    {
        // The first-person modes cut to and from the view without a transition.
        ActiveCameraMode = Mode;
        CamTransition.State().transitionState = false;
        PedCamera.State().resetStatics = true;
    }
    else if (Mode != ActiveCameraMode && !BeginCameraMode(Mode, PedCamera.State()) && ModeChanged)
    {
        PedCamera.State().resetStatics = true;
    }
    // CCam::Process reads m_bTransitionState after CamControl.
    In.transitionState = CamTransition.State().transitionState;
    const sa::Vector3 FrontBefore = PedCamera.State().front;
    PedFreeAiming = (PedWeaponSlots.playerFlags & 8) != 0; // CPlayerPedData::m_bFreeAiming
    sa::FollowCameraOutputs Out;
    if (sa::IsFirstPersonWeaponMode(Mode))
    {
        // -SaPedAimAtDriver / -SaPedAimAtPed (checks only) steer the scope from its last view.
        sa::FollowCameraState Aim = PedCamera.State();
        Aim.source = PedAimCamera.source;
        Aim.front = PedAimCamera.front;
        Aim.fov = PedAimCamera.fov;
        AimAtNearestPed(In, Aim, true);
        Out = ProcessPedFirstPersonCamera(In);
        PedAimCamera = Out;
    }
    else if (Mode == 53)
    {
        // CDraw::ms_fAspectRatio: the drawn view's, so the crosshair ray meets what is drawn.
        if (const APlayerController* Player = GetWorld()->GetFirstPlayerController())
        {
            int32 Width = 0, Height = 0;
            Player->GetViewportSize(Width, Height);
            if (Width > 0 && Height > 0)
            {
                In.aspectRatio = static_cast<float>(Width) / static_cast<float>(Height);
            }
        }
        AimAtNearestPed(In, PedCamera.State());
        Out = PedCamera.ProcessAimFrame(PedPad, Ped, PedAimPed(), In, PedCameraCollision.Get(), &ClimbHooks);
        PedAimCamera = Out;
        // The aim camera turns the ped: m_fCurrentRotation, m_fAimingRotation, SetHeading.
        if (Out.currentRotationSet)
        {
            PedPlayer.State().currentRotation = Out.currentRotation;
            PedPhysics.currentRotation = Out.currentRotation;
            PedHeading = Out.currentRotation;
        }
        if (Out.aimingRotationSet)
        {
            PedPlayer.State().aimingRotation = Out.aimingRotation;
        }
        if (Out.lookPitchSet)
        {
            PedLookPitch = Out.lookPitch;
        }
        if (Out.headingSet)
        {
            sa::SetRotateZOnly(PedPhysics.matrix, Out.heading);
            if (Tick.bInterpolated)
            {
                bCameraAimHeadingSet = true;
                CameraAimHeading = Out.heading;
            }
        }
    }
    else
    {
        Out = PedCamera.ProcessFrame(PedPad, Ped, In, PedCameraCollision.Get(), &ClimbHooks);
        // CCam::Process 0x527DF0: the look-behind button (middle mouse, Num1) turns the view.
        PedCamera.ApplyLookBehindPed(Ped, In.timeStep, PedCameraCollision.Get(), Out);
        if (Out.lookAtRequested)
        {
            // 0x523DD4: g_ikChainMan.LookAt("FollowPedSA", ped, null, 1500, -1, point, false, 0.25,
            // 500, 3, false): CJ looks where the camera stick turns the view (SaBootstrapIkLookAt.cpp).
            sa::IkLookAtInfo Look;
            Look.duration = 1500;
            Look.offset = Out.lookAtPoint;
            Look.speed = 0.25f;
            Look.blendDuration = 500;
            PlayerLookAtRequest(TEXT("FollowPedSA"), Look, 3);
        }
    }
    if (bCameraBetaLog)
    {
        // -SaCameraBetaLog: what the camera did this frame, for checks of where it turns (bug 253).
        const sa::Vector3& F = Out.front;
        UE_LOG(LogSaBootstrap, Display, TEXT("Camera beta: t=%u mode %d beta %.4f alpha %.4f front yaw %.4f ped heading %.4f rotation %.4f moveState %d transition %d."),
            CameraTimeMs, Mode, PedCamera.State().beta, PedCamera.State().alpha, FMath::Atan2(-F.x, F.y),
            PedHeading, PedPhysics.currentRotation, PedPhysics.moveState, CamTransition.State().transitionState ? 1 : 0);
    }
    // CCamera::Process: the view flies from the old mode's to this one's.
    Out = BlendCamera(Out, PedCamera.State(), FrontBefore, false, Ped.position);
    PedCameraForward = Out.front;
    PedCameraOrientation = Out.orientation;
    PushCameraPose(Out, Ped.position, Mode == 53 ? 2 : 0);
    // The near clip plane: CCamera::Process sets 0.3 every frame (0x52B899) before the mode runs,
    // and the first-person modes set their own (0.3 behind a wall, the photo camera's by zoom, the
    // rocket's 0.15). From 0.3 m the plane cuts away CJ's head, whose inside faces are culled.
    // The other modes' near clip (CameraColDetAndReact, ImproveNearClip) is not ported: they
    // keep Unreal's.
    if (sa::IsFirstPersonWeaponMode(Mode))
    {
        CameraCurrent.NearClip = Out.nearClipSet ? Out.nearClip : 0.3f;
    }
    TraceCameraFrame(Tick, PedCamera.State().alpha, PedCamera.State().beta);
}

void ASaBootstrapGameMode::DrawCamera(float Alpha)
{
    APlayerController* Player = GetWorld()->GetFirstPlayerController();
    APawn* Pawn = Player ? Player->GetPawn() : nullptr;
    if (!Pawn || !CameraCurrent.bValid || !FollowCameraActive())
    {
        return;
    }
    // A drawn frame's camera ran this frame (TickCamera): its view is drawn as it is. Only a
    // replayed trace, whose camera runs in the steps, draws between the last two views.
    if (!TraceReplaying())
    {
        Alpha = 1.f;
    }
    const FCameraPose& A = CameraPrevious;
    const FCameraPose& B = CameraCurrent;
    const FVector Front = FMath::Lerp(A.Front, B.Front, static_cast<double>(Alpha)).GetSafeNormal(UE_SMALL_NUMBER, B.Front);
    const FVector Source = FMath::Lerp(A.Source, B.Source, static_cast<double>(Alpha));
    FVector Up = FMath::Lerp(A.Up, B.Up, static_cast<double>(Alpha));
    Up = (Up - Front * FVector::DotProduct(Up, Front)).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
    if (Player->PlayerCameraManager)
    {
        // CDraw::SetFOV: the camera's horizontal FOV (the view window's width).
        Player->PlayerCameraManager->SetFOV(FMath::Lerp(A.Fov, B.Fov, Alpha));
    }
    Pawn->SetActorLocation(FVector((Source.X - GtaOrigin.x) * 100.0, -(Source.Y - GtaOrigin.y) * 100.0,
        (Source.Z - GtaOrigin.z) * 100.0));
    // GTA to Unreal mirrors y, so the rotation is built from the front and up vectors.
    Player->SetControlRotation(
        FRotationMatrix::MakeFromXZ(FVector(Front.X, -Front.Y, Front.Z), FVector(Up.X, -Up.Y, Up.Z)).Rotator());
    DrawnCameraPosition = {static_cast<float>(Source.X), static_cast<float>(Source.Y), static_cast<float>(Source.Z)};
    DrawnCameraForward = {static_cast<float>(Front.X), static_cast<float>(Front.Y), static_cast<float>(Front.Z)};
    DrawnCameraUp = {static_cast<float>(Up.X), static_cast<float>(Up.Y), static_cast<float>(Up.Z)};
    DrawnCameraSet = true;
    DrawnNearClip = B.NearClip;
    // -SaPedSideCamera=<metres>: the picture is drawn from the ped's right side at that distance
    // (negative: the left), for captures of its pose; the game's camera is not touched.
    static TSaPerRunOnce<float> SideOnce;
    const float Side = SideOnce.Get([]
    {
        float Value = 0.f;
        FParse::Value(SaCommandLine(), TEXT("SaPedSideCamera="), Value);
        return Value;
    });
    if (Side != 0.f && PedActor)
    {
        const sa::Matrix& M = PedPhysics.matrix;
        const FVector Target(M.position.x, M.position.y, M.position.z + 0.3);
        const FVector From(Target.X + M.right.x * Side, Target.Y + M.right.y * Side, Target.Z);
        const FVector Look = (Target - From).GetSafeNormal();
        Pawn->SetActorLocation(FVector((From.X - GtaOrigin.x) * 100.0, -(From.Y - GtaOrigin.y) * 100.0,
            (From.Z - GtaOrigin.z) * 100.0));
        Player->SetControlRotation(FRotationMatrix::MakeFromXZ(FVector(Look.X, -Look.Y, Look.Z), FVector::UpVector).Rotator());
        if (Player->PlayerCameraManager)
        {
            Player->PlayerCameraManager->SetFOV(70.f);
        }
    }
}

void ASaBootstrapGameMode::FreeCamera(float DeltaSeconds)
{
    APlayerController* Player = GetWorld()->GetFirstPlayerController();
    APawn* Pawn = Player ? Player->GetPawn() : nullptr;
    if (!Pawn)
    {
        return;
    }
    const auto ToUnreal = [this](double X, double Y, double Z)
    {
        return FVector((X - GtaOrigin.x) * 100.0, -(Y - GtaOrigin.y) * 100.0, (Z - GtaOrigin.z) * 100.0);
    };
    if (FlythroughSeconds > 0 && Streamer)
    {
        // The drawn camera below follows the route: it had returned here before, so the renderer
        // and the streamer kept the forward axis of the first frame for the whole flight (bug 255).
        FlyRoute();
    }
    else if (FlythroughSeconds > 0)
    {
        // Two loops around the level origin while the radius goes from 80 m out to
        // 600 m and back, crossing the draw distances and LOD switches of the crop.
        const double Phase = FMath::Clamp(ElapsedMilliseconds / 1000.0 / FlythroughSeconds, 0.0, 1.0);
        const double Out = 0.5 - 0.5 * FMath::Cos(2.0 * UE_DOUBLE_PI * Phase);
        const double Angle = 4.0 * UE_DOUBLE_PI * Phase;
        const double Radius = 80.0 + 520.0 * Out;
        const FVector Location = ToUnreal(GtaOrigin.x + Radius * FMath::Cos(Angle),
            GtaOrigin.y + Radius * FMath::Sin(Angle), GtaOrigin.z + 40.0 + 60.0 * Out);
        Pawn->SetActorLocation(Location);
        Player->SetControlRotation((ToUnreal(GtaOrigin.x, GtaOrigin.y, GtaOrigin.z) - Location).Rotation());
    }
    else
    {
        // Free camera: mouse look, WASD, Q/E down/up, Shift faster, in real time. Polled from
        // the controller's key state so it does not depend on input mapping assets.
        float MouseX = 0.f, MouseY = 0.f;
        Player->GetInputMouseDelta(MouseX, MouseY);
        const FRotator Current = Player->GetControlRotation();
        FRotator Rotation(FMath::Clamp(FRotator::NormalizeAxis(Current.Pitch) + MouseY * 0.5f, -89.f, 89.f),
            Current.Yaw + MouseX * 0.5f, 0.f);
        Player->SetControlRotation(Rotation);
        const FRotationMatrix Axes(Rotation);
        FVector Move = FVector::ZeroVector;
        Move += Axes.GetUnitAxis(EAxis::X) * ((Player->IsInputKeyDown(EKeys::W) ? 1.f : 0.f) - (Player->IsInputKeyDown(EKeys::S) ? 1.f : 0.f));
        Move += Axes.GetUnitAxis(EAxis::Y) * ((Player->IsInputKeyDown(EKeys::D) ? 1.f : 0.f) - (Player->IsInputKeyDown(EKeys::A) ? 1.f : 0.f));
        Move += FVector::UpVector * ((Player->IsInputKeyDown(EKeys::E) ? 1.f : 0.f) - (Player->IsInputKeyDown(EKeys::Q) ? 1.f : 0.f));
        if (!Move.IsNearlyZero())
        {
            const float Speed = Player->IsInputKeyDown(EKeys::LeftShift) ? 8000.f : 2000.f; // cm/s
            Pawn->SetActorLocation(Pawn->GetActorLocation() + Move.GetSafeNormal() * Speed * DeltaSeconds);
        }
    }
    const FVector Location = Pawn->GetActorLocation();
    const FRotationMatrix Axes(Player->GetControlRotation());
    DrawnCameraPosition = {GtaOrigin.x + static_cast<float>(Location.X) / 100.0f, GtaOrigin.y - static_cast<float>(Location.Y) / 100.0f,
        GtaOrigin.z + static_cast<float>(Location.Z) / 100.0f};
    const FVector Forward = Axes.GetUnitAxis(EAxis::X), Up = Axes.GetUnitAxis(EAxis::Z);
    DrawnCameraForward = {static_cast<float>(Forward.X), -static_cast<float>(Forward.Y), static_cast<float>(Forward.Z)};
    DrawnCameraUp = {static_cast<float>(Up.X), -static_cast<float>(Up.Y), static_cast<float>(Up.Z)};
    DrawnCameraSet = true;
}

sa::Vector3 ASaBootstrapGameMode::StepCameraPosition(sa::Vector3* Forward) const
{
    if (CutsceneCameraActive())
    {
        const sa::FlyByCamera& Camera = CutscenePlayer->Core().Camera();
        if (Forward)
        {
            *Forward = Camera.front;
        }
        return Camera.source;
    }
    if (FollowCameraActive() && CameraCurrent.bValid)
    {
        if (Forward)
        {
            *Forward = {static_cast<float>(CameraCurrent.Front.X), static_cast<float>(CameraCurrent.Front.Y),
                static_cast<float>(CameraCurrent.Front.Z)};
        }
        return {static_cast<float>(CameraCurrent.Source.X), static_cast<float>(CameraCurrent.Source.Y),
            static_cast<float>(CameraCurrent.Source.Z)};
    }
    return GtaCamera(Forward);
}

void ASaBootstrapGameMode::LoadTimeCycle()
{
    FString ContentRoot;
    if (!FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), ContentRoot))
    {
        UE_LOG(LogSaBootstrap, Warning, TEXT("No -SaContentRoot=; the timecycle is not loaded."));
        return;
    }
    const FString Path = FPaths::Combine(ContentRoot, TEXT("data"), TEXT("timecyc.dat"));
    TArray<uint8> FileBytes;
    if (!FFileHelper::LoadFileToArray(FileBytes, *Path))
    {
        UE_LOG(LogSaBootstrap, Error, TEXT("Could not read %s."), *Path);
        SaStatusNote(FString::Printf(TEXT("Timecycle: could not read %s"), *Path));
        return;
    }
    std::string Error;
    // Deviation (the user's decision, bug 126): SilentPatch's timecycle fix is the port's default
    // (TimecycDatMissingDataFix: dirMult 1 where the stock file has no 52nd field, so peds and
    // vehicles get the directional light the reference installation shows, and the broken
    // RAINY_COUNTRYSIDE line). -SaExeDirectionalLight reads the file as the executable.
    const bool bExeDirectional = FParse::Param(SaCommandLine(), TEXT("SaExeDirectionalLight"));
    TimeCycleLoaded = TimeCycle.Load(
        std::string_view(reinterpret_cast<const char*>(FileBytes.GetData()), FileBytes.Num()), &Error,
        !bExeDirectional);
    UE_LOG(LogSaBootstrap, Display, TEXT("Timecycle: dirMult %s (directional light on peds and vehicles %s)."),
        bExeDirectional ? TEXT("0 as the executable leaves it (-SaExeDirectionalLight)") : TEXT("1, SilentPatch's fix"),
        bExeDirectional ? TEXT("off") : TEXT("on"));
    SaStatusNote(FString::Printf(TEXT("Timecycle: %s from %s"), TimeCycleLoaded ? TEXT("loaded") : TEXT("NOT loaded"), *Path));
    if (TimeCycleLoaded)
    {
        UE_LOG(LogSaBootstrap, Display, TEXT("Timecycle loaded from %s."), *Path);
        // CFileLoader::LoadScene reads the tcyc sections of the text IPLs of the level files
        // (default.dat, then gta.dat) into CTimeCycle::m_aBoxes (LoadTimeCyclesModifier 0x5B81D0):
        // far clip and LOD distance of the country towns, the extra colours of two zones.
        // -SaNoTimeCycleBoxes (diagnostic): without them, as the port was before (colour survey).
        int32 Boxes = 0;
        for (const TCHAR* Level : {TEXT("maps/default.dat"), TEXT("maps/gta.dat")})
        {
            if (FParse::Param(SaCommandLine(), TEXT("SaNoTimeCycleBoxes")))
            {
                break;
            }
            FString LevelText;
            if (!FFileHelper::LoadFileToString(LevelText, *FPaths::Combine(ContentRoot, Level)))
            {
                continue;
            }
            for (const sa::LevelDirective& Directive : sa::ParseLevelFile(TCHAR_TO_UTF8(*LevelText)))
            {
                TArray<uint8> IplBytes;
                if (Directive.keyword != "IPL" ||
                    !FFileHelper::LoadFileToArray(IplBytes, *FPaths::Combine(ContentRoot, UTF8_TO_TCHAR(Directive.path.c_str())),
                        FILEREAD_Silent) ||
                    (IplBytes.Num() >= 4 && FMemory::Memcmp(IplBytes.GetData(), "bnry", 4) == 0))
                {
                    continue;
                }
                Boxes += static_cast<int32>(TimeCycle.AddIplModifiers(
                    std::string_view(reinterpret_cast<const char*>(IplBytes.GetData()), IplBytes.Num())));
            }
        }
        UE_LOG(LogSaBootstrap, Display, TEXT("Timecycle: %d boxes from the tcyc sections of the level IPLs."), Boxes);
        // CStreaming::ReadIniFile (0x5BCCD0): stream.ini of the game folder, which holds the content
        // folder; pe_lightchangerate/basecap/basemult tune the colour filter's player lighting.
        FString StreamIni;
        const FString StreamIniPath = FPaths::Combine(ContentRoot, TEXT(".."), TEXT("stream.ini"));
        if (FFileHelper::LoadFileToString(StreamIni, *StreamIniPath))
        {
            ColourFilterTuning = sa::ReadStreamIni(TCHAR_TO_UTF8(*StreamIni));
        }
        // The first CPostEffects::Render sets the smoothed lighting to pe_lightingbasecap.
        ColourFilterLight.smoothed = ColourFilterTuning.baseCap;
        UE_LOG(LogSaBootstrap, Display, TEXT("Colour filter: player lighting rate %g, cap %g, mult %g (%s)."),
            ColourFilterTuning.changeRate, ColourFilterTuning.baseCap, ColourFilterTuning.baseMult,
            StreamIni.IsEmpty() ? TEXT("no stream.ini beside the content: the executable's values") : *StreamIniPath);
    }
    else
    {
        UE_LOG(LogSaBootstrap, Error, TEXT("%s: %hs"), *Path, Error.c_str());
    }
}

sa::Vector3 ASaBootstrapGameMode::GtaCamera(sa::Vector3* Forward) const
{
    // Unreal (x, y, z) cm -> GTA (x, -y, z) m, relative to the level's GTA origin.
    if (DrawnCameraSet)
    {
        if (Forward)
        {
            *Forward = DrawnCameraForward;
        }
        return DrawnCameraPosition;
    }
    const APlayerController* Player = GetWorld()->GetFirstPlayerController();
    if (!Player || !Player->PlayerCameraManager)
    {
        return GtaOrigin;
    }
    const FVector Location = Player->PlayerCameraManager->GetCameraLocation();
    if (Forward)
    {
        const FVector Direction = Player->PlayerCameraManager->GetCameraRotation().Vector();
        *Forward = {static_cast<float>(Direction.X), -static_cast<float>(Direction.Y), static_cast<float>(Direction.Z)};
    }
    return {GtaOrigin.x + static_cast<float>(Location.X) / 100.0f, GtaOrigin.y - static_cast<float>(Location.Y) / 100.0f,
        GtaOrigin.z + static_cast<float>(Location.Z) / 100.0f};
}

namespace {

sa::Vector3 JsonVector(const TArray<TSharedPtr<FJsonValue>>& Values)
{
    return {static_cast<float>(Values[0]->AsNumber()), static_cast<float>(Values[1]->AsNumber()),
        static_cast<float>(Values[2]->AsNumber())};
}

// Unreal direction -> GTA direction (x, -y, z).
sa::Vector3 GtaDirection(const FVector& Direction)
{
    return {static_cast<float>(Direction.X), -static_cast<float>(Direction.Y), static_cast<float>(Direction.Z)};
}

}

void ASaBootstrapGameMode::BuildRenderer()
{
    // Buildings and dummies from the scene's world batches, in batch and instance order.
    // There is no CStreaming yet: every model in the scene is resident.
    TMap<int32, int32> ModelIndex;
    TMap<int32, int32> TimePairs;
    TMap<FString, int32> EntityByKey;
    TArray<FString> LodKeys;
    for (TActorIterator<ASaWorldBatch> It(GetWorld()); It; ++It)
    {
        ASaWorldBatch* Batch = *It;
        TSharedPtr<FJsonObject> Metadata;
        const auto Reader = TJsonReaderFactory<>::Create(Batch->GetResourceMetadata());
        const TArray<TSharedPtr<FJsonValue>>* Placements = nullptr;
        if (!FJsonSerializer::Deserialize(Reader, Metadata) || !Metadata.IsValid() ||
            !Metadata->TryGetArrayField(TEXT("placements"), Placements) ||
            Placements->Num() != Batch->GetPlacementKeys().Num())
        {
            UE_LOG(LogSaBootstrap, Error, TEXT("World batch %s has no renderer metadata; rebuild the scene."),
                *Batch->GetName());
            continue;
        }
        const TSharedPtr<FJsonObject> Root = Metadata->GetObjectField(TEXT("root"));
        sa::RenderModel Model;
        Model.drawDistance = static_cast<float>(Root->GetNumberField(TEXT("drawDistance")));
        const TSharedPtr<FJsonObject>* Bounds = nullptr;
        float BottomZ = 0.f;
        if (Root->TryGetObjectField(TEXT("collisionBounds"), Bounds))
        {
            Model.boundRadius = static_cast<float>((*Bounds)->GetNumberField(TEXT("radius")));
            Model.boundCentre = JsonVector((*Bounds)->GetArrayField(TEXT("center")));
            Model.hasColModel = true;
            BottomZ = JsonVector((*Bounds)->GetArrayField(TEXT("min"))).z;
        }
        // CFileLoader::LoadScene (0x5B5293): a single-child LOD shares its child's collision
        // model. WorldRenderer::SetupLods does that for children in the scene; the scene script
        // records the child's bounds for LODs whose child lies outside the crop.
        const TSharedPtr<FJsonObject>* LodBounds = nullptr;
        if (Metadata->TryGetObjectField(TEXT("lodCollisionBounds"), LodBounds))
        {
            Model.boundRadius = static_cast<float>((*LodBounds)->GetNumberField(TEXT("radius")));
            Model.boundCentre = JsonVector((*LodBounds)->GetArrayField(TEXT("center")));
            Model.hasColModel = true;
        }
        int32 TimeOn = 0;
        int32 TimeOff = 0;
        if (Root->TryGetNumberField(TEXT("timeOn"), TimeOn) && Root->TryGetNumberField(TEXT("timeOff"), TimeOff))
        {
            Model.timed = true;
            Model.timeOn = static_cast<std::uint8_t>(TimeOn);
            Model.timeOff = static_cast<std::uint8_t>(TimeOff);
            int32 Pair = -1;
            TimePairs.Add(Batch->GetLegacyModelId(),
                Metadata->TryGetNumberField(TEXT("timePairModelId"), Pair) ? Pair : -1);
        }
        bool DrawLast = false;
        const TArray<TSharedPtr<FJsonValue>>* Flags = nullptr;
        if (Root->TryGetArrayField(TEXT("flags"), Flags))
        {
            for (const auto& Flag : *Flags)
            {
                DrawLast |= Flag->AsString() == TEXT("drawLast");
            }
        }
        const int32 ModelId = Renderer.AddModel(Model);
        ModelIndex.Add(Batch->GetLegacyModelId(), ModelId);
        RenderedBatches.Add(Batch);
        auto* Instances = Batch->GetInstances();
        Instances->SetNumCustomDataFloats(1);
        for (int32 Index = 0; Index < Placements->Num(); ++Index)
        {
            const TSharedPtr<FJsonObject> Placement = (*Placements)[Index]->AsObject();
            sa::RenderEntity Entity;
            Entity.model = ModelId;
            Entity.position = JsonVector(Placement->GetArrayField(TEXT("position")));
            const auto& Axes = Placement->GetArrayField(TEXT("axes"));
            Entity.right = JsonVector(Axes[0]->AsArray());
            Entity.forward = JsonVector(Axes[1]->AsArray());
            Entity.up = JsonVector(Axes[2]->AsArray());
            // CFileLoader::LoadObjectInstance (0x538316): the IPL instance type bits.
            const auto IplFlags = static_cast<uint32>(Placement->GetNumberField(TEXT("flags")));
            Entity.areaCode = static_cast<std::uint8_t>(IplFlags & 0xFF);
            Entity.underwater = (IplFlags & 0x400) != 0 || BottomZ + Entity.position.z < 0.f;
            Entity.tunnel = (IplFlags & 0x800) != 0;
            Entity.tunnelTransition = (IplFlags & 0x1000) != 0;
            Entity.drawLast = DrawLast;
            Entity.numLodChildren = static_cast<std::uint8_t>(Placement->GetNumberField(TEXT("children")));
            const int32 EntityIndex = Renderer.AddEntity(Entity);
            EntityByKey.Add(Placement->GetStringField(TEXT("key")), EntityIndex);
            FString LodKey;
            Placement->TryGetStringField(TEXT("lod"), LodKey);
            LodKeys.Add(LodKey);
            RenderedInstances.Add({Batch, Index});
            EntityModelNames.Add(Metadata->GetStringField(TEXT("name")));
            Instances->SetCustomDataValue(Index, 0, 0.f, false);
        }
    }
    for (int32 Index = 0; Index < LodKeys.Num(); ++Index)
    {
        if (LodKeys[Index].IsEmpty())
        {
            continue;
        }
        if (const int32* Lod = EntityByKey.Find(LodKeys[Index]))
        {
            Renderer.Entity(Index).lod = *Lod;
        }
        else
        {
            UE_LOG(LogSaBootstrap, Error, TEXT("LOD %s is not in the scene."), *LodKeys[Index]);
        }
    }
    for (const auto& [LegacyId, Pair] : TimePairs)
    {
        // A partner model outside the scene is never streamed in: present but not loaded.
        int32 Other = -1;
        if (Pair >= 0)
        {
            if (const int32* PairModel = ModelIndex.Find(Pair))
            {
                Other = *PairModel;
            }
            else
            {
                sa::RenderModel Missing;
                Missing.loaded = false;
                Other = Renderer.AddModel(Missing);
                ModelIndex.Add(Pair, Other);
            }
        }
        Renderer.Model(ModelIndex[LegacyId]).otherTimeModel = Other;
    }
    // The IPL child counts come from the full map. CCamera::Init leaves
    // m_fLODDistMultiplier at 1 when CFileLoader::LoadScene marks big buildings.
    Renderer.SetupLods(1.0f, false);
    EntityFade.Init(-1.f, RenderedInstances.Num());
    for (ASaWorldBatch* Batch : RenderedBatches)
    {
        Batch->GetInstances()->MarkRenderStateDirty();
    }
    UE_LOG(LogSaBootstrap, Display, TEXT("Renderer: %d entities in %d batches, draw distance %.3f."),
        RenderedInstances.Num(), RenderedBatches.Num(), LodDistScale);
    FString ContentRoot;
    if (RenderedBatches.IsEmpty() && FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), ContentRoot))
    {
        // CCamera::Init leaves m_fLODDistMultiplier at 1 when CFileLoader::LoadScene runs.
        Streamer = MakeUnique<FSaWorldStreamer>();
        Streamed = MakeUnique<FStreamedState>();
        Streamer->OnDummy = [this](int32 Entity, int32 CollisionEntity, bool bAdded)
        {
            StreamedDummy(Entity, CollisionEntity, bAdded);
        };
        if (!Streamer->Initialise(GetWorld(), ContentRoot, &Collision, 1.0f))
        {
            Streamer.Reset();
        }
        else
        {
            uint32 MemoryKb = 0;
            FParse::Value(SaCommandLine(), TEXT("SaStreamMemory="), MemoryKb);
            if (MemoryKb > 0)
            {
                Streamer->Streaming().SetMemoryAvailable(MemoryKb * 1024u);
            }
            // -SaPreload: the preload of StartLoadingScreen for a run without the front end,
            // waited for here (unattended runs, measurements).
            if (SaRunParam(TEXT("SaPreload")))
            {
                Streamer->StartPreload();
                Streamer->WaitForPreload();
            }
        }
    }
}

float ASaBootstrapGameMode::StreamDrawBoost() const
{
    return Streamer ? Streamer->DrawDistanceBoost() : 1.f;
}

void ASaBootstrapGameMode::UpdateRenderer(float FarClip, float TimecycleLodDistMult)
{
    const APlayerController* Player = GetWorld()->GetFirstPlayerController();
    if ((RenderedInstances.IsEmpty() && !Streamer) || !Player || !Player->PlayerCameraManager)
    {
        return;
    }
    // The camera drawn this frame (DrawCamera), not the manager's pose of the frame before.
    const sa::Vector3 Forward = DrawnCameraForward;
    const sa::Vector3 Up = DrawnCameraUp;
    // GTA camera matrices are right-handed: right = forward x up.
    const sa::Vector3 Right{Forward.y * Up.z - Forward.z * Up.y, Forward.z * Up.x - Forward.x * Up.z,
        Forward.x * Up.y - Forward.y * Up.x};
    const sa::Vector3 Position = GtaCamera(nullptr);
    FVector2D ViewportSize(1280, 720);
    if (GEngine && GEngine->GameViewport)
    {
        GEngine->GameViewport->GetViewportSize(ViewportSize);
    }
    // CDraw::ms_fFOV is the horizontal angle; the Unreal camera's horizontal FOV stands in.
    const float Fov = Player->PlayerCameraManager->GetFOVAngle();
    sa::RendererInputs Inputs;
    // CCamera::CalculateFrustumPlanes (0x514D60) scales the vertical normals by
    // RsGlobal.maximumHeight / maximumWidth, the video mode's own shape, not the view window's
    // (CDraw::ms_fAspectRatio). The vertical planes use the horizontal half angle, so they lie
    // outside the drawn picture whatever the ratio.
    Inputs.camera = sa::CameraFrustum::Make(Position, Right, Forward, Up, Fov,
        static_cast<std::int32_t>(ViewportSize.X), static_cast<std::int32_t>(ViewportSize.Y),
        GNearClippingPlane / 100.f, FarClip);
    Inputs.farClipPlane = FarClip;
    // Bug 151 (a deviation): the streamed world draws farther (StreamDrawBoost, 1 with -SaStreamExe).
    Inputs.lodDistMultiplier = sa::LodDistanceMultiplier(Fov, LodDistScale) * StreamDrawBoost();
    // No player ped yet: the camera stands in for the player in the normal world.
    Inputs.lowLodDistScale = sa::LowLodDistanceScale(true, Position.z, TimecycleLodDistMult);
    // ConstructRenderList (0x55570D): tunnel attributes at the camera position.
    const std::int32_t Tunnel = Zones.FindTunnelAttributesForCoors(Position);
    Inputs.renderTunnels = (Tunnel & (sa::kCullTunnel | sa::kCullTunnelTransition)) != 0;
    Inputs.renderOutsideTunnels = (Tunnel & sa::kCullTunnelTransition) != 0 || (Tunnel & sa::kCullTunnel) == 0;
    Inputs.currArea = CurrArea;
    Inputs.clockHours = Clock.State().hours;
    Inputs.inTheSky = Streamed && Streamed->bInTheSky;
    // CEntity::PreRender's model alpha (+16) once per 30 FPS frame of game time, not per drawn
    // frame (RendererInputs::alphaFrames); the first list counts one.
    const uint32 AlphaFrameCounter = StepFrameCounter();
    Inputs.alphaFrames = bRendererAlphaFrameKnown
        ? static_cast<std::int32_t>(FMath::Min<uint32>(AlphaFrameCounter - RendererAlphaFrameCounter, 16u)) : 1;
    RendererAlphaFrameCounter = AlphaFrameCounter;
    bRendererAlphaFrameKnown = true;
    // CRenderer::ConstructRenderList (0x555859): COcclusion for this camera before the scan; its
    // far-list walk once per 30 FPS frame of game time (docs/adr/0157-occlusion.ru.md).
    Inputs.occlusion = PrepareOcclusion(Position, Right, Forward, Up, Fov, static_cast<int32>(ViewportSize.X),
        static_cast<int32>(ViewportSize.Y), Inputs.alphaFrames);
    if (Streamer)
    {
        UpdateStreamedWorld(Inputs, TimecycleLodDistMult);
        return;
    }
    const auto& Lists = Renderer.ConstructRenderList(Inputs);

    TArray<float> Fade;
    Fade.Init(0.f, RenderedInstances.Num());
    for (const auto Index : Lists.visibleEntities)
    {
        Fade[Index] = 1.f;
    }
    for (const auto Index : Lists.visibleLods)
    {
        Fade[Index] = 1.f;
    }
    FadingEntities = 0;
    for (const auto* List : {&Lists.alphaEntities, &Lists.alphaUnderwaterEntities})
    {
        for (const auto& Entry : *List)
        {
            // CVisibilityPlugins::RenderEntity: a distance-faded entity draws with
            // CalculateFadingAtomicAlpha, a draw-last one with its own alpha.
            if (Renderer.Entities()[Entry.entity].distanceFade)
            {
                Fade[Entry.entity] = static_cast<float>(Renderer.FadingAlpha(Entry.entity, Entry.distance)) / 255.f;
                ++FadingEntities;
            }
            else
            {
                Fade[Entry.entity] = 1.f;
            }
        }
    }
    DrawnEntities = 0;
    DrawnLods = 0;
    TSet<ASaWorldBatch*> Dirty;
    for (int32 Index = 0; Index < RenderedInstances.Num(); ++Index)
    {
        if (Fade[Index] > 0.f)
        {
            ++(Renderer.Entities()[Index].numLodChildren > 0 ? DrawnLods : DrawnEntities);
        }
        if (Fade[Index] != EntityFade[Index])
        {
            EntityFade[Index] = Fade[Index];
            const auto& Rendered = RenderedInstances[Index];
            Rendered.Batch->GetInstances()->SetCustomDataValue(Rendered.Instance, 0, Fade[Index], false);
            Dirty.Add(Rendered.Batch);
        }
    }
    // MarkRenderInstancesDirty measured no different within run-to-run noise.
    for (ASaWorldBatch* Batch : Dirty)
    {
        Batch->GetInstances()->MarkRenderStateDirty();
    }
    DirtyBatchUpdates += Dirty.Num();
}

void ASaBootstrapGameMode::UpdateWorldParameters()
{
    const auto& State = Clock.State();
    // CGame::Process order: CClock::Update, CWeather::Update, ..., CTimeCycle::Update.
    sa::WeatherInputs Conditions;
    Conditions.hours = State.hours;
    Conditions.minutes = State.minutes;
    Conditions.seconds = State.seconds;
    Conditions.timeInMilliseconds = Timer.State().timeInMilliseconds;
    Conditions.frameCounter = StepFrameCounter();
    Conditions.rate = Rate;
    Conditions.timeStep = Timer.State().timeStep;
    // The step's camera (TheCamera after CCamera::Process), not the one drawn between steps.
    Conditions.cameraPosition = StepCameraPosition(&Conditions.cameraForward);
    // CCullZones flags cached by the previous frame's CCullZones::Update. There is no
    // player ped yet: the camera stands in for the player.
    Conditions.camNoRain = Zones.CamNoRain();
    Conditions.playerNoRain = Zones.PlayerNoRain();
    Conditions.cameraTunnelZone = Zones.CameraTunnelZone();
    Conditions.underWaterness = CameraUnderWaterness;
    Conditions.vectorToSunZ = TimeCycle.VectorToSun().z;
    Conditions.waterFogAlpha = TimeCycle.Current().waterFogAlpha;
    const auto ListBefore = GameWeather.State().weatherTypeInList;
    const auto NewBefore = GameWeather.State().newWeatherType;
    const float InterpolationBefore = GameWeather.State().interpolationValue;
    const sa::WeatherEvents WeatherHappened = GameWeather.Update(Conditions, Random);
    // CWeather::Update ends with CWeather::AddRain (0x72C7C0).
    StepWeatherRain(Conditions);
    const auto& Weather = GameWeather.State();
    ASaVehicle::ComponentWeather = {Weather.oldWeatherType, Weather.newWeatherType};
    if (Audio)
    {
        // CWeather::Update: AE_THUNDER when the lightning's sound is due (0x72BB37), then
        // CAEWeatherAudioEntity::Service at its end (0x72C890). Interiors are not ported: area 0.
        sa::AudioWeatherInputs WeatherAudio;
        WeatherAudio.rain = Weather.rain;
        WeatherAudio.windClipped = Weather.windClipped;
        WeatherAudio.lightningDuration = Weather.lightningDuration;
        WeatherAudio.playerNoRain = Conditions.playerNoRain;
        WeatherAudio.camNoRain = Conditions.camNoRain;
        WeatherAudio.cameraZ = Conditions.cameraPosition.z;
        Audio->Weather(WeatherHappened.thunder, WeatherAudio);
    }
    if (Weather.weatherTypeInList != ListBefore || Weather.newWeatherType != NewBefore)
    {
        UE_LOG(LogSaBootstrap, Display,
            TEXT("Weather %d->%d at %02u:%02u:%02u (interpolation %.6f -> %.6f, region %d, camera %.1f,%.1f,%.1f)"),
            Weather.oldWeatherType, Weather.newWeatherType, static_cast<unsigned>(State.hours),
            static_cast<unsigned>(State.minutes), static_cast<unsigned>(State.seconds), InterpolationBefore,
            Weather.interpolationValue, static_cast<int>(Weather.weatherRegion), Conditions.cameraPosition.x,
            Conditions.cameraPosition.y, Conditions.cameraPosition.z);
    }

    // CGame::Process calls CCullZones::Update after CWeather::Update and CCamera::Process
    // (0x53C110). The military-zone wanted level has no receiver yet.
    if (WaterLoaded)
    {
        // CCamera::Process (0x52CC32): submersion of a point 0.4 m ahead of the camera.
        // CWaterLevel::m_nWaterTimeOffset stays 0 without scripts.
        sa::WaterSubmersionInputs WaterInputs;
        WaterInputs.cameraPosition = Conditions.cameraPosition;
        WaterInputs.cameraForward = Conditions.cameraForward;
        WaterInputs.previousCameraDepth = CameraWaterDepth;
        WaterInputs.waves = {Timer.State().timeInMilliseconds, 0, Weather.wavyness, Weather.sunGlare};
        const auto Submersion = Water.CalculateSubmersion(WaterInputs);
        CameraWaterDepth = Submersion.cameraDepth;
        CameraUnderWaterness = Submersion.underWaterness;
    }
    sa::CullZoneInputs ZoneInputs;
    ZoneInputs.frameCounter = StepFrameCounter();
    ZoneInputs.cameraPosition = Conditions.cameraPosition;
    ZoneInputs.playerPosition = Conditions.cameraPosition;
    Zones.Update(ZoneInputs);

    const float Minutes = sa::ClockMinutesToday(State.hours, State.minutes, State.seconds);
    const float Balance = BalanceOverridden ? BalanceOverride : sa::DayNightBalance(Minutes);
    // CCustomBuildingRenderer::UpdateDayNightBalanceParam: the balance the collision lighting
    // of the next frame's physics and PreRender blends with.
    DNBalance = Balance;
    if (PedPhysicsWorld)
    {
        PedPhysicsWorld->dnBalance = Balance;
    }
    if (!WorldParameters)
    {
        return;
    }
    UKismetMaterialLibrary::SetScalarParameterValue(this, WorldParameters, TEXT("DNBalance"), Balance);
    if (!TimeCycleLoaded)
    {
        return;
    }
    sa::TimeCycleInputs Inputs;
    Inputs.hoursToday = sa::ClockHoursToday(State.hours, State.minutes, State.seconds);
    Inputs.minutesToday = Minutes;
    Inputs.oldWeather = Weather.oldWeatherType;
    Inputs.newWeather = Weather.newWeatherType;
    Inputs.weatherInterpolation = Weather.interpolationValue;
    Inputs.underwaterness = Weather.underWaterness;
    Inputs.inTunnelness = Weather.inTunnelness;
    Inputs.scriptsForceRain = Weather.scriptsForceRain;
    Inputs.timeStep = Conditions.timeStep;
    Inputs.cameraPosition = Conditions.cameraPosition;
    Inputs.cameraForwardZ = Conditions.cameraForward.z;
    TimeCycle.Update(Inputs);
    const auto& Colours = TimeCycle.Current();
    // The PC building pipeline adds CTimeCycle ambient times CCoronas::LightsMult (the sun in
    // view dims it to 0.6, SaBootstrapCoronas.cpp; the value of the last step's CCoronas::Update).
    const float LightsMult = CoronasLightsMult();
    UKismetMaterialLibrary::SetVectorParameterValue(this, WorldParameters, TEXT("Ambient"),
        FLinearColor(TimeCycle.AmbientRed() * LightsMult, TimeCycle.AmbientGreen() * LightsMult,
            TimeCycle.AmbientBlue() * LightsMult, 0.f));
    UKismetMaterialLibrary::SetVectorParameterValue(this, WorldParameters, TEXT("SkyTop"),
        GameBytes(Colours.skyTopRed, Colours.skyTopGreen, Colours.skyTopBlue));
    // Idle (app_game.cpp): a lightning flash sets the fog colour, which is the sky bottom
    // colour, to white before the scene renders; RenderWare fogs from fogPlane to farPlane.
    const FLinearColor SkyBottom = Weather.lightningFlash
        ? GameBytes(255.f, 255.f, 255.f)
        : GameBytes(Colours.skyBottomRed, Colours.skyBottomGreen, Colours.skyBottomBlue);
    UKismetMaterialLibrary::SetVectorParameterValue(this, WorldParameters, TEXT("SkyBottom"), SkyBottom);
    UKismetMaterialLibrary::SetVectorParameterValue(this, WorldParameters, TEXT("FogColour"), SkyBottom);
    // The debug menu's "no haze" (a debug deviation): the fog starts at the far clip, so nothing
    // short of it is fogged and the far clip itself is unchanged.
    UKismetMaterialLibrary::SetScalarParameterValue(this, WorldParameters, TEXT("FogStart"),
        bDebugNoHaze ? Colours.farClip : Colours.fogStart);
    UKismetMaterialLibrary::SetScalarParameterValue(this, WorldParameters, TEXT("FarClip"), Colours.farClip);
    const auto Grey = sa::SkyBelowHorizon(TimeCycle, Inputs.cameraPosition.z, Weather.foggyness);
    UKismetMaterialLibrary::SetVectorParameterValue(this, WorldParameters, TEXT("BelowHorizon"),
        GameBytes(Grey.red, Grey.green, Grey.blue));
    // CPostEffects::Render without the player lighting factor (no player ped yet).
    // CPostEffects::Render (0x704825..0x704D0B): with a player, both passes are strengthened in
    // dark places by its smoothed lighting from the collision under it (sa::ColourFilter).
    sa::ColourFilterInputs FilterInputs;
    FilterInputs.pass1 = TimeCycle.PostFx1();
    FilterInputs.pass2 = TimeCycle.PostFx2();
    FilterInputs.hasPlayer = PedActor != nullptr;
    FilterInputs.playerLighting = sa::GetLightingFromCol(TimeCycle, PedPhysics.contactSurfaceBrightness, false);
    FilterInputs.timeStep = Conditions.timeStep;
    if (SurveyActive() && SurveyIndex >= 0 && SurveyShots[SurveyIndex].FilterLight >= 0.f)
    {
        // The colour survey's frame: the original's smoothed value of that frame.
        FilterInputs.hasPlayer = true;
        FilterInputs.playerLighting = SurveyShots[SurveyIndex].FilterLight;
        ColourFilterLight.smoothed = SurveyShots[SurveyIndex].FilterLight;
    }
    if (!FilterInputs.hasPlayer)
    {
        static TSaPerRun<bool> bLogged;
        if (!bLogged)
        {
            bLogged = true;
            UE_LOG(LogSaBootstrap, Display, TEXT("Colour filter: no player ped, the passes are not scaled by its lighting (the executable reads an unwritten stack slot)."));
        }
    }
    const sa::ColourFilterPasses Filter = sa::ApplyPlayerLightToColourFilter(ColourFilterLight, FilterInputs, ColourFilterTuning);
    auto Pass1 = Filter.pass1;
    auto Pass2 = Filter.pass2;
    // -SaNoColourFilter (diagnostic): no colour filter, as FrameCapture's "nofilter" frames of the
    // original (CPostEffects::ColourFilter patched to ret), for the colour survey's bisection.
    const bool bNoColourFilter = SaRunParam(TEXT("SaNoColourFilter"));
    if (bNoColourFilter)
    {
        Pass1.alpha = 0;
        Pass2.alpha = 0;
    }
    UKismetMaterialLibrary::SetVectorParameterValue(this, WorldParameters, TEXT("PostFx1"),
        GameBytes(Pass1.red, Pass1.green, Pass1.blue, Pass1.alpha));
    UKismetMaterialLibrary::SetVectorParameterValue(this, WorldParameters, TEXT("PostFx2"),
        GameBytes(Pass2.red, Pass2.green, Pass2.blue, Pass2.alpha));
    // Keys for the executable's look where bug 156 deviates in materials (docs/notes/sky-dither.ru.md):
    // -SaNoOutputDither: no final dither of the colour filter (tools/ue_sky_dither.py), the frame
    // reaches the display's 8 bits undithered; -SaSkyLinear: the sky's linear ramps instead of the
    // smoothstep ones (tools/ue_sky_smooth.py).
    struct FMaterialKey
    {
        const TCHAR* Switch;
        const TCHAR* Parameter;
        const TCHAR* Script;
        bool bChecked = false;
        bool bOn = false;
    };
    static TSaPerRun<TArray<FMaterialKey>> MaterialKeys(TArray<FMaterialKey>{
        {TEXT("SaNoOutputDither"), TEXT("OutputDither"), TEXT("tools/ue_sky_dither.py")},
        {TEXT("SaSkyLinear"), TEXT("SkySmooth"), TEXT("tools/ue_sky_smooth.py")}});
    for (FMaterialKey& Key : MaterialKeys.Get())
    {
        if (!Key.bChecked)
        {
            Key.bChecked = true;
            if (FParse::Param(SaCommandLine(), Key.Switch))
            {
                Key.bOn = WorldParameters && WorldParameters->GetScalarParameterByName(Key.Parameter) != nullptr;
                if (Key.bOn)
                {
                    UE_LOG(LogSaBootstrap, Display, TEXT("-%s: %s = 0, as the executable."), Key.Switch, Key.Parameter);
                }
                else
                {
                    UE_LOG(LogSaBootstrap, Warning, TEXT("-%s has no effect: MPC_GtaWorld has no %s (run %s)."), Key.Switch, Key.Parameter, Key.Script);
                }
            }
        }
        if (Key.bOn)
        {
            UKismetMaterialLibrary::SetScalarParameterValue(this, WorldParameters, Key.Parameter, 0.f);
        }
    }
    // Ped lights: SetLightsWithTimeOfDayColour once per frame, then CPed::SetupLighting and
    // CVehicle::SetupLighting (CRenderer::SetupLightingForEntity). No point lights yet
    // (GenerateLightsAffectingObject returns 1); CCoronas::LightsMult as above. The multiplier
    // follows each entity's contact surface brightness: the ped's from its ground line
    // (CPed::ProcessEntityCollision), the car's from its wheels (CVehicle::PreRender); a ped in
    // a vehicle takes the vehicle's (the tail of CPed::PreRender, 0x5E764E).
    const sa::FrameLights Frame = sa::SetLightsWithTimeOfDayColour(TimeCycle, CoronasLightsMult(), Weather.lightningFlash);
    if (Vehicle && PlayerInVehicle)
    {
        PedPhysics.contactSurfaceBrightness = Vehicle->Physics().contactSurfaceBrightness;
    }
    const sa::EntityLights Ped = sa::SetLightColoursForPedsCarsAndObjects(TimeCycle, Frame,
        sa::EntityLightingMultiplier(TimeCycle, PedPhysics.contactSurfaceBrightness, 1.0f));
    if (Vehicle)
    {
        LightVehicle(*Vehicle, Frame);
    }
    // Every car is lit where it is drawn (CVehicle::PreRender, then CVehicle::SetupLighting):
    // the script cars too (the INTRO's BMX, the cars the player left), which no step loop lights.
    // They are not stepped while parked, so their wheel lighting bytes keep the value of their
    // last step, or the CVehicle constructor's 0x48 for one never driven (logged once).
    for (ASaVehicle* Car : ScriptCars)
    {
        if (!Car || Car == Vehicle.Get() || IsTrafficCar(Car))
        {
            continue;
        }
        Car->CalculateLightingFromCollision(DNBalance);
        LightVehicle(*Car, Frame);
        static TSaPerRun<bool> bLoggedParkedLighting;
        if (!bLoggedParkedLighting && Car->Physics().collisionLighting == std::array<std::uint8_t, 4>{0x48, 0x48, 0x48, 0x48})
        {
            bLoggedParkedLighting = true;
            UE_LOG(LogSaBootstrap, Display, TEXT("Vehicle lights: parked script car %s has not stepped; its wheels' "
                "surface lighting is the constructor's 0x48 (CAutomobile::ProcessEntityCollision does not run for it)."),
                *Car->Model().Name);
        }
    }
    PedLights = Ped; // CPed::SetupLighting for the vertex lighting of the next skinning
    // CCutsceneObject::SetupLighting (0x553F40) -> SetupLightingForEntity: the constructor's
    // contact surface brightness 0.5 (0x5B19D0), which nothing changes for a cutscene object.
    CutsceneLights = sa::SetLightColoursForPedsCarsAndObjects(TimeCycle, Frame,
        sa::EntityLightingMultiplier(TimeCycle, 0.5f, 1.0f));
    // The ped material's parameters (M_GtaPed, used where M_GtaPedVertex is not cooked) light
    // the cutscene objects while a cutscene hides the player.
    const sa::EntityLights& Shared = CutscenePlayer && CutscenePlayer->IsProcessing() ? CutsceneLights : Ped;
    UKismetMaterialLibrary::SetVectorParameterValue(this, WorldParameters, TEXT("PedAmbient"),
        FLinearColor(Shared.ambientRed, Shared.ambientGreen, Shared.ambientBlue, 0.f));
    UKismetMaterialLibrary::SetVectorParameterValue(this, WorldParameters, TEXT("PedDirectional"),
        FLinearColor(Shared.directionalRed, Shared.directionalGreen, Shared.directionalBlue, 0.f));
    // GTA (x, y, z) is Unreal (x, -y, z) in this level.
    UKismetMaterialLibrary::SetVectorParameterValue(this, WorldParameters, TEXT("PedLightAt"),
        FLinearColor(Shared.directionalAt.x, -Shared.directionalAt.y, Shared.directionalAt.z, 0.f));
}

namespace {

// The keys a step reads: every key and mouse button the executable has a code for
// (SaBootstrapControls.cpp); bit N is key N.
const TArray<FKey>& StepKeyList()
{
    return SaStepKeyList();
}

}

void ASaBootstrapGameMode::PollInput()
{
    // Every frame: the keys held now and those pressed since the last step (a tap shorter than
    // a step still reaches it), and the mouse counts summed until a step takes them. The pause
    // menu owns the input while it is open.
    APlayerController* Player = GetWorld()->GetFirstPlayerController();
    // ADR 0171: the player controller's tick folds the input the message pump delivered this
    // frame into PlayerInput (UPlayerInput::EvaluateKeyMapState); without an order between the
    // two actors the game mode ticked first and read the previous frame's keys and mouse counts.
    // A prerequisite added now orders the ticks from the next frame on.
    if (Player && !bInputAfterController && !SaRunParam(TEXT("SaInputBeforeController")))
    {
        AddTickPrerequisiteActor(Player);
        bInputAfterController = true;
        UE_LOG(LogSaBootstrap, Display, TEXT("Input: the game mode ticks after %s (reads this frame's input)."), *Player->GetName());
    }
    if (!Player || (Interface && Interface->MenuActive()) || (GraphicsOptions && GraphicsOptions->TakesInput()) ||
        DebugMenuTakesInput())
    {
        KeysDown.reset();
        KeysPressed.reset();
        PendingMouseX = 0.f;
        PendingMouseY = 0.f;
        FrameMouseX = 0.f;
        FrameMouseY = 0.f;
        WheelNotches.Clear();
        WheelNotchRemainder = 0.f;
        return;
    }
    const TArray<FKey>& Keys = StepKeyList();
    KeysDown.reset();
    for (int32 I = 0; I < Keys.Num(); ++I)
    {
        const bool Down = Player->IsInputKeyDown(Keys[I]);
        const std::size_t Bit = static_cast<std::size_t>(I);
        KeysDown.set(Bit, Down);
        if (Down || Player->WasInputKeyJustPressed(Keys[I]))
        {
            KeysPressed.set(Bit);
        }
    }
    // DirectInput gives raw counts; Unreal's key value is scaled by the axis sensitivity
    // (0.07), the raw key value is not. The camera takes them each drawn frame; the step's sum
    // is kept for the trace record.
    if (Player->PlayerInput)
    {
        const float X = Player->PlayerInput->GetRawKeyValue(EKeys::MouseX);
        const float Y = Player->PlayerInput->GetRawKeyValue(EKeys::MouseY);
        SaInputLatency::InputRead(X, Y);
        PendingMouseX += X;
        PendingMouseY += Y;
        FrameMouseX += X;
        FrameMouseY += Y;
        // CMouseControllerState.Z: DirectInput's lZ, 120 a notch (the first-person zoom reads it).
        const float Wheel = Player->PlayerInput->GetRawKeyValue(EKeys::MouseWheelAxis);
        FrameMouseWheel += Wheel * 120.f;
        // The notches for the wheel buttons (bugs 227, 252): whole notches, a high-resolution wheel's
        // part notches kept until they add up.
        WheelNotchRemainder += Wheel;
        const int32 Notches = static_cast<int32>(WheelNotchRemainder);
        WheelNotchRemainder -= static_cast<float>(Notches);
        WheelNotches.AddNotches(Notches);
    }
    // -SaLatencyProbe: a key or mouse move given at a known time.
    LatencyProbeInput();
    // -SaWheelNotchesAt=s:n[,s:n...]: n whole wheel notches (up positive) turned at s seconds of
    // host time, as the mouse would give them (bugs 252, 274; checks without a mouse).
    {
        FString WheelText;
        if (FParse::Value(SaCommandLine(), TEXT("SaWheelNotchesAt="), WheelText, false))
        {
            TArray<FString> Turns;
            WheelText.ParseIntoArray(Turns, TEXT(","));
            while (ScriptedWheelTurnsDone < Turns.Num())
            {
                FString At, Count;
                if (!Turns[ScriptedWheelTurnsDone].Split(TEXT(":"), &At, &Count) ||
                    ElapsedMilliseconds < FCString::Atod(*At) * 1000.0)
                {
                    break;
                }
                WheelNotches.AddNotches(FCString::Atoi(*Count));
                UE_LOG(LogSaBootstrap, Display, TEXT("Controls: %d wheel notch(es) turned at %.3f s."), FCString::Atoi(*Count),
                    ElapsedMilliseconds / 1000.0);
                ++ScriptedWheelTurnsDone;
            }
        }
    }
    if (TraceReplaying())
    {
        // -SaTraceInput=: the recorded steps are the game's only input.
        KeysDown.reset();
        KeysPressed.reset();
        PendingMouseX = 0.f;
        PendingMouseY = 0.f;
        FrameMouseX = 0.f;
        FrameMouseY = 0.f;
        WheelNotches.Clear();
    }
}

void ASaBootstrapGameMode::TakeStepInput()
{
    StepKeys = KeysDown | KeysPressed;
    KeysPressed.reset();
    StepMouseX = PendingMouseX;
    StepMouseY = PendingMouseY;
    PendingMouseX = 0.f;
    PendingMouseY = 0.f;
}

bool ASaBootstrapGameMode::StepKeyDown(const FKey& Key) const
{
    const int32 Index = StepKeyList().IndexOfByKey(Key);
    return Index != INDEX_NONE && StepKeys.test(static_cast<std::size_t>(Index));
}

void ASaBootstrapGameMode::InterfaceTick()
{
    // One tick of the interface at SimHz in real time: CTimer's frame counter and time step as
    // the HUD reads them (its flashes keep the exe's 30 FPS rate), and CAudioEngine::Service
    // while the menu holds the game.
    ++InterfaceTicks;
    InterfaceStepThisFrame += 50.f / static_cast<float>(InterfaceHz());
    if (Audio && Interface && Interface->MenuActive())
    {
        // No game step runs while the menu is open; CAudioEngine::Service still runs once
        // per frame of the original, with the timer paused.
        TickAudio();
    }
}

void ASaBootstrapGameMode::InterfaceFrame(float DeltaSeconds)
{
    // CMenuManager::Process once per drawn frame, as in the exe without its frame limiter, on
    // CTimer's pause-mode clock in real time (the menu's own 30 FPS cadences are kept by
    // sa::ui::FrontendMenu). Escape opens the pause menu, which pauses the game (CTimer's user
    // pause) and covers the screen until it closes.
    InterfacePauseMsExact += static_cast<double>(DeltaSeconds) * 1000.0;
    InterfacePauseMs = 1 + static_cast<uint32>(InterfacePauseMsExact);
    if (!Interface)
    {
        return;
    }
    Interface->SetHasPlayerCheated(Cheats && Cheats->HasPlayerCheated());
    // The graphics screen (SaGraphicsOptions.h) over the pause menu takes its keys: the menu
    // waits, paused, until it closes. The menu's "Graphics" entry shows and switches the mode and
    // opens the screen (docs/notes/graphics-settings.ru.md).
    sa::ui::FrontendMenu& Menu = Interface->FrontendMenuState();
    if (GraphicsOptions)
    {
        Menu.SetGraphicsModern(GraphicsOptions->IsModern());
    }
    if (!GraphicsOptions || !GraphicsOptions->TakesInput())
    {
        Interface->ProcessMenu(GetWorld()->GetFirstPlayerController(), InterfacePlayer());
    }
    if (Menu.TakeGraphicsModeChanged() && GraphicsOptions)
    {
        GraphicsOptions->SetMode(Menu.GraphicsModern() ? sa::gfx::Mode::Modern : sa::gfx::Mode::Original, TEXT("pause menu"));
    }
    if (Menu.TakeGraphicsScreenRequest() && GraphicsOptions)
    {
        GraphicsOptions->OpenScreen(GetWorld()->GetFirstPlayerController(), TEXT("pause menu"));
    }
    if (Interface->TakeGraphicsApplied() && GraphicsOptions)
    {
        GraphicsOptions->ProfileApplied(TEXT("game menu"));
    }
    if (GraphicsOptions)
    {
        Interface->GraphicsFrameTime = GraphicsOptions->LiveFrameText();
    }
    ApplyAntialiasing();
    ApplyAnisotropy();
    ApplyBrightness();
    if (Interface->TakeSaveRequest())
    {
        SaveMenuSettings();
    }
    const bool MenuActive = Interface->MenuActive() || (GraphicsOptions && GraphicsOptions->IsOpen());
    Timer.SetUserPause(MenuActive);
    if (Audio)
    {
        Audio->MenuEvents(Interface->TakeMenuAudioEvents());
    }
    if (MenuActive && !FString(SaCommandLine()).Contains(TEXT("SaDrawDistance=")))
    {
        // The menu's draw distance slider sets CRenderer::ms_lodDistScale directly.
        LodDistScale = MenuSettings.drawDistance;
    }
    if (Interface->QuitRequested())
    {
        EndRun(TEXT("quit from the menu"));
    }
    // The main menu's choice starts the game; the pause menu's restarts it.
    FrontendFrame();
}

void ASaBootstrapGameMode::SimulationStep()
{
    // The main loop's CTimer::Update for a frame of exactly 1/SimHz s, then CGame::Process:
    // the pad, CWorld::Process (the ped, the car, the objects), CCamera::Process, the clock,
    // weather, cull zones and timecycle.
    // A game given by -SaLoadFile= is loaded before the first step (GenericLoad).
    StepSaveGame(true);
    TraceBeginStep();
    Timer.UpdateFixed(TraceRow ? TraceRow->StepMs : StepMilliseconds(SimSteps), TraceRow ? TraceRow->TimeStep : StepTimeStep());
    // Game::Idle (0x53E977): the frame's point lights start empty.
    BeginPointLights();
    UpdateStepRate();
    ++SimSteps;
    TakeStepInput();
    TraceStepInput();
    SyncPlayerStatsInputs();
    // CCutsceneMgr::Update comes first in CGame::Process. While a cutscene is processed the
    // player has no control (the scripts' SET_PLAYER_CONTROL off around LOAD_CUTSCENE ...
    // CLEAR_CUTSCENE): the step's keys and mouse reach only the skip button.
    StepCutscene();
    // SET_PLAYER_CONTROL off (CPad::SetDisablePlayerControls) does the same.
    const bool bControlOff = (CutscenePlayer && CutscenePlayer->IsProcessing()) || (ScriptWorld && !ScriptWorld->PlayerControl()) ||
        bEnexControlsOff; // CPad::DisablePlayerControls bit 8 of an entry/exit
    if (bControlOff)
    {
        // CPad::NewState still comes from the devices; the scripts read it (IS_BUTTON_PRESSED).
        ScriptPadState = DevicePadState(StepKeys, true);
        StepKeys.reset();
        StepMouseX = 0.f;
        StepMouseY = 0.f;
        WheelNotches.Clear();
        TraceRow = nullptr; // the recorded pad and mouse are input too; the row's time is taken
    }
    // CPad::UpdatePads: the step's keys through the action table into CPad 0's state.
    StepControls(!bControlOff);
    // CPad::DisablePlayerControls (+0x10E) as the vehicles and the ped read it: bit 5 from
    // SET_PLAYER_CONTROL off (CPlayerInfo::MakePlayerSafe 0x56E870, from the case 0x47D3C8) and
    // bit 8 from an entry/exit. A bike or car under it brakes to a stop
    // (CBike::ProcessControlInputs 0x6BE954) instead of rolling on (bug 246).
    {
        const std::int16_t Disable = static_cast<std::int16_t>(((ScriptWorld && !ScriptWorld->PlayerControl()) ? 0x20 : 0) |
            (bEnexControlsOff ? 0x100 : 0) | (GarageState && GarageState->bControlsOff ? 0x04 : 0));
        PedPad.disablePlayerControls = Disable;
        if (VehicleSession)
        {
            VehicleSession->Pad.disablePlayerControls = Disable;
        }
    }
    {
        CSV_SCOPED_TIMING_STAT(SaUnreal, StepPed);
        SA_SYSTEM_SCOPE(Peds);
        // Once, or as the weapon tick rate's sub-steps (SaBootstrapWeaponTick.cpp).
        StepPlayerOnFoot();
    }
    StepTrains();
    {
        // CWorld::Process for the vehicles: every ProcessControl (the player's car, then the
        // traffic), then the collision passes over all of them (docs/notes/car-ram.ru.md).
        CSV_SCOPED_TIMING_STAT(SaUnreal, StepVehicle);
        JointVehicles.Reset();
        UpdateHeliSearchLights();
        UpdateVehicle();
        StepTrafficControl();
        StepParkedScriptBikes();
        StepPoliceHelis();
        if (ScriptWorld)
        {
            ScriptWorld->StepCarMissions();
        }
        StepVehiclesJointly();
        StepParkedCars();
    }
    StepCarRecordings(); // the scripts' recorded cars when UpdateVehicle had no test car
    StepPlayerStats();
    PedPassesAfterVehicles();
    // CCamera::Process: MODE_FLYBY (the cutscene's spline, run by StepCutscene) or the follow
    // camera. The follow camera runs per drawn frame (TickCamera); a replayed trace's step is a
    // frame of the original, so there it runs here, with the row's time step and mouse.
    if (!CutsceneCameraActive() && TraceReplaying())
    {
        CSV_SCOPED_TIMING_STAT(SaUnreal, StepCamera);
        StepCamera();
    }
    StepStreamedWorld();
    // CGame::Process after CWorld::Process: CWeapon::UpdateWeapons (CShotInfo::Update, then
    // CExplosion::Update and CProjectileInfo::Update), gFireManager.Update.
    StepShotInfos();
    StepExplosions();
    // After Fx_c::Update (the end of StepExplosions): CSkidmarks::Update and the vehicles'
    // PreRender particles, which the next step's FX update moves.
    StepVehicleFx();
    DrawSkidmarks();
    // CShadows::UpdatePermanentShadows and the dead peds' pools (CTaskSimpleDead), then the stains.
    StepBlood();
    DrawBlood();
    StepThrownProjectiles();
    StepFlyingParts(); // the parts the vehicles' damage code threw off this step, and their matrices
    StepSniperBullets(); // CWeapon::UpdateWeapons ends with CBulletInfo::Update
    StepPedShadows();
    // CCheat::DoCheats, then CClock::Update with its three cheat flags.
    if (Cheats)
    {
        Cheats->Step();
    }
    // -SaFreezeClock (checks): CClock::bClockHasBeenStored's freeze, the time stays at -SaClock, as
    // FrameCapture holds the original's clock for its frames.
    const bool bFreezeClock = SaRunParam(TEXT("SaFreezeClock"));
    sa::ClockControls Controls = Cheats ? Cheats->ClockControls() : sa::ClockControls{};
    Controls.freeze = Controls.freeze || bFreezeClock || bDebugFreezeClock || SurveyActive();
    DaysPassed += Clock.Update(Timer.State().timeInMilliseconds, Controls);
    UpdateWorldParameters();
    // -SaTimeCycleLog (checks, bug 347): once a game second, the clock, the weather blend and the
    // colours CTimeCycle gave this step.
    if (SaRunParam(TEXT("SaTimeCycleLog")) && Timer.State().timeInMilliseconds / 1000u != LastTimeCycleLogSecond)
    {
        LastTimeCycleLogSecond = Timer.State().timeInMilliseconds / 1000u;
        const auto& C = TimeCycle.Current();
        const auto& W = GameWeather.State();
        const auto& K = Clock.State();
        UE_LOG(LogSaBootstrap, Display,
            TEXT("TimeCycle: game_ms=%u clock=%02u:%02u:%05u weather=%d->%d@%.4f sky_top=%u,%u,%u sky_bottom=%u,%u,%u low_clouds=%u,%u,%u fluffy_bottom=%u,%u,%u ambient=%.3f,%.3f,%.3f fog_start=%.1f far_clip=%.1f"),
            Timer.State().timeInMilliseconds, static_cast<unsigned>(K.hours), static_cast<unsigned>(K.minutes),
            static_cast<unsigned>(K.seconds), W.oldWeatherType, W.newWeatherType, W.interpolationValue,
            static_cast<unsigned>(C.skyTopRed), static_cast<unsigned>(C.skyTopGreen), static_cast<unsigned>(C.skyTopBlue),
            static_cast<unsigned>(C.skyBottomRed), static_cast<unsigned>(C.skyBottomGreen), static_cast<unsigned>(C.skyBottomBlue),
            static_cast<unsigned>(C.lowCloudsRed), static_cast<unsigned>(C.lowCloudsGreen), static_cast<unsigned>(C.lowCloudsBlue),
            static_cast<unsigned>(C.fluffyCloudsBottomRed), static_cast<unsigned>(C.fluffyCloudsBottomGreen),
            static_cast<unsigned>(C.fluffyCloudsBottomBlue), C.ambientRed, C.ambientGreen, C.ambientBlue, C.fogStart, C.farClip);
    }
    // CGame::Process (0x53C18F): CStencilShadows::RenderBuffer and Process after the timecycle.
    StepStencilShadows();
    // CGame::Process: CCoronas::DoSunAndMoon and CCoronas::Update after the timecycle, then the
    // frame's PreRender registrations (SaBootstrapCoronas.cpp).
    {
        SA_SYSTEM_SCOPE(Coronas);
        StepCoronas();
    }
    // ADR 0197: the complete list as the step's Unreal local lights (with -SaLocalShadows); ADR
    // ADR 0199: the lights it draws leave the per-vertex list the relighting below reads.
    StepLocalLights();
    // The frame's entities are drawn after their PreRender: CJ, the vehicles and the other peds
    // lit again with the complete list of point lights (SaBootstrapPointLights.cpp).
    RelightWithPointLights();
    {
        SA_SYSTEM_SCOPE(Weather);
        StepWeatherFx();
    }
    {
        SA_SYSTEM_SCOPE(Sky);
        StepSky();
    }
    // CGame::Process: CClock, CWeather, then CTheScripts::Process (0x46A000) on the step's
    // CTimer, so TIMERA/TIMERB and WAIT advance by the 33/33/34 ms of the 30 Hz step.
    {
        CSV_SCOPED_TIMING_STAT(SaUnreal, StepScripts);
        SA_SYSTEM_SCOPE(Scripts);
        // CTheScripts::Process runs once a frame (sim-rate: once per 30 FPS frame, with that
        // frame's time step; WAIT 0, per-frame steps and TIMERA/B then match 30 FPS).
        if (Rate.Tick())
        {
            ScriptHost.Process();
            // CHud::Draw's CMenuSystem input, once a 30 FPS frame like the scripts that read it.
            StepShops();
            // Script brains: -SaBrainsPlaceAt and the menu log (SaBootstrapBrains.cpp).
            StepBrains();

            // C3dMarkers::Update and Render, CRadar::Draw3dMarkers, CMessages::Process of the
            // big messages: once a 30 FPS frame after the scripts placed their markers.
            StepMissionSystems();
            // CSpecialFX::Update's CBulletTraces::Update (SaBootstrapBulletTraces.cpp).
            StepBulletTraces();
            MarkerStepsSinceFrame = 0;
        }
        else
        {
            ++MarkerStepsSinceFrame;
        }
        if (ScriptWorld)
        {
            ScriptWorld->Step();
        }
    }
    // CWorld::Process after CTheScripts::Process: CPlayerPed::ProcessControl's
    // ProcessGroupBehaviour and the player group's events (SaBootstrapPlayerGroup.cpp).
    StepPlayerGroup();
    // CUserDisplay::Process (CGame::Process 0x53C08B) -> CPlaceName::Process, once a frame
    // (sim-rate: once per 30 FPS frame): the zone the area name shows (bug 232).
    if (Interface && Rate.Tick())
    {
        const sa::Vector3 Place = Vehicle && PlayerInVehicle ? Vehicle->Physics().matrix.position : PedPhysics.matrix.position;
        Interface->ProcessPlaceName(Place, CurrArea);
    }
    // CCamera::ProcessFade and CGameLogic::Update (CGame::Process 0x53C10B, 0x53C11D): the
    // player's death, the fade and the resurrection.
    StepGameLogic();
    // Diagnostics only (bug 245): -SaCollisionProbeAt and the player's standing-on log.
    StepCollisionProbe();
    if (Cheats)
    {
        Cheats->ShowMessage();
    }
    // CPlayerInfo::Process (0x56F8D0), once a frame (sim-rate: once per 30 FPS frame): the
    // shown money rolls toward m_nMoney (bug 89). The first step starts it at the money.
    if (!bDisplayMoneySet)
    {
        DisplayMoney = CurrentMoney();
        bDisplayMoneySet = true;
    }
    else if (Rate.Tick())
    {
        // m_nMoney's own clamp at the end of Process is not applied to the script/cheat money.
        const std::int32_t Money = CurrentMoney();
        if (DisplayMoney != Money && DisplayMoneyFrames == 0)
        {
            UE_LOG(LogSaBootstrap, Display, TEXT("HUD money: rolling from %d to %d."), DisplayMoney, Money);
        }
        DisplayMoney = sa::ui::ClampPlayerMoney(sa::ui::StepDisplayMoney(Money, DisplayMoney));
        DisplayMoneyFrames = DisplayMoney != Money ? DisplayMoneyFrames + 1 : 0;
        if (DisplayMoney == Money && DisplayMoneyLogged != Money)
        {
            DisplayMoneyLogged = Money;
            UE_LOG(LogSaBootstrap, Display, TEXT("HUD money: shows %d."), Money);
        }
    }
    // CPlayerInfo::Process (0x570C10), once a 30 FPS frame: the player's vehicle on its roof
    // for four checks of 32 frames takes health 249 and catches fire (bug 194).
    if (Rate.Tick())
    {
        if (PlayerInVehicle && Vehicle)
        {
            Vehicle->StepPlayerUpsideDown(PlayerUpsideDown, StepFrameCounter());
        }
        else
        {
            sa::ProcessPlayerUpsideDown(PlayerUpsideDown, StepFrameCounter(), nullptr, nullptr);
        }
    }
    // CEntity::UpdateAnim of the script objects (CWorld::Process, after the scripts):
    // PLAY_OBJECT_ANIM's clips (SaBootstrapScriptObjects.cpp).
    StepScriptObjects();
    // CPickups::Update (CGame::Process, after CWorld::Process).
    StepPickups();
    // CGarages::Update (CGame::Process 0x53C0B7, after CPickups::Update).
    StepGarages();
    // CWanted::Update for the player (CPlayerPed::ProcessControl's wanted update).
    StepWanted();
    StepSaveGame(false);
    TraceEndStep();
    // CAudioEngine::Service once per frame of the original: the entities are serviced on the
    // step; the channels play and mix in real time on the audio thread. With sim-rate once per
    // 30 FPS frame: the engine's per-frame rates (revs, loop frame counts) stay the exe's.
    CSV_SCOPED_TIMING_STAT(SaUnreal, StepAudio);
    // CAudioEngine::ReportCollision of this step's contacts, before the frame's audio service.
    StepCollisionAudio();
    if (Rate.Tick())
    {
        TickAudio();
    }
}

void ASaBootstrapGameMode::LogSimRate()
{
    // Every 10 s of game time: what a step costs and what the world holds, for comparing step
    // rates (tools/sim_rate_compare.py, docs/notes/sim-rate.ru.md).
    const uint32 Now = Timer.State().timeInMilliseconds;
    if (Now / 10000 == StepCostLastLogMs / 10000)
    {
        return;
    }
    StepCostLastLogMs = Now;
    const sa::ClockState& C = Clock.State();
    UE_LOG(LogSaBootstrap, Display,
        TEXT("Sim rate: %d Hz at %u ms, clock %02u:%02u:%02u, frames %u (30 FPS count %u); step %.3f ms mean (last 10 s %.3f, max %.3f), %.1f ms of steps per second; traffic %d cars, %d peds."),
        SimHz, Now, static_cast<unsigned>(C.hours), static_cast<unsigned>(C.minutes), static_cast<unsigned>(C.seconds),
        Timer.State().frameCounter, StepFrameCounter(), StepCostTotalMs / FMath::Max(StepCostCount, 1u),
        StepCostWindowMs / FMath::Max(StepCostWindowCount, 1u), StepCostMaxMs,
        StepCostWindowMs / FMath::Max(StepCostWindowCount, 1u) * SimHz,
        Streamed ? Streamed->TrafficCars.Num() : 0, Streamed ? static_cast<int32>(Streamed->PedPopulation.TotalPeds()) : 0);
    LogVehicleCounts();
    StepCostWindowMs = 0.0;
    StepCostWindowCount = 0;
}

void ASaBootstrapGameMode::LogVehicleCounts()
{
    // Bug 270: the cars around the player and the vehicle audio entities, with those whose
    // vehicle is gone (a sound without a car).
    const sa::Vector3 Player = PlayerInVehicle && Vehicle ? Vehicle->Physics().matrix.position : PedPhysics.matrix.position;
    TSet<const void*> Live;
    int32 Near = 0, Script = 0;
    const auto Count = [&](const ASaVehicle* Car)
    {
        const sa::Vector3 P = Car->Physics().matrix.position;
        Near += std::hypot(P.x - Player.x, P.y - Player.y) < 50.f ? 1 : 0;
    };
    if (Vehicle)
    {
        Live.Add(Vehicle.Get());
        Count(Vehicle.Get());
    }
    if (Streamed)
    {
        for (const FTrafficCar& Entry : Streamed->TrafficCars)
        {
            Live.Add(Entry.AudioKey);
            if (const ASaVehicle* Car = Entry.Actor.Get())
            {
                Count(Car);
            }
        }
    }
    for (const ASaVehicle* Car : ScriptCars)
    {
        if (Car && Car != Vehicle.Get() && !Live.Contains(Car))
        {
            Live.Add(Car);
            ++Script;
            Count(Car);
        }
    }
    int32 Entities = 0, TrafficEntities = 0, Orphans = 0;
    if (Audio)
    {
        Audio->VehicleEntityCounts(Entities, TrafficEntities);
        Orphans = Audio->OrphanVehicleEntities([&Live](const void* Key) { return Live.Contains(Key); });
    }
    UE_LOG(LogSaBootstrap, Display,
        TEXT("Vehicles: traffic %d, script and parked %d, random parked %d (removed %d), within 50 m of the player at %.1f, %.1f: %d; vehicle audio entities %d (traffic %d), without a vehicle %d."),
        Streamed ? Streamed->TrafficCars.Num() : 0, Script, RandomParkedCars.Num(), RandomParkedCarsRemoved, Player.x, Player.y,
        Near, Entities, TrafficEntities, Orphans);
}

void ASaBootstrapGameMode::UpdateStepRate()
{
    // docs/notes/sim-rate.ru.md. Off: the default StepRate, and the sites run the exe's code. A
    // step that replays a recorded frame of the original one to one (-SaTraceInput without
    // -SaTraceResample, -SaVehicleReplay) is a frame of the executable: off as well.
    const bool RecordedFrame = (TraceRow && !bTraceResample) ||
        (VehicleSession && VehicleSession->ReplayNext != INDEX_NONE);
    if (!bSimRateScaled || RecordedFrame)
    {
        Rate = sa::StepRate{};
        Rate.frameCounter = Timer.State().frameCounter;
        return;
    }
    // Step N of SimHz a second holds the start of a 30 FPS frame when a multiple of 1/30 s falls
    // in [N/SimHz, (N+1)/SimHz): (N * 30) mod SimHz < 30. Every step at or below 30 Hz.
    const uint64 N = SimSteps;
    Rate.scaled = true;
    Rate.frames = 30.f / static_cast<float>(SimHz);
    Rate.frameTick = SimHz <= 30 || (N * 30) % static_cast<uint64>(SimHz) < 30;
    if (Rate.frameTick)
    {
        ++Rate.frameCounter;
    }
    // _ftol(ms_fTimeStep * 0.02 * 1000) of the 30 FPS frame this step belongs to (its time step
    // is this one over `frames`, the time scale included), shared out with the fraction carried.
    const float FrameTimeStep = Timer.State().timeStep / Rate.frames;
    const double FrameMs = static_cast<double>(static_cast<int32>(FrameTimeStep * 0.02f * 1000.0f));
    RateFrameMsCarry += FrameMs * Rate.frames;
    const double Whole = FMath::FloorToDouble(RateFrameMsCarry + 1e-9);
    Rate.frameMs = static_cast<uint32>(FMath::Max(Whole, 0.0));
    RateFrameMsCarry -= Whole;
}

void ASaBootstrapGameMode::DrawFrame(float Alpha, float DeltaSeconds)
{
    InterfaceAlpha = Alpha;
    // Between the last two steps: the ped, the car, the moving objects and the camera, then
    // CRenderer::ConstructRenderList for the drawn camera. The follow camera runs first: it
    // takes the target where this frame draws it, and the aim camera turns the drawn ped.
    CSV_SCOPED_TIMING_STAT(SaUnreal, DrawFrame);
    {
        CSV_SCOPED_TIMING_STAT(SaUnreal, TickCamera);
        TickCamera(Alpha);
    }
    double T0 = FPlatformTime::Seconds();
    {
        CSV_SCOPED_TIMING_STAT(SaUnreal, DrawPed);
        SA_SYSTEM_SCOPE(Peds);
        DrawPed(Alpha);
    }
    double T1 = FPlatformTime::Seconds();
    CostMs[0] += (T1 - T0) * 1000.0;
    if (Vehicle)
    {
        CSV_SCOPED_TIMING_STAT(SaUnreal, DrawPlayerVehicle);
        Vehicle->DrawVisual(Alpha);
        LogDrawnSeat(Alpha);
        LogDrawnLeaveCar(Alpha);
    }
    T0 = FPlatformTime::Seconds();
    CostMs[1] += (T0 - T1) * 1000.0;
    {
        CSV_SCOPED_TIMING_STAT(SaUnreal, DrawTrafficAndPeds);
        SA_SYSTEM_SCOPE(Traffic);
        DrawTraffic(Alpha);
        DrawParkedScriptBikes(Alpha);
        DrawTrains(Alpha);
        if (ScriptWorld)
        {
            ScriptWorld->Draw(Alpha);
        }
        DrawMissionMarkers();
        CSV_SCOPED_TIMING_STAT(SaUnreal, DrawAmbientPeds);
        SA_SYSTEM_SCOPE(Peds);
        DrawAmbientPeds(Alpha);
    }
    CostMs[2] += (FPlatformTime::Seconds() - T0) * 1000.0;
    ++CostFrames;
    {
        CSV_SCOPED_TIMING_STAT(SaUnreal, DrawObjectsPickups);
        DrawMovingObjects(Alpha);
        {
            CSV_SCOPED_TIMING_STAT(SaUnreal, DrawPickups);
            DrawPickups(Alpha);
        }
        DrawScriptObjects(Alpha);
        DrawTags();
        CSV_SCOPED_TIMING_STAT(SaUnreal, DrawCutscene);
        DrawCutscene(Alpha);
    }
    FVector ScriptLocation;
    FRotator ScriptRotation;
    float ScriptFov = 70.f;
    if (CutsceneCameraActive())
    {
        // DrawCutscene placed the camera.
    }
    else if (ScriptWorld && ScriptWorld->CameraView(ScriptLocation, ScriptRotation, ScriptFov))
    {
        // TheCamera's script modes (SET_FIXED_CAMERA_POSITION, CAMERA_SET_VECTOR_*).
        ApplyCameraView(ScriptLocation, ScriptRotation, ScriptFov);
    }
    else if (EntryExitCameraView(ScriptLocation, ScriptRotation, ScriptFov))
    {
        // The fixed camera of an entry/exit walk (CEntryExit::TransitionStarted).
        ApplyCameraView(ScriptLocation, ScriptRotation, ScriptFov);
    }
    else if (FollowCameraActive())
    {
        DrawCamera(Alpha);
    }
    else if (!(Interface && Interface->MenuActive()))
    {
        FreeCamera(DeltaSeconds);
    }
    AimTrafficFadeCapture();
    SpectateBlipCamera();
    ApplyCameraShake();
    CaptureGameShots();
    LogRamFrame(Alpha);
    {
        CSV_SCOPED_TIMING_STAT(SaUnreal, DrawExplosionsEffects);
        DrawExplosions(Alpha);
        DrawThrownProjectiles(Alpha);
        DrawFlyingParts(Alpha);
        // Game::RenderEffects: CPlayerPed::DrawTriangleForMouseRecruitPed; CPostEffects::SpeedFX.
        DrawPedMouseTarget();
        DrawSpeedFx();
        // CSpecialFX::Render's CBulletTraces::Render (SaBootstrapBulletTraces.cpp).
        DrawBulletTraces(Alpha);
    }
    {
        CSV_SCOPED_TIMING_STAT(SaUnreal, DrawPedShadows);
        SA_SYSTEM_SCOPE(PedShadows);
        DrawPedShadows();
    }
    {
        CSV_SCOPED_TIMING_STAT(SaUnreal, DrawStencilShadows);
        SA_SYSTEM_SCOPE(Shadows);
        DrawStencilShadows();
        DrawSunLight();
        DrawReflections();
        DrawLocalLights(Alpha);
        DrawGlobalIllumination();
    }
    FollowSky();
    {
        CSV_SCOPED_TIMING_STAT(SaUnreal, DrawCoronas);
        SA_SYSTEM_SCOPE(Coronas);
        DrawCoronas(Alpha);
    }
    {
        CSV_SCOPED_TIMING_STAT(SaUnreal, DrawWeatherFx);
        SA_SYSTEM_SCOPE(Weather);
        DrawWeatherFx(Alpha);
    }
    {
        CSV_SCOPED_TIMING_STAT(SaUnreal, DrawSky);
        SA_SYSTEM_SCOPE(Sky);
        DrawSky(Alpha);
    }
    if (WorldParameters && TimeCycleLoaded)
    {
        CSV_SCOPED_TIMING_STAT(SaUnreal, UpdateRenderer);
        UpdateRenderer(TimeCycle.Current().farClip, TimeCycle.Current().lodDistMult);
    }
    // CRenderer::RenderScene: CWaterLevel::RenderWater after the opaque world.
    {
        CSV_SCOPED_TIMING_STAT(SaUnreal, DrawWater);
        SA_SYSTEM_SCOPE(Water);
        DrawWater(Alpha, DeltaSeconds);
    }
}

void ASaBootstrapGameMode::FollowSky()
{
    // CClouds::RenderBackground and the sky gradient are drawn around the camera. The levels
    // carry the sky as a sphere 2 km in radius; at the GTA origin (0, 0, 0) of the streamed world
    // a camera 3 km out in Los Santos was outside it and saw black where the sky should be.
    if (!SkyActor.IsValid())
    {
        if (bSkySearched)
        {
            return;
        }
        bSkySearched = true;
        for (TActorIterator<AStaticMeshActor> It(GetWorld()); It; ++It)
        {
            const UStaticMeshComponent* Mesh = It->GetStaticMeshComponent();
            if (Mesh && Mesh->GetStaticMesh() && Mesh->GetStaticMesh()->GetPathName() == TEXT("/Engine/BasicShapes/Sphere.Sphere") &&
                It->GetActorScale3D().X >= 1000.0)
            {
                SkyActor = *It;
                It->GetRootComponent()->SetMobility(EComponentMobility::Movable);
                break;
            }
        }
        if (!SkyActor.IsValid())
        {
            return;
        }
    }
    if (DrawnCameraSet)
    {
        SkyActor->SetActorLocation(FVector((DrawnCameraPosition.x - GtaOrigin.x) * 100.0,
            -(DrawnCameraPosition.y - GtaOrigin.y) * 100.0, (DrawnCameraPosition.z - GtaOrigin.z) * 100.0));
    }
}

void ASaBootstrapGameMode::Tick(float DeltaSeconds)
{
    CSV_SCOPED_TIMING_STAT(SaUnreal, GameModeTick);
    Super::Tick(DeltaSeconds);
    SA_CSV_PHASES(TickPhase);
    SA_CSV_PHASE(TickPhase, "TickRecordInput");
    Recorder.Record(DeltaSeconds, ElapsedMilliseconds / 1000.0);
    if (SaLoadingWarmup::LogWanted())
    {
        // -SaWarmupLog: the first minutes of play, one line a second (SaLoadingWarmup.h).
        FString Ours = Streamer
            ? FString::Printf(TEXT("streamer: %d models, %d components, %d waiting to be created"), Streamer->LoadedModels(),
                Streamer->ComponentCount(), Streamer->DeferredCreateCount())
            : FString(TEXT("no streamer"));
        if (const FStreamedState* State = Streamed.Get())
        {
            Ours += FString::Printf(TEXT(", ambient peds %d, ped models %d (reading %d), traffic cars %d"), State->AmbientPeds.Num(),
                State->PedMeshes.Num(), State->PedMeshReads.Num(), State->TrafficCars.Num());
        }
        SaLoadingWarmup::Frame(DeltaSeconds, Streamer.Get(), Ours);
    }
    SaProfileSystems::Frame(DeltaSeconds);
    if (GraphicsOptions)
    {
        GraphicsOptions->Frame(GetWorld()->GetFirstPlayerController(), DeltaSeconds);
    }
    if (DebugMenu)
    {
        DebugMenu->Frame(GetWorld()->GetFirstPlayerController(), DeltaSeconds);
    }
    PollInput();
    if (Cheats && !DebugMenuTakesInput())
    {
        Cheats->PollKeys(GetWorld()->GetFirstPlayerController());
    }
    if (Interface && !(GraphicsOptions && GraphicsOptions->TakesInput()) && !DebugMenuTakesInput())
    {
        Interface->PollInput(GetWorld()->GetFirstPlayerController());
    }
    // The interface's ticks in real time; a frame longer than the tick limit drops
    // the rest, as CTimer clips a long frame.
    const double Step = StepSeconds();
    const double InterfaceStep = 1.0 / InterfaceHz();
    const int32 MaxTicks = InterfaceHz() == SimHz ? MaxStepsPerFrame : 5;
    InterfaceStepThisFrame = 0.f;
    InterfaceAccumulator += DeltaSeconds;
    SA_CSV_PHASE(TickPhase, "TickInterface");
    for (int32 Ticks = 0; InterfaceAccumulator >= InterfaceStep && Ticks < MaxTicks; ++Ticks)
    {
        InterfaceAccumulator -= InterfaceStep;
        InterfaceTick();
    }
    InterfaceAccumulator = FMath::Fmod(InterfaceAccumulator, InterfaceStep);
    // A frame clipped like CTimer's long frame advances the pause-mode clock by at most the
    // ticks it ran.
    InterfaceFrame(FMath::Min(DeltaSeconds, static_cast<float>(InterfaceStep * MaxTicks)));
    if (bNewGameRequested)
    {
        // A new game or a load chosen in the pause menu starts the level again.
        UGameplayStatics::OpenLevel(this, FName(*UGameplayStatics::GetCurrentLevelName(this)));
        return;
    }
    // The game's steps; none while the pause menu is open or the loading screen shows.
    SA_CSV_PHASE_END(TickPhase);
    const bool LoadingScreenBusy = TickLoadingScreen(DeltaSeconds);
    if (!LoadingScreenBusy && bInitialiseGamePending)
    {
        FinishInitialiseGame();
    }
    // The graphics screen pauses the game too, as the pause menu does.
    const bool MenuActive = (Interface && Interface->MenuActive()) || (GraphicsOptions && GraphicsOptions->IsOpen()) || LoadingScreenBusy;
    // CGame::Initialise runs CStreaming::LoadScene at the start position before the game loop
    // takes its first step. Here the first drawn frame loads the scene (UpdateStreamedWorld)
    // and puts the ped on its ground; the steps wait for it. Without the wait a long first frame
    // (a slow start, several games at once) stepped the ped, its gun task and the aim camera
    // before the ground was there: the ped stood at the sea level's height and the aim camera
    // started 3 km away, so the scenario shots went west (shoot-ped, shoot-tyre).
    const APlayerController* FirstPlayer = GetWorld()->GetFirstPlayerController();
    const bool SceneLoadPending = Streamer && !bStreamSceneLoaded && WorldParameters && TimeCycleLoaded &&
        FirstPlayer && FirstPlayer->PlayerCameraManager;
    if (SceneLoadPending && !MenuActive && DeltaSeconds >= Step)
    {
        UE_LOG(LogSaBootstrap, Display, TEXT("Steps: a first frame of %.0f ms waits for the scene load at the start."),
            DeltaSeconds * 1000.f);
    }
    // CTimer::Update for this drawn frame (0x561B10): its length, paused with the menu, scaled
    // like the game's clock; the camera takes its time step.
    FrameTimer.SetUserPause(MenuActive);
    FrameTimer.SetTimeScale(Timer.State().timeScale);
    FrameTimer.UpdateFixed(static_cast<std::uint32_t>(DeltaSeconds * 1000.f), 0.05f * (DeltaSeconds * 1000.f));
    if (!MenuActive && !SceneLoadPending)
    {
        CSV_SCOPED_TIMING_STAT(SaUnreal, SimulationSteps);
        SimAccumulator += DeltaSeconds;
        int32 Steps = 0;
        for (; SimAccumulator >= Step && Steps < MaxStepsPerFrame; ++Steps)
        {
            SimAccumulator -= Step;
            const double StepStart = FPlatformTime::Seconds();
            SimulationStep();
            const double StepMs = (FPlatformTime::Seconds() - StepStart) * 1000.0;
            StepCostTotalMs += StepMs;
            StepCostWindowMs += StepMs;
            StepCostMaxMs = FMath::Max(StepCostMaxMs, StepMs);
            ++StepCostCount;
            ++StepCostWindowCount;
            LogSimRate();
        }
        CSV_CUSTOM_STAT(SaUnreal, StepsThisFrame, Steps, ECsvCustomStatOp::Set);
        SaProfileSystems::NoteSteps(Steps);
        SimAccumulator = FMath::Fmod(SimAccumulator, Step);
    }
    StepSurvey(DeltaSeconds);
    SA_CSV_PHASE_END(TickPhase);
    DrawFrame(static_cast<float>(FMath::Clamp(SimAccumulator / Step, 0.0, 1.0)), DeltaSeconds);
    SA_CSV_PHASE(TickPhase, "TickAfterDraw");
    if (!MenuActive)
    {
        PhotoFrame(DeltaSeconds); // CPostEffects::Render and CSpecialFX::Render2DFXs (SaBootstrapPhoto.cpp)
    }
    LatencyProbeFrame(DeltaSeconds);
    if (Audio)
    {
        Audio->Pump(DeltaSeconds);
    }
    if (bFpsOverlay && GEngine)
    {
        FpsWindowSeconds += DeltaSeconds;
        ++FpsWindowFrames;
        FpsWindowWorstMs = FMath::Max(FpsWindowWorstMs, static_cast<double>(DeltaSeconds) * 1000.0);
        if (FpsWindowSeconds >= 0.5)
        {
            const double AverageMs = FpsWindowSeconds * 1000.0 / FpsWindowFrames;
            FpsText = FString::Printf(TEXT("%.0f FPS   %.2f ms   worst %.2f ms   sim %d Hz"), 1000.0 / AverageMs,
                AverageMs, FpsWindowWorstMs, SimHz);
            FpsWindowSeconds = 0;
            FpsWindowFrames = 0;
            FpsWindowWorstMs = 0;
        }
    }
    const std::uint32_t Now = Timer.State().timeInMilliseconds;
    // The smoke timer measures host time, not the clipped game time.
    const double ElapsedBefore = ElapsedMilliseconds;
    ElapsedMilliseconds += static_cast<double>(DeltaSeconds) * 1000.0;
    // Diagnostics: on-screen deletions count from 20 s on (after the start's teleports).
    if (Streamer && ElapsedBefore < 20000.0 && ElapsedMilliseconds >= 20000.0)
    {
        Streamer->ResetDeletedOnScreen();
    }
    TickStatMessageOption();
    // -SaCaptureEvery=<seconds> (diagnostic, with -SaBootstrapCapture): a frame every that many
    // seconds of the run, <name>_t<ms>.png, for transitions longer than a burst (bug 255).
    {
        static TSaPerRunOnce<double> CaptureEveryOnce;
        const double CaptureEvery = CaptureEveryOnce.Get([]
        {
            double Value = 0.0;
            FParse::Value(SaCommandLine(), TEXT("SaCaptureEvery="), Value);
            return Value;
        });
        if (CaptureScreenshot && CaptureEvery > 0.0 && ElapsedMilliseconds >= NextTimedCaptureMs &&
            !FScreenshotRequest::IsScreenshotRequested())
        {
            FString CaptureName = GetWorld()->GetMapName();
            FParse::Value(SaCommandLine(), TEXT("SaCaptureName="), CaptureName);
            FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots") /
                FString::Printf(TEXT("%s_t%06.0f.png"), *CaptureName, ElapsedMilliseconds),
                FParse::Param(SaCommandLine(), TEXT("SaCaptureHud")), false);
            NextTimedCaptureMs = ElapsedMilliseconds + CaptureEvery * 1000.0;
        }
    }
    if (SmokeSeconds > 0 && ElapsedMilliseconds >= static_cast<double>(SmokeSeconds) * 1000.0)
    {
        // A CSV capture (-csvCaptureFrames=, tools/run_frame_profile.ps1) is written out before
        // the exit; the file is finished on the profiler's own thread a few frames later.
#if CSV_PROFILER
        if (FCsvProfiler::Get()->IsCapturing() && !FCsvProfiler::Get()->IsEndCapturePending())
        {
            FCsvProfiler::Get()->EndCapture();
        }
        if (FCsvProfiler::Get()->IsCapturing() || FCsvProfiler::Get()->IsWritingFile() || FCsvProfiler::Get()->IsEndCapturePending())
        {
            return;
        }
#endif
        if (CaptureScreenshot && !ScreenshotPending)
        {
            FString CaptureName = GetWorld()->GetMapName();
            FParse::Value(SaCommandLine(), TEXT("SaCaptureName="), CaptureName);
            // -SaCaptureHud: the picture with the HUD (the radar and its blips).
            FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots") /
                (CaptureName + TEXT(".png")), FParse::Param(SaCommandLine(), TEXT("SaCaptureHud")), false);
            ScreenshotPending = true;
            return;
        }
        if (ScreenshotPending && FScreenshotRequest::IsScreenshotRequested())
        {
            return;
        }
        // -SaCaptureBurst=N: N more consecutive frames (<name>_burst_NN.png), to compare frames
        // offscreen (flicker, popping).
        int32 Burst = 0;
        if (CaptureScreenshot && FParse::Value(SaCommandLine(), TEXT("SaCaptureBurst="), Burst) && CaptureBurstShot < Burst)
        {
            FString CaptureName = GetWorld()->GetMapName();
            FParse::Value(SaCommandLine(), TEXT("SaCaptureName="), CaptureName);
            // -SaCaptureAmbientPed: the camera looks at the nearest ambient ped from 3 m to its side.
            if (Streamed && PedActor && FParse::Param(SaCommandLine(), TEXT("SaCaptureAmbientPed")))
            {
                const UPoseableMeshComponent* Nearest = nullptr;
                double Best = TNumericLimits<double>::Max();
                for (const auto& Pair : Streamed->AmbientPeds)
                {
                    if (const UPoseableMeshComponent* Mesh = Pair.Value->Mesh.Get())
                    {
                        const double D = FVector::DistSquared(Mesh->GetComponentLocation(), PedActor->GetActorLocation());
                        if (D < Best)
                        {
                            Best = D;
                            Nearest = Mesh;
                        }
                    }
                }
                if (Nearest)
                {
                    const FVector Target = Nearest->GetComponentLocation();
                    const FVector Side = Nearest->GetComponentRotation().RotateVector(FVector::XAxisVector);
                    const FVector Eye = Target + Side * 300.0 + FVector(0.0, 0.0, 40.0);
                    ApplyCameraView(Eye, (Target - Eye).Rotation(), 70.f);
                }
            }
            // -SaCaptureEye=x,y,z -SaCaptureLookAt=x,y,z (GTA metres): the burst frames from a fixed
            // place, whatever camera the game runs (the follow camera of a car included).
            // -SaCaptureEyeStep=dx,dy,dz moves the eye and the point looked at by that much more for
            // each burst frame: a slow pan at a known speed, for the shimmer of minified textures
            // (tools/frame_flicker.py, docs/notes/texture-mips.ru.md).
            {
                FString EyeText, LookText;
                const auto Parse = [](const FString& Text, FVector3f& Out)
                {
                    TArray<FString> Parts;
                    Text.ParseIntoArray(Parts, TEXT(","));
                    if (Parts.Num() != 3)
                    {
                        return false;
                    }
                    Out = FVector3f(FCString::Atof(*Parts[0]), FCString::Atof(*Parts[1]), FCString::Atof(*Parts[2]));
                    return true;
                };
                FVector3f Eye, Look;
                if (FParse::Value(SaCommandLine(), TEXT("SaCaptureEye="), EyeText, false) &&
                    FParse::Value(SaCommandLine(), TEXT("SaCaptureLookAt="), LookText, false) && Parse(EyeText, Eye) &&
                    Parse(LookText, Look))
                {
                    const auto ToUnreal = [this](const FVector3f& G)
                    {
                        return FVector((G.X - GtaOrigin.x) * 100.0, -(G.Y - GtaOrigin.y) * 100.0, (G.Z - GtaOrigin.z) * 100.0);
                    };
                    FString StepText;
                    FVector3f EyeStep(0.f);
                    if (FParse::Value(SaCommandLine(), TEXT("SaCaptureEyeStep="), StepText, false) && Parse(StepText, EyeStep))
                    {
                        Eye += EyeStep * static_cast<float>(CaptureBurstShot);
                        Look += EyeStep * static_cast<float>(CaptureBurstShot);
                    }
                    const FVector EyeAt = ToUnreal(Eye);
                    ApplyCameraView(EyeAt, (ToUnreal(Look) - EyeAt).Rotation(), 70.f);
                }
            }
            // -SaCaptureTrafficCar: the camera looks at the nearest traffic car from 5 m, front left.
            if (Streamed && PedActor && FParse::Param(SaCommandLine(), TEXT("SaCaptureTrafficCar")))
            {
                const AActor* Nearest = nullptr;
                double Best = TNumericLimits<double>::Max();
                for (const FTrafficCar& Entry : Streamed->TrafficCars)
                {
                    if (const ASaVehicle* Car = Entry.Actor.Get())
                    {
                        const double D = FVector::DistSquared(Car->GetActorLocation(), PedActor->GetActorLocation());
                        if (D < Best)
                        {
                            Best = D;
                            Nearest = Car;
                        }
                    }
                }
                if (Nearest)
                {
                    const sa::Matrix& M = static_cast<const ASaVehicle*>(Nearest)->Physics().matrix;
                    const auto ToUnreal = [this](const sa::Vector3& G)
                    {
                        return FVector((G.x - GtaOrigin.x) * 100.0, -(G.y - GtaOrigin.y) * 100.0, (G.z - GtaOrigin.z) * 100.0);
                    };
                    const sa::Vector3 P = M.position;
                    const FVector Target = ToUnreal(P);
                    const FVector Eye = ToUnreal({P.x + M.forward.x * 4.f - M.right.x * 3.f, P.y + M.forward.y * 4.f - M.right.y * 3.f,
                        P.z + 1.2f});
                    ApplyCameraView(Eye, (Target - Eye).Rotation(), 70.f);
                }
            }
            FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots") /
                FString::Printf(TEXT("%s_burst_%02d.png"), *CaptureName, CaptureBurstShot), false, false);
            // Diagnostics: the renderer's frustum against the projection the engine draws with. A
            // point on the frustum's right plane (10 m ahead) must land on the picture's right
            // edge (NDC x = 1), one on the camera's axis at its centre; the roll is the drawn
            // view's own.
            if (const APlayerController* ViewPlayer = GetWorld()->GetFirstPlayerController())
            {
                FSceneViewProjectionData Projection;
                ULocalPlayer* Local = ViewPlayer->GetLocalPlayer();
                if (Local && Local->ViewportClient && Local->ViewportClient->Viewport &&
                    Local->GetProjectionData(Local->ViewportClient->Viewport, Projection))
                {
                    const sa::Vector3 F = DrawnCameraForward, U = DrawnCameraUp;
                    const sa::Vector3 R{F.y * U.z - F.z * U.y, F.z * U.x - F.x * U.z, F.x * U.y - F.y * U.x};
                    const float Fov = ViewPlayer->PlayerCameraManager ? ViewPlayer->PlayerCameraManager->GetFOVAngle() : 70.f;
                    const float Side = 10.f * FMath::Tan(FMath::DegreesToRadians(Fov * 0.5f));
                    const auto ToUnreal = [this](const sa::Vector3& G)
                    {
                        return FVector((G.x - GtaOrigin.x) * 100.0, -(G.y - GtaOrigin.y) * 100.0, (G.z - GtaOrigin.z) * 100.0);
                    };
                    const sa::Vector3 C = DrawnCameraPosition;
                    const sa::Vector3 Edge{C.x + F.x * 10.f + R.x * Side, C.y + F.y * 10.f + R.y * Side, C.z + F.z * 10.f + R.z * Side};
                    const sa::Vector3 Axis{C.x + F.x * 10.f, C.y + F.y * 10.f, C.z + F.z * 10.f};
                    const FMatrix ViewProjection = Projection.ComputeViewProjectionMatrix();
                    const FVector4 E = ViewProjection.TransformFVector4(FVector4(ToUnreal(Edge), 1.0));
                    const FVector4 A = ViewProjection.TransformFVector4(FVector4(ToUnreal(Axis), 1.0));
                    // World up in view space: its x over y is the tangent of the view's roll.
                    const FVector4 UpView = Projection.ViewRotationMatrix.TransformVector(FVector::UpVector);
                    UE_LOG(LogSaBootstrap, Display,
                        TEXT("View check: frustum edge at NDC x %.4f y %.4f, axis at %.4f %.4f, view origin off by %.2f cm, view roll %.3f deg, fov %.2f, viewport %dx%d."),
                        E.X / E.W, E.Y / E.W, A.X / A.W, A.Y / A.W, FVector::Dist(Projection.ViewOrigin, ToUnreal(C)),
                        FMath::RadiansToDegrees(FMath::Atan2(UpView.X, UpView.Y)), Fov,
                        Projection.GetViewRect().Width(), Projection.GetViewRect().Height());
                }
            }
            const sa::Vector3 PedAt = PedPhysics.matrix.position;
            bool GroundFound = false;
            const float PedGround = Collision.FindGroundZFor3DCoord({PedAt.x, PedAt.y, PedAt.z + 3.f}, &GroundFound);
            UE_LOG(LogSaBootstrap, Display,
                TEXT("Burst %d: drawn=%d lods=%d fading=%d dt=%.2f ms, camera roll %.3f deg, ped %.2f %.2f %.2f ground %.2f%s, %d alphas changed:%s; %d drawn with their LOD:%s"),
                CaptureBurstShot, DrawnEntities, DrawnLods, FadingEntities, DeltaSeconds * 1000.f,
                FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(DrawnCameraForward.x * DrawnCameraUp.y - DrawnCameraForward.y * DrawnCameraUp.x, -1.f, 1.f))),
                PedAt.x, PedAt.y, PedAt.z,
                PedGround, GroundFound ? TEXT("") : TEXT(" (none)"), Streamer ? Streamer->ChangedFadeCount() : 0,
                Streamer ? *Streamer->ChangedFadeExamples() : TEXT(""), Streamer ? Streamer->LodOverlapCount() : 0,
                Streamer ? *Streamer->LodOverlapExamples() : TEXT(""));
            // Bug 230 (docs/notes/dawn-colours.ru.md): the light of the frame, for the original's
            // FrameCapture.log line of the same camera (timecycle, sun, ped lighting).
            {
                const auto& C = TimeCycle.Current();
                const auto& W = GameWeather.State();
                const sa::Vector3 Sun = TimeCycle.VectorToSun();
                UE_LOG(LogSaBootstrap, Display,
                    TEXT("Burst %d light: %02u:%02u weather %d->%d@%.3f, DNBalance %.4f, ambientObj %.4f %.4f %.4f, skyBottom %d %d %d, ")
                    TEXT("sunCore %d %d %d, sunCorona %d %d %d, sunSize %.4f, toSun %.4f %.4f %.4f, LightsMult %.3f, colour filter light %.4f"),
                    CaptureBurstShot, static_cast<unsigned>(Clock.State().hours), static_cast<unsigned>(Clock.State().minutes),
                    W.oldWeatherType, W.newWeatherType, W.interpolationValue, DNBalance, C.ambientRedObj, C.ambientGreenObj,
                    C.ambientBlueObj, int32(C.skyBottomRed), int32(C.skyBottomGreen), int32(C.skyBottomBlue), int32(C.sunCoreRed),
                    int32(C.sunCoreGreen), int32(C.sunCoreBlue), int32(C.sunCoronaRed), int32(C.sunCoronaGreen),
                    int32(C.sunCoronaBlue), C.sunSize, Sun.x, Sun.y, Sun.z, CoronasLightsMult(), ColourFilterLight.smoothed);
                if (PedActor)
                {
                    const sa::FrameLights Frame = sa::SetLightsWithTimeOfDayColour(TimeCycle, CoronasLightsMult(), W.lightningFlash);
                    const float Multiplier = sa::EntityLightingMultiplier(TimeCycle, PedPhysics.contactSurfaceBrightness, 1.0f);
                    const sa::EntityLights Ped = sa::SetLightColoursForPedsCarsAndObjects(TimeCycle, Frame, Multiplier);
                    UE_LOG(LogSaBootstrap, Display,
                        TEXT("Burst %d ped lights: contact_brightness=%.3f multiplier=%.3f ambient=%.3f,%.3f,%.3f directional=%.3f,%.3f,%.3f at=%.2f,%.2f,%.2f"),
                        CaptureBurstShot, PedPhysics.contactSurfaceBrightness, Multiplier, Ped.ambientRed, Ped.ambientGreen,
                        Ped.ambientBlue, Ped.directionalRed, Ped.directionalGreen, Ped.directionalBlue, Ped.directionalAt.x,
                        Ped.directionalAt.y, Ped.directionalAt.z);
                }
            }
            ++CaptureBurstShot;
            return;
        }
        const auto& Colours = TimeCycle.Current();
        const auto& Weather = GameWeather.State();
        if (PedActor)
        {
            const sa::FrameLights Frame = sa::SetLightsWithTimeOfDayColour(TimeCycle, CoronasLightsMult(), Weather.lightningFlash);
            const float Multiplier = sa::EntityLightingMultiplier(TimeCycle, PedPhysics.contactSurfaceBrightness, 1.0f);
            const sa::EntityLights Ped = sa::SetLightColoursForPedsCarsAndObjects(TimeCycle, Frame, Multiplier);
            UE_LOG(LogSaBootstrap, Display, TEXT("Ped lights: dn_balance=%.3f contact_brightness=%.3f vehicle_brightness=%.3f multiplier=%.3f ambient=%.3f,%.3f,%.3f directional=%.3f at=%.2f,%.2f,%.2f"),
                DNBalance, PedPhysics.contactSurfaceBrightness, Vehicle ? Vehicle->Physics().contactSurfaceBrightness : -1.f,
                Multiplier, Ped.ambientRed, Ped.ambientGreen, Ped.ambientBlue, Ped.directionalRed,
                Ped.directionalAt.x, Ped.directionalAt.y, Ped.directionalAt.z);
        }
        UE_LOG(LogSaBootstrap, Display,
            TEXT("Bootstrap smoke completed: game_ms=%u clock=%u:%u:%u days_passed=%u sky_top=%u,%u,%u postfx1=%.0f,%.0f,%.0f,%.0f weather=%d->%d@%.3f region=%d rain=%.3f fog=%.3f fog_start=%.1f far_clip=%.1f underwater=%.3f ground=%.3f drawn=%d lods=%d fading=%d frames=%u dirty_batch_updates=%d"),
            Now, static_cast<unsigned>(Clock.State().hours), static_cast<unsigned>(Clock.State().minutes),
            static_cast<unsigned>(Clock.State().seconds), DaysPassed, static_cast<unsigned>(Colours.skyTopRed),
            static_cast<unsigned>(Colours.skyTopGreen), static_cast<unsigned>(Colours.skyTopBlue),
            Colours.postFx1Red, Colours.postFx1Green, Colours.postFx1Blue, Colours.postFx1Alpha,
            Weather.oldWeatherType, Weather.newWeatherType, Weather.interpolationValue,
            static_cast<int>(Weather.weatherRegion), Weather.rain, Weather.foggyness, Colours.fogStart,
            Colours.farClip, CameraUnderWaterness, Collision.FindGroundZFor3DCoord(GtaCamera(nullptr)), DrawnEntities, DrawnLods, FadingEntities, Timer.State().frameCounter, DirtyBatchUpdates);
        if (Streamer)
        {
            const auto& Core = Streamer->Streaming();
            UE_LOG(LogSaBootstrap, Display,
                TEXT("Streaming: memory %u/%u KB, requested %d, models %d, instances %d, components %d (%d hidden), rw objects %d, stream IPLs loaded %d, longest sync %.1f ms, longest streaming frame %.1f ms."),
                Core.MemoryUsed() / 1024u, Core.MemoryAvailable() / 1024u, Core.NumModelsRequested(),
                Streamer->LoadedModels(), Streamer->InstanceCount(), Streamer->ComponentCount(),
                Streamer->HiddenComponentCount(), Core.NumRwObjects(),
                static_cast<int32>(std::count_if(Core.IplSlots().begin(), Core.IplSlots().end(),
                    [](const sa::IplSlot& Slot) { return Slot.loaded; })),
                Streamer->LongestSyncMs(), StreamFrameMsMax);
            // Bug 151: models popping in where the camera already looked (FSaWorldStreamer::CountPopIn).
            const double PopFrames = static_cast<double>(FMath::Max<int64>(Streamer->PopInFrames(), 1));
            const double PopSeconds = Now / 1000.0;
            UE_LOG(LogSaBootstrap, Display,
                TEXT("Pop-in: %s streaming, %lld within 50 m and %lld within 100 m over %.1f s (%.2f/s, %.2f/s), near LODs per frame %.2f, %lld frames."),
                Streamer->IsGenerous() ? TEXT("generous") : TEXT("exe"), static_cast<long long>(Streamer->PopIn50()),
                static_cast<long long>(Streamer->PopIn100()), PopSeconds,
                PopSeconds > 0 ? Streamer->PopIn50() / PopSeconds : 0.0, PopSeconds > 0 ? Streamer->PopIn100() / PopSeconds : 0.0,
                Streamer->NearLodFrames() / PopFrames, static_cast<long long>(Streamer->PopInFrames()));
            // Bugs 20, 168: instances that waited for the per-frame component budget.
            UE_LOG(LogSaBootstrap, Display, TEXT("Component budget: %.2f ms a frame; %lld instances waited, at most %d at once, %d waiting now, %lld created over the budget (queue bound)."),
                Streamer->ComponentBudget(), static_cast<long long>(Streamer->DeferredCreateTotal()),
                Streamer->DeferredCreatePeak(), Streamer->DeferredCreateCount(),
                static_cast<long long>(Streamer->OverBudgetCreateTotal()));
            // Bug 188 stage B: far proxies drawn and loaded, entities they replaced (last frame).
            UE_LOG(LogSaBootstrap, Display, TEXT("Far proxies: %s, %d drawn, %d loaded, %d entities replaced (%d instances and %d LODs matched); %d entities still drawn beyond the band; %d held entities drawn past their own distance (bug 291)."),
                Streamer->Hlod().IsActive() ? TEXT("on") : TEXT("off"), Streamer->Hlod().DrawnProxies(),
                Streamer->Hlod().LoadedProxies(), Streamer->Hlod().HiddenEntities(), Streamer->Hlod().MatchedInstances(),
                Streamer->Hlod().MatchedLods(), Streamer->Hlod().DrawnBeyond(), Streamer->Hlod().ExtendedEntities());
            // The LOD chain (docs/notes/world-slod.ru.md): SLOD cells drawn and loaded, LOD cells
            // they cover, SA LODs hidden where SA would draw them (last frame).
            UE_LOG(LogSaBootstrap, Display, TEXT("LOD chain: %s, %d of %d SLOD cells drawn, %d loaded, %d LOD cells covered, %d SA LODs hidden by the chain."),
                Streamer->Hlod().IsChain() ? TEXT("on") : TEXT("off"), Streamer->Hlod().DrawnSlods(), Streamer->Hlod().SlodCells(),
                Streamer->Hlod().LoadedSlods(), Streamer->Hlod().CoveredLodCells(), Streamer->Hlod().ChainHiddenLods());
            // LOD <-> HD swaps between drawn frames (sa::LodSwapMeter), per second: instant ones
            // (the HD or the LOD drawn at once at full alpha) within 100 m / 300 m / any distance.
            const sa::LodSwapCounts& Swaps = Streamer->LodSwaps();
            const auto SwapRate = [PopSeconds](int64 N) { return PopSeconds > 0 ? static_cast<double>(N) / PopSeconds : 0.0; };
            if (Swaps.frames == 0)
            {
                // ADR 0164: the meter runs with -SaLodSwapMeter (tools/run_streaming_routes.ps1 passes it).
                UE_LOG(LogSaBootstrap, Display, TEXT("LOD swaps and world pops: not measured (-SaLodSwapMeter)."));
            }
            else
            {
                UE_LOG(LogSaBootstrap, Display,
                    TEXT("LOD swaps: instant LOD->HD %.2f / %.2f / %.2f, HD->LOD %.2f / %.2f / %.2f per s (< 100 m / < 300 m / any); with a transition %.2f / %.2f per s; repeats within 1 s %.2f / %.2f / %.2f per s; frames with one %.1f%%, worst frame %d, %lld frames."),
                    SwapRate(Swaps.lodToHdInstant[0]), SwapRate(Swaps.lodToHdInstant[1]), SwapRate(Swaps.lodToHdInstant[2]),
                    SwapRate(Swaps.hdToLodInstant[0]), SwapRate(Swaps.hdToLodInstant[1]), SwapRate(Swaps.hdToLodInstant[2]),
                    SwapRate(Swaps.lodToHdFaded[2]), SwapRate(Swaps.hdToLodFaded[2]), SwapRate(Swaps.repeats[0]), SwapRate(Swaps.repeats[1]),
                    SwapRate(Swaps.repeats[2]), Swaps.frames > 0 ? 100.0 * Swaps.framesWithInstant / static_cast<double>(Swaps.frames) : 0.0,
                    Swaps.worstFrame, static_cast<long long>(Swaps.frames));
                // Entities appearing or vanishing in view at once, no part of a LOD swap (stage 1 of
                // docs/plan-streaming.ru.md; sa::LodSwapCounts).
                UE_LOG(LogSaBootstrap, Display,
                    TEXT("World pops: appear %.2f / %.2f / %.2f, vanish %.2f / %.2f / %.2f per s (< 100 m / < 300 m / any); frames with one %.1f%%, worst frame %d."),
                    SwapRate(Swaps.appearInstant[0]), SwapRate(Swaps.appearInstant[1]), SwapRate(Swaps.appearInstant[2]),
                    SwapRate(Swaps.vanishInstant[0]), SwapRate(Swaps.vanishInstant[1]), SwapRate(Swaps.vanishInstant[2]),
                    Swaps.frames > 0 ? 100.0 * Swaps.framesWithPop / static_cast<double>(Swaps.frames) : 0.0, Swaps.worstPopFrame);
            }
            UE_LOG(LogSaBootstrap, Display, TEXT("Population: %d peds now, %d created, %d removed, %d ped models with meshes, area %d."),
                static_cast<int32>(Streamed->PedPopulation.TotalPeds()), Streamed->PopulationSpawned, Streamed->PopulationRemoved,
                Streamed->PedMeshes.Num(), static_cast<int32>(CurrArea));
            LogPedAttractorStats();
            LogAccidentStats();
            UE_LOG(LogSaBootstrap, Display, TEXT("Traffic: %d cars now, %d created, %d removed, %d car models loaded, longest car spawn %.1f ms, %.0f m driven, %.0f m walked by peds."),
                Streamed->TrafficCars.Num(), Streamed->CarsCreated, Streamed->CarsRemoved,
                static_cast<int32>(Streamed->LoadedCars.size()), Streamed->LongestCarSpawnMs, Streamed->CarDistance,
                Streamed->PedDistance);
            UE_LOG(LogSaBootstrap, Display, TEXT("Traffic sees script cars: %d in the drivers' view last step."),
                Streamed->ScriptCarsSeenByTraffic);
            UE_LOG(LogSaBootstrap, Display, TEXT("Traffic fade: %d cars started fading in in view, %d out of view, %d faded out in view."),
                Streamed->CarsFadeStartedInView, Streamed->CarsFadeStartedOutOfView, Streamed->CarsFadedOut);
            UE_LOG(LogSaBootstrap, Display, TEXT("Peds round cars: %d walks round a car started, %d routes walked, %d ended early."),
                Streamed->WalkRoundsStarted, Streamed->WalkRoundsDone, Streamed->WalkRoundsAborted);
            UE_LOG(LogSaBootstrap, Display,
                TEXT("Peds round peds: %d avoids started, %d detours walked, %d ended early; %d scans, %d with a ped near, %d walk-into-ped events."),
                Streamed->AvoidPedsStarted, Streamed->AvoidPedsDone, Streamed->AvoidPedsQuit, Streamed->AvoidPedScans,
                Streamed->AvoidPedScansNear, Streamed->AvoidPedEvents);
            UE_LOG(LogSaBootstrap, Display,
                TEXT("Peds round objects: %d walks round an object started, %d walked, %d ended early; %d walks round a car or object the ped touched; %d blocked wander nodes."),
                Streamed->WalkRoundObjectsStarted, Streamed->WalkRoundObjectsDone, Streamed->WalkRoundObjectsAborted,
                Streamed->CollisionWalkRounds, Streamed->WanderNodesBlocked);
            UE_LOG(LogSaBootstrap, Display,
                TEXT("Traffic apart: closest pair of bounding-sphere centres %.2f m; pair-steps with intersecting bounding spheres %lld, with overlapping collision boxes %lld (deepest %.2f m), with touching collision models %lld (deepest %.3f m); car-steps touching a vehicle %d, passes run again %d; cars created touching another %d, at a spot used within 5 s %d; stuck cars removed %d; car-steps on rails %lld, under real physics %lld; cars put under real physics by a collision %d, by the route turning back %d."),
                Streamed->ClosestCarPair, Streamed->CarPairStepsSpheres, Streamed->CarPairStepsBoxes, Streamed->DeepestCarOverlap,
                Streamed->CarPairStepsModels, Streamed->DeepestCarPenetration,
                VehicleContacts, VehicleRepasses, Streamed->CarsCreatedTouching, Streamed->CarsCreatedRepeated,
                Streamed->StuckCarsRemoved, Streamed->CarStepsOnRails, Streamed->CarStepsPhysics, Streamed->CarsOffRailsHit,
                Streamed->CarsOffRailsTurn);
            UE_LOG(LogSaBootstrap, Display, TEXT("Traffic audio: %d AI horns started%s."), Streamed->CarHornsStarted,
                Audio ? *Audio->TrafficAudioText() : TEXT(", no audio"));
        }
        if (Recorder.IsRecording())
        {
            if (Streamer)
            {
                UE_LOG(LogSaBootstrap, Display, TEXT("Streaming: %d instances deleted while on screen:%s"),
                    Streamer->DeletedOnScreenCount(), *Streamer->DeletedOnScreenNames());
                UE_LOG(LogSaBootstrap, Display, TEXT("Streaming: %d model components with bounds that miss an instance."),
                    Streamer->StaleBoundsCount());
            }
            UE_LOG(LogSaBootstrap, Display,
                TEXT("Costs per drawn frame (ms): ped %.3f, player car %.3f, traffic cars %.3f, world draw %.3f; per step: population %.3f, traffic %.3f."),
                CostMs[0] / FMath::Max(CostFrames, 1), CostMs[1] / FMath::Max(CostFrames, 1), CostMs[2] / FMath::Max(CostFrames, 1),
                CostMs[3] / FMath::Max(CostFrames, 1), CostMs[4] / FMath::Max(SimSteps, 1u), CostMs[5] / FMath::Max(SimSteps, 1u));
            // The reports are written outside UE_LOG: a Shipping build (no logging) compiles the
            // log call away together with its arguments.
            const FString PerfSummary = Recorder.Finish(PerfName, FlythroughSeconds > 0
                ? FString::Printf(TEXT("flythrough %.0f s"), FlythroughSeconds) : FString(TEXT("static camera")));
            UE_LOG(LogSaBootstrap, Display, TEXT("Perf %s: %s"), *PerfName, *PerfSummary);
        }
        if (SaProfileSystems::Enabled())
        {
            const FString SystemsSummary = SaProfileSystems::Finish();
            UE_LOG(LogSaBootstrap, Display, TEXT("Systems %s: %s"), PerfName.IsEmpty() ? TEXT("systems") : *PerfName,
                *SystemsSummary);
        }
        if (SaProfileSystems::HitchLogEnabled())
        {
            const FString HitchSummary = SaProfileSystems::FinishHitches();
            UE_LOG(LogSaBootstrap, Display, TEXT("Hitches %s: %s"), PerfName.IsEmpty() ? TEXT("hitches") : *PerfName,
                *HitchSummary);
        }
        SmokeSeconds = 0;
        EndRun(TEXT("its time is up"));
    }
}

void ASaBootstrapGameMode::EndRun(const TCHAR* Why, const TCHAR* CallSite)
{
    // In a scenario sequence the next scenario starts (docs/notes/scenario-sequence.ru.md).
    if (!SaScenarioSequence::EndScenario(this, Why))
    {
        FPlatformMisc::RequestExit(false, CallSite);
    }
}

void ASaBootstrapGameMode::StartAudio()
{
    // CAudioEngine::Initialise: the player's AUDIO folder, by default the folder that holds the
    // converted content.
    FString ContentRoot, GameDir;
    if (FParse::Param(SaCommandLine(), TEXT("SaNoAudio")) ||
        !FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), ContentRoot))
    {
        return;
    }
    if (!FParse::Value(SaCommandLine(), TEXT("SaGameDir="), GameDir))
    {
        GameDir = FPaths::GetPath(ContentRoot);
    }
    TUniquePtr<FSaAudio> Started = MakeUnique<FSaAudio>();
    if (Started->Initialise(this, GameDir, ContentRoot, Random))
    {
        Started->ApplySettings(MenuSettings);
        Audio = MoveTemp(Started);
    }
}

void ASaBootstrapGameMode::TickAudio()
{
    if (!Audio)
    {
        return;
    }
    // The menu's sliders change MenuSettings in place; the engine follows them.
    Audio->ApplySettings(MenuSettings);
    const sa::TimerState& Time = Timer.State();
    FSaAudio::FFrame Frame;
    Frame.Clock.timeMs = Time.timeInMilliseconds;
    Frame.Clock.timeMsPauseMode = Time.timeInMillisecondsPauseMode;
    Frame.Clock.frameCounter = StepFrameCounter();
    Frame.Clock.paused = Time.userPause || Time.codePause;
    Frame.CameraPosition = StepCameraPosition(&Frame.CameraForward);
    Frame.CameraMode = CutsceneCameraActive() ? int16{-1} : ActiveCameraMode;
    Frame.CameraJustSwitched = bCameraJustSwitched;
    Frame.HasPlayer = PedActor != nullptr;
    Frame.PlayerPosition = PedActor ? PedPhysics.matrix.position : Frame.CameraPosition;
    Frame.PlayerInTheAir = (PedPhysics.pedFlags[0] & sa::PedFlag::kIsInTheAir) != 0;
    // CPed::IsAlive (0x5E0170): not PEDSTATE_DIE (0x36) or PEDSTATE_DEAD (0x37).
    // CAERadioTrackManager reads CPad::NextStationJustUp / LastStationJustUp of pad 0.
    // CPad::NextStationJustUp (0x5405B0) and LastStationJustUp: DPadUp/DPadDown held in the last
    // frame and not in this one. The pad steps at SimHz but the radio runs once a 30 FPS frame,
    // so the frame's state is what any step since the last audio tick held (bug 85: a press
    // released on a step without an audio tick was lost, and wheel notches one step apart gave
    // more presses than the exe's frames). At 30 Hz this is the step's own newState/oldState.
    const bool bPadOn = VehicleSession && VehicleSession->Pad.disablePlayerControls == 0;
    Frame.NextStation = bPadOn && RadioPrevFrameUp && !RadioFrameUp;
    Frame.LaRiotsActiveHere = LaRiotsActiveHere();
    Frame.LastStation = bPadOn && RadioPrevFrameDown && !RadioFrameDown;
    RadioPrevFrameUp = VehicleSession && RadioFrameUp;
    RadioPrevFrameDown = VehicleSession && RadioFrameDown;
    RadioFrameUp = RadioFrameDown = false;
    // Bug 274: each wheel notch of the frame is a released station button of its own.
    Frame.StationWheelNotches = bPadOn ? RadioFrameWheelNotches : 0;
    RadioFrameWheelNotches = 0;
    // CPad::IsRadioTrackSkipPressed (0x4E7F20): pressed in this frame and not in the last.
    Frame.TrackSkip = bPadOn && RadioFrameSkip && !RadioPrevFrameSkip;
    RadioPrevFrameSkip = VehicleSession && RadioFrameSkip;
    RadioFrameSkip = false;
    if (Frame.NextStation || Frame.LastStation)
    {
        UE_LOG(LogSaBootstrap, Display, TEXT("Radio pad: %s station released at %.3f s (frame %u)."),
            Frame.NextStation ? TEXT("next") : TEXT("previous"), ElapsedMilliseconds / 1000.0, Frame.Clock.frameCounter);
    }
    if (Frame.StationWheelNotches != 0)
    {
        UE_LOG(LogSaBootstrap, Display, TEXT("Radio pad: %d wheel notch(es) at %.3f s (frame %u)."),
            Frame.StationWheelNotches, ElapsedMilliseconds / 1000.0, Frame.Clock.frameCounter);
    }
    Frame.PlayerAlive = PedPhysics.pedState != 0x36 && PedPhysics.pedState != 0x37;
    Frame.PlayerInVehicle = PlayerInVehicle;
    Frame.UnderWaterness = CameraUnderWaterness;
    Frame.PlayerSurface = PedPhysics.contactSurface;
    Frame.GameHours = Clock.State().hours;
    Frame.GameDays = Clock.State().day;
    Frame.GameMonth = Clock.State().month;
    Frame.Stats = &PlayerStats;
    // CCutsceneMgr::ms_running: CAudioEngine::Service turns the stream fader to 0 (0x507840).
    Frame.CutsceneRunning = CutscenePlayer && CutscenePlayer->IsRunning();
    Audio->Tick(Frame);
    MenuSettings.userTrackIndex = static_cast<std::uint32_t>(Audio->Core().UserTracks().TrackIndex());
    TickCutsceneAudio();
}

void ASaBootstrapGameMode::EndPlay(const EEndPlayReason::Type Reason)
{
    if (Audio)
    {
        Audio->Shutdown();
        Audio.Reset();
    }
    TraceFile.Reset();
    TraceFramesFile.Reset();
    LatencyProbeReport();
    SaInputLatency::Report(TEXT("end of play"));
    // -SaHitchLog in a game the player quits: the summary (a timed run logged it already).
    SaProfileSystems::FinishHitches();
    SaShaderWarmup::Finish();
    // The cutscene owns actors of this world: let it go while the world is still there. Left to
    // the game mode's destructor, it destroyed them after the world's teardown and the process
    // crashed on exit whenever a cutscene was playing (the intro at a 60 s unattended run).
    CutscenePlayer.Reset();
    // The script objects' actors go with the world, their state with this game.
    ClearScriptObjects();
    ScriptObjectState.Reset();
    // The explosions and their FX hold textures and materials with strong references; they go
    // with the world (Start New Game and Load Game reopen the level).
    ExplosionHost.Reset();
    // The ped shadows' render targets and materials are outered to an actor of this world and
    // held by strong references: kept past the world's teardown, they kept the world itself
    // alive and Start New Game ended in "Fatal World Leaks" (bugs 207, 217).
    PedShadowHost.Reset();
    // The Modern sun's light actor, cached lit copies and tracked components go with the world.
    SaSunLight::Reset();
    SaReflections::Reset();
    SaLocalShadows::Reset();
    ReleaseWeatherFx();
    // Bug 206: work this world gave the thread pool must end with it. At exit the engine shuts
    // its modules down (UnloadModulesAtShutdown) before it destroys the thread pool, and a car
    // model read still decoding its textures then asked for the unloaded ImageWrapper module:
    // a failed check whose crash report crashed in turn (exit code 777003, no dump). It happened
    // under load, when the pool ran late (parallel scenario runs).
    StopCoronaIndex();
    StopPedAttractorIndex();
    WaitForWorkerReads();
    Super::EndPlay(Reason);
}

void ASaBootstrapGameMode::WaitForWorkerReads()
{
    if (!Streamed)
    {
        return;
    }
    for (auto& Read : Streamed->CarModelReads)
    {
        Read.Value.Wait();
    }
    Streamed->CarModelReads.Empty();
    for (auto& Read : Streamed->PedSkinReads)
    {
        Read.Value.Wait();
    }
    Streamed->PedSkinReads.Empty();
}

void ASaBootstrapGameMode::StartCutscenePlayer()
{
    FString ContentRoot;
    if (!FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), ContentRoot))
    {
        return;
    }
    CutscenePlayer = MakeUnique<FSaCutscene>(GetWorld(), ContentRoot, GtaOrigin);
    CutscenePlayer->SetCameraFade(&PlayerDeath().Fader);
    BindCutsceneAudio();
    if (Interface)
    {
        TSharedPtr<FSaInterface> Ui = Interface;
        CutscenePlayer->Text = [Ui](const std::string& Key) { return Ui->GetText(Key.c_str()); };
    }
    // -SaCutsceneShots=ms,ms: frames at these cutscene times, of the scripts' cutscenes too.
    FString ShotsText;
    if (FParse::Value(SaCommandLine(), TEXT("SaCutsceneShots="), ShotsText, false))
    {
        TArray<FString> Parts;
        ShotsText.ParseIntoArray(Parts, TEXT(","));
        for (const FString& Part : Parts)
        {
            CutsceneShots.Add(FCString::Atoi(*Part));
        }
        CutsceneShots.Sort();
    }
    FString Names;
    if (!FParse::Value(SaCommandLine(), TEXT("SaCutscene="), Names, false))
    {
        return;
    }
    // -SaCutscene=a,b plays the named cutscenes one after the other; "all" every folder of
    // content/cutscene (a load and playback check, usually with -SaCutsceneSkipAt=).
    if (Names.Equals(TEXT("all"), ESearchCase::IgnoreCase))
    {
        IFileManager::Get().FindFiles(CutsceneQueue, *FPaths::Combine(ContentRoot, TEXT("cutscene"), TEXT("*")), false, true);
        CutsceneQueue.Remove(TEXT("models"));
        CutsceneQueue.Sort();
    }
    else
    {
        Names.ParseIntoArray(CutsceneQueue, TEXT(","));
    }
    LoadQueuedCutscene();
}

void ASaBootstrapGameMode::LoadQueuedCutscene()
{
    CutsceneName.Reset();
    CutsceneStarted = false;
    CutsceneCleared = false;
    CutsceneShot = 0;
    while (!CutsceneQueue.IsEmpty() && CutsceneName.IsEmpty())
    {
        CutsceneName = CutsceneQueue[0];
        CutsceneQueue.RemoveAt(0);
        // What the intro script does: LOAD_MISSION_TEXT, LOAD_CUTSCENE, wait for
        // HAS_CUTSCENE_LOADED, START_CUTSCENE, wait for HAS_CUTSCENE_FINISHED, CLEAR_CUTSCENE.
        // -SaMissionText= names the GXT table; by default the cutscene's name without its last
        // letter (INTRO1A -> INTRO1), then the name itself.
        if (Interface)
        {
            FString Table;
            TArray<FString> Candidates;
            if (FParse::Value(SaCommandLine(), TEXT("SaMissionText="), Table))
            {
                Candidates.Add(Table.ToUpper());
            }
            else
            {
                Candidates.Add(CutsceneName.ToUpper().LeftChop(1));
                Candidates.Add(CutsceneName.ToUpper());
                Candidates.Add(CutsceneName.ToUpper().Replace(TEXT("_"), TEXT("")).LeftChop(1));
            }
            for (const FString& Candidate : Candidates)
            {
                FString TextError;
                if (Interface->LoadMissionText(TCHAR_TO_UTF8(*Candidate), TextError))
                {
                    UE_LOG(LogSaBootstrap, Display, TEXT("Cutscene: mission text %s."), *Candidate);
                    break;
                }
            }
        }
        FString Error;
        if (!CutscenePlayer->LoadCutscene(CutsceneName, Error))
        {
            UE_LOG(LogSaBootstrap, Error, TEXT("Cutscene %s: %s"), *CutsceneName, *Error);
            CutsceneName.Reset();
            continue;
        }
        CutsceneLoadScene();
        // The densities as ScriptLoadCutscene saves and zeroes them.
        CutscenePrevPedDensity = PedDensityMultiplier;
        CutscenePrevCarDensity = CarDensityMultiplier;
        PedDensityMultiplier = 0.f;
        CarDensityMultiplier = 0.f;
        // LoadCutsceneData_preload (0x5B05A0) preloads the track in the core (CutsceneManager::Audio)
        // and saves the extra colour; the .cut file's
        // "extracol" starts one (StartExtraColour(n - 1, false)), else StopExtraColour(false).
        CutscenePrevExtraColour = TimeCycle.ExtraColour();
        CutscenePrevExtraColourOn = TimeCycle.ExtraColourOn();
        const std::int32_t Extra = CutscenePlayer->Core().File().extraColour;
        if (Extra >= 0)
        {
            TimeCycle.StartExtraColour(Extra, false);
        }
        else
        {
            TimeCycle.StopExtraColour(false);
        }
    }
}

void ASaBootstrapGameMode::CutsceneLoadScene()
{
    // LoadCutsceneData_preload's "offset" line (0x5B09F2): CIplStore::AddIplsNeededAtPosn and
    // CStreaming::LoadScene at the cutscene offset (vehicles left out), so the place the
    // cutscene plays in is streamed in before it starts.
    const sa::CutsceneFile& File = CutscenePlayer->Core().File();
    if (File.hasOffset && !bStreamSceneLoaded)
    {
        // -SaCutscene loads at the first frame, before CGame's first LoadScene: the cutscene's
        // runs right after it (UpdateStreamedWorld), as the game's would after its own.
        bCutsceneLoadScenePending = true;
    }
    else if (File.hasOffset)
    {
        ScriptLoadScene(File.offset);
    }
}

bool ASaBootstrapGameMode::CutsceneCameraActive() const
{
    return CutscenePlayer && CutscenePlayer->IsRunning() && CutscenePlayer->Core().Camera().startingSpline;
}

void ASaBootstrapGameMode::StepCutscene()
{
    if (!CutscenePlayer)
    {
        return;
    }
    // CCutsceneMgr::IsCutsceneSkipButtonBeingPressed (0x4D5D10) on the step's pad: cross
    // (sprint, space) or the left mouse button held, Enter just pressed (down this step and not
    // the last). -SaCutsceneSkipAt=ms skips for tests.
    const bool EnterDown = StepKeyDown(EKeys::Enter);
    bool Skip = StepKeyDown(EKeys::SpaceBar) || StepKeyDown(EKeys::LeftMouseButton) || (EnterDown && !CutsceneEnterDown);
    CutsceneEnterDown = EnterDown;
    StepSkipPressed = Skip;
    int32 SkipAt = -1;
    if (FParse::Value(SaCommandLine(), TEXT("SaCutsceneSkipAt="), SkipAt) && CutscenePlayer->IsRunning() &&
        CutscenePlayer->TimeInMilliseconds() >= SkipAt)
    {
        Skip = true;
    }
    if (!CutsceneName.IsEmpty() && !CutsceneStarted && CutscenePlayer->HasLoaded() && !CutscenePlayer->IsRunning())
    {
        CutscenePlayer->StartCutscene();
        CutsceneStarted = true;
    }
    // CCutsceneMgr::Update_overlay (0x5B1720): the IPLs at the offset stay required while a
    // cutscene is loaded.
    if (Streamer && bStreamSceneLoaded && CutscenePlayer->HasLoaded() && CutscenePlayer->Core().File().hasOffset)
    {
        Streamer->Streaming().AddIplsNeededAtPosn(CutscenePlayer->Core().File().offset);
    }
    CutscenePlayer->Step(Timer.State(), Skip, CutsceneLights);
    if (Interface)
    {
        const sa::CutsceneManager& Core = CutscenePlayer->Core();
        Interface->Cutscene.WideScreen = Core.WideScreen();
        Interface->Cutscene.Running = Core.IsRunning();
        Interface->Cutscene.Fade = Core.Fade().value;
        const std::vector<std::uint8_t>& Message = CutscenePlayer->Message();
        Interface->Cutscene.Message = TArray<uint8>(Message.data(), static_cast<int32>(Message.size()));
    }
    if (CutsceneStarted && !CutsceneCleared && CutscenePlayer->IsRunning() && CutscenePlayer->HasFinished())
    {
        UE_LOG(LogSaBootstrap, Display, TEXT("Cutscene %s finished at %d ms%s."), *CutsceneName,
            CutscenePlayer->TimeInMilliseconds(), CutscenePlayer->WasSkipped() ? TEXT(" (skipped)") : TEXT(""));
        const bool bCameraData = CutscenePlayer->Core().HasCameraData();
        CutscenePlayer->Clear();
        if (bCameraData)
        {
            CameraRestoreWithJumpCut(TEXT("end of cutscene")); // DeleteCutsceneData_overlay (0x5AFEEE)
        }
        PedDensityMultiplier = CutscenePrevPedDensity;
        CarDensityMultiplier = CutscenePrevCarDensity;
        // DeleteCutsceneData_overlay (0x5AFD60) stops the track in the core (CutsceneManager::Audio)
        // and brings back the extra colour saved at the load.
        if (CutscenePrevExtraColourOn)
        {
            TimeCycle.StartExtraColour(CutscenePrevExtraColour, false);
        }
        else
        {
            TimeCycle.StopExtraColour(false);
        }
        CutsceneCleared = true;
        if (Interface)
        {
            Interface->Cutscene = {};
        }
        // -SaCutscene= stands in for a mission script, which fades TheCamera back to the picture
        // after CLEAR_CUTSCENE (DO_FADE); the cutscene's own fade to black is on that shared fade.
        PlayerDeath().Fader.Start(0.f, false);
        if (!CutsceneQueue.IsEmpty())
        {
            LoadQueuedCutscene();
        }
        else if (FParse::Param(SaCommandLine(), TEXT("SaCutsceneExit")))
        {
            EndRun(TEXT("the cutscenes ended"));
        }
    }
}

bool ASaBootstrapGameMode::PlayerDrawHidden() const
{
    // LoadCutsceneData_preload hides the player for a cutscene. CCamera::CamControl (0x52B545):
    // the active camera in MODE_1STPERSON_RUNABOUT (17), or targeting the ped in MODE_1STPERSON,
    // the sniper, M16, camera, heli cannon or rocket launcher modes (16, 7, 34, 46, 45, 8, 51),
    // clears the player's bIsVisible, and CPed::Render draws neither him nor his weapon (bug
    // 134); any other mode sets it again. The held object's flag (CTaskSimpleHoldEntity) is not
    // ported: the player holds nothing.
    if (CutscenePlayer && CutscenePlayer->IsProcessing())
    {
        return true;
    }
    const int16 Mode = ActiveCameraMode;
    return Mode == 17 || (!PlayerInVehicle && (Mode == 16 || Mode == 7 || Mode == 34 || Mode == 46 || Mode == 45 ||
        Mode == 8 || Mode == 51));
}

// -SaGameShots=ms,ms: a frame at each of these game times (CTimer::m_snTimeInMilliseconds), the
// scripted scenes between cutscenes included: <SaCaptureName or "game">_game_<ms>.png, with the
// drawn camera in the log.
void ASaBootstrapGameMode::CaptureGameShots()
{
    if (!bGameShotsParsed)
    {
        bGameShotsParsed = true;
        FString Text;
        if (FParse::Value(SaCommandLine(), TEXT("SaGameShots="), Text, false))
        {
            TArray<FString> Parts;
            Text.ParseIntoArray(Parts, TEXT(","));
            for (const FString& Part : Parts)
            {
                GameShots.Add(static_cast<uint32>(FCString::Atoi64(*Part)));
            }
            GameShots.Sort();
        }
    }
    const uint32 Now = Timer.State().timeInMilliseconds;
    if (GameShot >= GameShots.Num() || Now < GameShots[GameShot])
    {
        return;
    }
    while (GameShot < GameShots.Num() && Now >= GameShots[GameShot])
    {
        ++GameShot;
    }
    FString CaptureName = TEXT("game");
    FParse::Value(SaCommandLine(), TEXT("SaCaptureName="), CaptureName);
    FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots") /
        FString::Printf(TEXT("%s_game_%09u.png"), *CaptureName, Now), false, false);
    UE_LOG(LogSaBootstrap, Display, TEXT("Game shot at %u ms: camera %.2f %.2f %.2f front %.3f %.3f %.3f%s%s."), Now,
        DrawnCameraPosition.x, DrawnCameraPosition.y, DrawnCameraPosition.z,
        DrawnCameraForward.x, DrawnCameraForward.y, DrawnCameraForward.z,
        CutsceneCameraActive() ? TEXT(", cutscene") : TEXT(""),
        PedActor ? *FString::Printf(TEXT(", player %.2f %.2f %.2f"), PedPhysics.matrix.position.x, PedPhysics.matrix.position.y,
            PedPhysics.matrix.position.z) : TEXT(""));
}

void ASaBootstrapGameMode::DrawCutscene(float Alpha)
{
    if (!CutscenePlayer)
    {
        return;
    }
    CutscenePlayer->Draw(Alpha);
    if (PedActor)
    {
        // LoadCutsceneData_preload hides the player; DeleteCutsceneData shows it again.
        PedActor->SetActorHiddenInGame(PlayerDrawHidden());
    }
    APlayerController* Player = GetWorld()->GetFirstPlayerController();
    APawn* Pawn = Player ? Player->GetPawn() : nullptr;
    FVector Location;
    FRotator Rotation;
    float Fov = 70.f;
    if (!Pawn || !CutsceneCameraActive() || !CutscenePlayer->CameraView(Location, Rotation, Fov))
    {
        return;
    }
    ApplyCameraView(Location, Rotation, Fov);
    // A new cutscene (its time starts again) takes the frames again.
    if (CutscenePlayer->TimeInMilliseconds() < CutsceneShotLastTime)
    {
        CutsceneShot = 0;
    }
    CutsceneShotLastTime = CutscenePlayer->TimeInMilliseconds();
    if (CutsceneShot < CutsceneShots.Num() && CutscenePlayer->TimeInMilliseconds() >= CutsceneShots[CutsceneShot])
    {
        FString CaptureName = TEXT("cut");
        FParse::Value(SaCommandLine(), TEXT("SaCaptureName="), CaptureName);
        // The scripts' cutscenes have no queue name: the file's.
        const FString ShotName = CutsceneName.IsEmpty() ? FString(UTF8_TO_TCHAR(CutscenePlayer->Core().Name().c_str())) : CutsceneName;
        FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots") /
            FString::Printf(TEXT("%s_%s_%06d.png"), *CaptureName, *ShotName, CutsceneShots[CutsceneShot]), false, false);
        UE_LOG(LogSaBootstrap, Display, TEXT("Cutscene %s shot at %d ms (alpha %.2f): camera %.2f %.2f %.2f front %.3f %.3f %.3f fov %.1f."),
            *ShotName, CutscenePlayer->TimeInMilliseconds(), Alpha, DrawnCameraPosition.x, DrawnCameraPosition.y,
            DrawnCameraPosition.z, DrawnCameraForward.x, DrawnCameraForward.y, DrawnCameraForward.z, Fov);
        if (Streamer)
        {
            // Bug 235: in the cutscene scene nothing waits for a budget and nothing fades in by time.
            UE_LOG(LogSaBootstrap, Display, TEXT("Cutscene %s shot world: scene %s, %d instances waiting, %d fading, %lld list loads."),
                *ShotName, Streamer->InstantScene() ? TEXT("instant") : TEXT("streamed"), Streamer->DeferredCreateCount(),
                Streamer->FadingEntities(), static_cast<long long>(Streamer->Streaming().InstantSceneLoads()));
        }
        // Bug 203: the frame is black when TheCamera's fade (CDraw::FadeValue) stays at the fade
        // colour or the scripts' area is not the cutscene's interior; a scenario checks both here.
        const sa::CameraFade& Fade = CutscenePlayer->Core().Fade();
        UE_LOG(LogSaBootstrap, Display, TEXT("Cutscene %s shot screen: fade value %u (%s), area %d, %d drawn entities."),
            *ShotName, static_cast<uint32>(Fade.value), Fade.fading ? TEXT("fading") : TEXT("steady"),
            static_cast<int32>(CurrArea), DrawnEntities);
        int32 ObjectIndex = 0;
        for (const sa::CutsceneObject& Object : CutscenePlayer->Core().Objects())
        {
            const sa::AnimBlendFrame& RootFrame = Object.clump.frames[0];
            const FBox Bounds = CutscenePlayer->ObjectBounds(ObjectIndex++);
            UE_LOG(LogSaBootstrap, Display, TEXT("  %hs at %.2f %.2f %.2f, root key %.2f %.2f %.2f, %d clips, skinned %s"),
                Object.modelName.c_str(), Object.position.x, Object.position.y, Object.position.z, RootFrame.translation.x,
                RootFrame.translation.y, RootFrame.translation.z, static_cast<int32>(Object.clump.associations.size()),
                *Bounds.ToString());
        }
        ++CutsceneShot;
    }
}

void ASaBootstrapGameMode::LoadInterface()
{
    FString ContentRoot;
    if (!FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), ContentRoot))
    {
        UE_LOG(LogSaBootstrap, Display, TEXT("No -SaContentRoot=; no HUD or pause menu."));
        return;
    }
    TSharedPtr<FSaInterface> Loaded = MakeShared<FSaInterface>(MenuSettings);
    FString Error;
    if (!Loaded->Load(ContentRoot, Error))
    {
        UE_LOG(LogSaBootstrap, Warning, TEXT("Interface: %s; no HUD or pause menu."), *Error);
        return;
    }
    // The pause menu's stats pages read the player's CStats and weapon skills.
    Loaded->MenuStats = &PlayerStats;
    Loaded->MenuWeaponSkill = [this](std::int32_t Type) { return static_cast<std::int8_t>(PedWeaponOwner(Type).skill); };
    // The port's game menu in place of the original front end (docs/notes/game-menu.ru.md, ADR
    // 0166); -SaClassicMenu keeps the executable's, with the port's "Graphics: Original / Modern"
    // entry on its Options page (-SaNoGraphicsEntry leaves the page as the executable's table has it).
    if (!SaRunParam(TEXT("SaClassicMenu")))
    {
        Loaded->EnableGameMenu(PlayerControls);
        Loaded->GraphicsAvailable = [this](const sa::gfx::Setting& Setting, std::int32_t Value)
        {
            return !GraphicsOptions || GraphicsOptions->IsValueAvailable(Setting, Value);
        };
        if (GraphicsOptions)
        {
            FSaInterface* Menus = Loaded.Get();
            GraphicsOptions->OpenGameMenu = [Menus](const TCHAR* Why) { Menus->OpenGameMenu(sa::menu::Tab::Graphics, Why); };
            GraphicsOptions->GameMenuKeys = [Menus](const FString& Keys)
            {
                if (!Menus->ScriptMenuKeys(Keys))
                {
                    UE_LOG(LogSaBootstrap, Warning, TEXT("Interface: -SaGfxKeys=%s lists a key the game menu does not know."), *Keys);
                }
            };
        }
    }
    else if (!SaRunParam(TEXT("SaNoGraphicsEntry")))
    {
        Loaded->FrontendMenuState().EnableGraphicsEntry();
    }
    // -SaMenu= and -SaMenuKeys= apply to the first level only: a new game they choose reopens
    // the level, which must not open the menu again.
    static TSaPerRun<bool> bMenuOptionsUsed;
    const bool bFirstLevel = !bMenuOptionsUsed;
    bMenuOptionsUsed = true;
    if (bFirstLevel)
    {
        FParse::Value(SaCommandLine(), TEXT("SaMenu="), Loaded->OpenMenuAtStart);
        float MenuAtSeconds = 0.f;
        if (FParse::Value(SaCommandLine(), TEXT("SaMenuAt="), MenuAtSeconds) && MenuAtSeconds > 0.f)
        {
            Loaded->OpenMenuAtMs = static_cast<uint32>(MenuAtSeconds * 1000.f);
        }
    }
    // -SaMenuKeys=up,down,enter,...: keys pressed in the open menu, one per menu frame (the
    // pause menu's choices in an unattended run; -SaFrontend= drives the main menu).
    FString MenuKeys;
    if (bFirstLevel && FParse::Value(SaCommandLine(), TEXT("SaMenuKeys="), MenuKeys, false) && !Loaded->ScriptMenuKeys(MenuKeys))
    {
        UE_LOG(LogSaBootstrap, Warning, TEXT("Interface: -SaMenuKeys=%s lists a key that is not up, down or enter."), *MenuKeys);
    }
    Interface = Loaded;
}

void ASaBootstrapGameMode::LogRamFrame(float Alpha)
{
    // -SaRamFrameLog (bug 78): one line per drawn frame while the player drives, with the
    // player's car (drawn and last step's physics), the drawn camera and the nearest other car
    // (drawn, physics, status), to find what jerks in a ram.
    const bool bLog = SaRunParam(TEXT("SaRamFrameLog"));
    if (!bLog || !Vehicle || !PlayerInVehicle)
    {
        return;
    }
    const sa::Matrix Drawn = Vehicle->DrawnMatrix(Alpha);
    const sa::Vector3& Phys = Vehicle->Physics().matrix.position;
    const ASaVehicle* Other = nullptr;
    float Best = 30.f * 30.f;
    const auto Consider = [&](const ASaVehicle* Car)
    {
        if (!Car || Car == Vehicle)
        {
            return;
        }
        const sa::Vector3& P = Car->Physics().matrix.position;
        const float D = (P.x - Phys.x) * (P.x - Phys.x) + (P.y - Phys.y) * (P.y - Phys.y) + (P.z - Phys.z) * (P.z - Phys.z);
        if (D < Best)
        {
            Best = D;
            Other = Car;
        }
    };
    for (const ASaVehicle* Car : ScriptCars)
    {
        Consider(Car);
    }
    if (Streamed)
    {
        for (const FTrafficCar& Entry : Streamed->TrafficCars)
        {
            Consider(Entry.Actor.Get());
        }
    }
    FString OtherText = TEXT("none");
    if (Other)
    {
        const sa::Matrix O = Other->DrawnMatrix(Alpha);
        const sa::Vector3& OP = Other->Physics().matrix.position;
        OtherText = FString::Printf(TEXT("drawn %.4f %.4f %.4f fwd %.5f %.5f phys %.4f %.4f %.4f status %u"), O.position.x,
            O.position.y, O.position.z, O.forward.x, O.forward.y, OP.x, OP.y, OP.z, Other->Physics().status);
    }
    const sa::Vector3& V = Vehicle->Physics().moveSpeed;
    UE_LOG(LogSaBootstrap, Display,
        TEXT("Ram frame: step %u alpha %.3f t %.4f car drawn %.4f %.4f %.4f fwd %.5f %.5f phys %.4f %.4f %.4f speed %.4f %.4f "
             "camera %.4f %.4f %.4f fwd %.5f %.5f %.5f other %s"),
        SimSteps, Alpha, ElapsedMilliseconds / 1000.0, Drawn.position.x, Drawn.position.y, Drawn.position.z, Drawn.forward.x,
        Drawn.forward.y, Phys.x, Phys.y, Phys.z, V.x, V.y, DrawnCameraPosition.x, DrawnCameraPosition.y, DrawnCameraPosition.z,
        DrawnCameraForward.x, DrawnCameraForward.y, DrawnCameraForward.z, *OtherText);
}

std::int32_t ASaBootstrapGameMode::CurrentMoney() const
{
    return Cheats ? Cheats->Money() : (ScriptWorld ? ScriptWorld->Money() : 0);
}

FSaInterface::FPlayer ASaBootstrapGameMode::InterfacePlayer() const
{
    FSaInterface::FPlayer Player;
    Player.Money = bDisplayMoneySet ? DisplayMoney : CurrentMoney();
    Player.Health=PedPhysics.health; Player.Armour=PedPhysics.armour;
    Player.MaxHealth=static_cast<uint8>(FMath::Clamp(PedPhysics.maxHealth,0.f,255.f));
    Player.Breath=PedPhysics.breath; Player.BreathModifier=PlayerStats.GetFatAndMuscleModifier(8);
    Player.HealthModifier=PlayerStats.GetFatAndMuscleModifier(10);
    sa::PedJumpTask::SwimState Swim;
    const auto* Tree=PedIntelligence ? PedIntelligence->PersistentTask():nullptr;
    Player.Swimming=Tree && Tree->Swim(Swim);
    if (Vehicle && PlayerInVehicle)
    {
        const sa::VehiclePhysicsState& Car=Vehicle->Physics();
        Player.InDrowningVehicle=(Car.physicalFlags & sa::VehiclePhysicalFlag::kSubmergedInWater)!=0 &&
            (Car.vehicleFlags & sa::VehicleFlag::kIsDrowning)!=0;
    }
    const auto Heading = [](const sa::Vector3& Forward) { return std::atan2(-Forward.x, Forward.y); }; // CVector::Heading
    sa::Vector3 CameraForward{0.f, 1.f, 0.f};
    const sa::Vector3 Camera = GtaCamera(&CameraForward);
    if (Vehicle && PlayerInVehicle)
    {
        // CRadar::DrawMap (0x586B00): FindPlayerCentreOfWorldForMap, FindPlayerHeading and
        // FindPlayerSpeed are the vehicle's while the player is in one (bug 11: the ped's pose
        // is not where the vehicle is drawn). The vehicle as this frame draws it.
        const sa::Matrix Drawn = Vehicle->DrawnMatrix(InterfaceAlpha);
        const sa::VehiclePhysicsState& Car = Vehicle->Physics();
        Player.Position = Drawn.position;
        Player.Heading = Heading(Drawn.forward);
        Player.CameraHeading = Heading(CameraForward);
        Player.InVehicle = true;
        // Bug 71: the speed between the last two steps, as the frame draws the car. CRadar::DrawMap
        // sets m_radarRange from FindPlayerSpeed every frame with no smoothing (0x586B00 is the
        // only writer besides Initialise and InitFrontEndMap), so the range must follow the speed
        // per drawn frame, not in 30 Hz steps.
        Player.MoveSpeed = Vehicle->DrawnMoveSpeed(InterfaceAlpha);
        // m_nVehicleSubType: 3 a helicopter, 4 a plane (the others zoom by speed alike).
        Player.VehicleSubType = Car.kind == sa::VehicleKind::Plane ? 4 : Car.kind == sa::VehicleKind::Heli ? 3 : 0;
        Player.VehicleModel = Car.modelId;
        Player.VehicleZ = Drawn.position.z;
    }
    else if (PedActor && PedPoseCurrent.bValid)
    {
        // The ped and camera as drawn this frame, so the radar turns with the drawn view.
        Player.Position = DrawnPedPosition;
        Player.Heading = DrawnPedHeading;
        Player.CameraHeading = Heading(CameraForward);
    }
    else
    {
        Player.Position = Camera;
        Player.Heading = Heading(CameraForward);
        Player.CameraHeading = Player.Heading;
    }
    const sa::TimerState& Time = Timer.State();
    Player.Hours = Clock.State().hours;
    Player.Minutes = Clock.State().minutes;
    Player.CurrentDay = Clock.State().weekday;
    Player.Stats = &PlayerStats;
    Player.OnMission = ScriptHost.GetVm() && ScriptHost.GetVm()->IsPlayerOnAMission();
    GangRadarAreas(Player.GangAreas);
    // CHud::DrawAreaName's inputs (bug 232).
    Player.CurrArea = CurrArea;
    if (const FSaPlayerDeath* Death = PlayerDeathState.Get())
    {
        Player.CameraFading = Death->Fader.fading;
        Player.CameraFadeAlpha = Death->Fader.alpha;
    }
    Player.ExitEnterState = Streamed ? Streamed->EntryExits.ExitEnterState() : 0;
    Player.CutsceneProcessing = CutscenePlayer && CutscenePlayer->IsProcessing();
    // The interface's real-time tick: ms_fTimeStep of this frame's ticks (0 between ticks),
    // pause-mode milliseconds and the frame counter at SimHz, as at that frame rate.
    Player.TimeStep = InterfaceStepThisFrame;
    Player.TimeInMilliseconds = Time.timeInMilliseconds;
    Player.TimeInMsPauseMode = InterfacePauseMs;
    Player.FrameCounter = InterfaceTicks;
    if (WeaponsLoaded)
    {
        // CHud::DrawWeaponIcon / DrawAmmo read the player's active slot.
        const sa::Weapon& Active = PedWeaponSlots.Active();
        const sa::WeaponInfo* Std = WeaponTable.Get(Active.type);
        const sa::WeaponInfo* Skill = WeaponTable.Get(Active.type, PedWeaponOwner(Active.type).skill);
        Player.WeaponType = Active.type;
        // CPad::GetDisplayVitalStats(player) (0x5408B0): left shoulder 1 while the ped uses no gun.
        Player.DisplayVitalStats = PedPad.GetDisplayVitalStats(PedGunTask != nullptr);
        Player.WeaponModel = Std ? Std->modelId1 : -1;
        Player.WeaponIcon = WeaponIcon;
        Player.WeaponTotalAmmo = Active.totalAmmo;
        Player.WeaponAmmoInClip = Active.ammoInClip;
        Player.WeaponClipSize = Skill ? static_cast<int16>(Skill->ammoClip) : 0;
        Player.WeaponFire = Std ? static_cast<int32>(Std->fire) : 0;
        Player.WeaponSlot = Std ? Std->slot : -1;
        Player.CameraMode = PedCameraMode;
        // CHud::DrawCrossHairs hides the aim crosshair while the camera still flies into mode
        // 53 (0x58E1D2): the delay before the crosshair appears (bug 130).
        Player.CameraTransition = CamTransition.State().transitionState;
        Player.FreeAiming = PedFreeAiming;
        Player.UseGunSkipAim = PedGunTask && PedGunTask->skipAim;
        Player.WeaponMelee = Active.IsTypeMelee(WeaponTable);
        Player.WeaponCrosshair = WeaponCrosshair;
        Player.WeaponRadius = Skill ? sa::WeaponRadiusOnScreen(*Skill, Active.type, PedWeaponSlots.attackButtonCounter,
            (PedPhysics.pedFlags[0] & sa::gun_ped_flag::Ducking) != 0) : 0.f;
    }
    return Player;
}

void ASaBootstrapGameMode::DrawInterface(UCanvas* Canvas)
{
    if (Interface)
    {
        FSaInterface::FPlayer Player = InterfacePlayer();
        Player.Menus = ScriptMenus();
        Player.ScriptVm = ScriptHost.GetVm();
        Interface->SetRadarWorld(ScriptWorld ? ScriptWorld->RadarWorld() : nullptr);
        if (Audio)
        {
            // Render2dStuff (0x53E4FA) asks the radio every rendered frame: the pause menu is
            // CTimer::m_UserPause, the letterbox TheCamera.m_bWideScreenOn; no replays.
            const sa::AudioRadioNameDisplay Name = Audio->Core().Radio().DisplayRadioStationName(
                Interface->MenuActive(), false, Interface->Cutscene.WideScreen, Player.InVehicle);
            Player.RadioName = Name.shown;
            Player.RadioStation = Name.station;
            Player.RadioRetuning = Name.retuning;
        }
        Interface->Draw(Canvas, Player);
    }
}

float ASaBootstrapGameMode::DrawAspectRatio() const
{
    // CDraw::ms_fAspectRatio: 16:9 with the menu's widescreen option, else 4:3 (5:4 while a
    // script or a cutscene sets the letterbox). The executable stretches that picture over the
    // whole window, so on a 16:9 display without the option everything is a third wider than it
    // is tall and the mouse turns the picture faster across than down.
    // Deviation, only with -SaWindowAspect (docs/bugs.ru.md): the view window takes the game
    // window's own shape, as the widescreen fixes for the original do.
    if (bWindowAspect && GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport)
    {
        const FIntPoint Size = GEngine->GameViewport->Viewport->GetSizeXY();
        if (Size.X > 0 && Size.Y > 0)
        {
            return static_cast<float>(Size.X) / static_cast<float>(Size.Y);
        }
    }
    return MenuSettings.widescreen ? 16.f / 9.f
        : (CutscenePlayer && CutscenePlayer->Core().WideScreen()) || (ScriptWorld && ScriptWorld->WideScreen())
        ? 5.f / 4.f : 4.f / 3.f;
}

float ASaBootstrapGameMode::AimMouseAccelVertical() const
{
    // CCamera::m_fMouseAccelVertical (0xB6EC18) stays 0.0015 whatever the menu's mouse sensitivity
    // is: the executable's slider sets only m_fMouseAccelHorzntl. Process_AimWeapon turns the
    // pitch by mouseY * 4 * accelVertical and the yaw by mouseX * 2.5 * accelHorzntl (0x5221FC),
    // so with a low sensitivity the aim moves several times faster up and down than sideways
    // (7.7 times at 0.0003125).
    // Deviation, only with -SaMouseUniform (docs/bugs.ru.md): the vertical value follows the
    // horizontal one so that both turns have the same scale, 4 * vertical = 2.5 * horizontal.
    // A replayed trace of version 2 gives the value the original had (SaBootstrapTrace.cpp).
    if (TraceMouseAccelVertical >= 0.f)
    {
        return TraceMouseAccelVertical;
    }
    return bUniformMouse ? MenuSettings.mouseAccelHorizontal * 0.625f : sa::FollowCameraInputs().mouseAccelVertical;
}
