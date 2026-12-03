#include "SaAudio.h"
#include "SaScenarioSequence.h"
#include "FightAudio.h"
#include "SaUserFiles.h"
#include "SaProfileSystems.h"

#include "GameFramework/Actor.h"
#include "Engine/Engine.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Tasks/Task.h"

#include "AnimManager.h"
#include "MenuSettings.h"
#include "SurfaceInfos.h"

#include <cmath>

DEFINE_LOG_CATEGORY_STATIC(LogSaAudio, Log, All);

namespace
{
// The player's audio files, with the bank loader's reads on a worker thread (bug 335, ADR 0190).
// CAEMP3BankLoader reads through a CdStream channel, which the executable serves on its own
// thread while the frame goes on; the port read on the game thread, and a bank read behind the
// stream thread's read of a whole radio track (one lock for all files) held a frame for 312 ms.
// ReadAt and FileSize (configuration, stream tracks on the stream thread) stay as they were.
// -SaAudioSyncReads reads the banks on the game thread again.
class FSaAudioFiles final : public sa::AudioFileSystem
{
public:
    FSaAudioFiles(std::string GameDir, bool bInAsync) : Std(std::move(GameDir)), bAsync(bInAsync) {}
    ~FSaAudioFiles() override
    {
        Last.Wait(); // the read in flight writes into its own buffer, but reads Std
        if (Reads > 0)
        {
            UE_LOG(LogSaAudio, Display, TEXT("Audio bank reads: %d %s, the longest %.1f ms."), Reads,
                bAsync ? TEXT("on a worker thread") : TEXT("on the game thread (-SaAudioSyncReads)"), WorstMs.load());
        }
    }
    std::int64_t ReadAt(const std::string& Path, std::uint64_t Offset, void* Destination, std::size_t Size) override
    {
        return Std.ReadAt(Path, Offset, Destination, Size);
    }
    std::int64_t FileSize(const std::string& Path) override { return Std.FileSize(Path); }
    void ReadAsync(const std::string& Path, std::uint64_t Offset, std::shared_ptr<sa::AudioAsyncRead> Read) override
    {
        ++Reads;
        auto Job = [this, Path, Offset, Read]
        {
            const double Start = FPlatformTime::Seconds();
            const std::int64_t Got = Std.ReadAt(Path, Offset, Read->data.data(), Read->data.size());
            const float Ms = static_cast<float>((FPlatformTime::Seconds() - Start) * 1000.0);
            for (float Seen = WorstMs.load(); Ms > Seen && !WorstMs.compare_exchange_weak(Seen, Ms);) {}
            Read->Finish(Got);
        };
        if (!bAsync)
        {
            Job();
            return;
        }
        // One channel: the loader starts a read only once the last one has ended.
        Last = UE::Tasks::Launch(UE_SOURCE_LOCATION, MoveTemp(Job), UE::Tasks::ETaskPriority::BackgroundHigh);
    }

private:
    sa::StdAudioFileSystem Std;
    bool bAsync;
    UE::Tasks::FTask Last;
    int32 Reads{};
    std::atomic<float> WorstMs{0.f};
};
}

USaAudioOutput::USaAudioOutput(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
    NumChannels = 2;
    bAutoActivate = false;
    bIsUISound = true; // the game positions and attenuates its own sounds
}

bool USaAudioOutput::Init(int32& InSampleRate)
{
    SampleRate = InSampleRate;
    NumChannels = 2;
    return true;
}

int32 USaAudioOutput::OnGenerateAudio(float* OutAudio, int32 NumSamples)
{
    FMemory::Memzero(OutAudio, sizeof(float) * NumSamples);
    if (!Engine)
    {
        return NumSamples;
    }
    const double Start = FPlatformTime::Seconds();
    const uint32 Frames = static_cast<uint32>(NumSamples / 2);
    Engine->Mix(OutAudio, Frames, static_cast<uint32>(SampleRate.load()));
    // The primary buffer clips at full scale.
    float Peak = PeakLevel.load();
    float Squares = 0.f;
    for (int32 I = 0; I < NumSamples; ++I)
    {
        OutAudio[I] = FMath::Clamp(OutAudio[I], -1.f, 1.f);
        Peak = FMath::Max(Peak, FMath::Abs(OutAudio[I]));
        Squares += OutAudio[I] * OutAudio[I];
    }
    PeakLevel = Peak;
    SumSquares = SumSquares.load() + Squares;
    MixedFrames += static_cast<int32>(Frames);
    MixSeconds = MixSeconds.load() + (FPlatformTime::Seconds() - Start);
    return NumSamples;
}

bool FSaAudio::Initialise(AActor* Owner, const FString& GameDir, const FString& ContentRoot, sa::CrtRandom& Random)
{
    Files = std::make_unique<FSaAudioFiles>(std::string(TCHAR_TO_UTF8(*GameDir)),
        !FParse::Param(SaCommandLine(), TEXT("SaAudioSyncReads")));
    std::string Error;
    if (!Engine.Initialise(*Files, Random, &Error))
    {
        UE_LOG(LogSaAudio, Warning, TEXT("Audio: %s under %s; no sound."), UTF8_TO_TCHAR(Error.c_str()), *GameDir);
        return false;
    }
    FString SurfaceAudio;
    std::string SurfaceError;
    if (FFileHelper::LoadFileToString(SurfaceAudio, *FPaths::Combine(ContentRoot, TEXT("data"), TEXT("surfaud.dat"))) &&
        Surfaces.LoadSurfaceAudioInfos(TCHAR_TO_UTF8(*SurfaceAudio), &SurfaceError))
    {
        Engine.SetSurfaces(&Surfaces);
    }
    else
    {
        UE_LOG(LogSaAudio, Warning, TEXT("Audio: no data/surfaud.dat under %s; footsteps use the generic bank."), *ContentRoot);
    }
    // CGame::Initialise loads the banks; CAudioEngine::InitialisePostLoading, which waits for
    // them and stops the loading tune, comes when the game has been initialised
    // (InitialisePostLoading below, WinMain's state 8).
    for (int32 I = 0; I < 20; ++I)
    {
        Engine.Hardware().WaitForBankReads();
        Engine.Hardware().Service();
    }
    PlayerAudio.Initialise(Engine, this);
    PlayerSpeech.Initialise(Engine, &SpeechSource, sa::audio_ped_type::kPlayer, -1, false);
    InitialiseUserTracks();
    PedState.isPlayer = true;

    FString WavPath;
    if (FParse::Value(SaCommandLine(), TEXT("SaAudioWav="), WavPath))
    {
        // No device: the game thread pulls the mix at real time and writes 16-bit stereo 48 kHz.
        Wav.Reset(SaUserFiles::MayWrite(WavPath, TEXT("-SaAudioWav")) ? IFileManager::Get().CreateFileWriter(*WavPath) : nullptr);
        if (Wav)
        {
            uint8 Header[44] = {};
            Wav->Serialize(Header, sizeof(Header));
        }
        UE_LOG(LogSaAudio, Display, TEXT("Audio: writing %s instead of the audio device."), *WavPath);
    }
    else if (!FApp::CanEverRenderAudio() || !GEngine || !GEngine->GetMainAudioDeviceRaw())
    {
        bPullWithoutDevice = true;
        UE_LOG(LogSaAudio, Display, TEXT("Audio: no audio device; the game thread pulls the mix at real time and drops it."));
    }
    else
    {
        Output = NewObject<USaAudioOutput>(Owner, TEXT("SaAudioOutput"));
        Output->Engine = &Engine;
        Output->RegisterComponent();
        Output->Start();
    }

    bLog = FParse::Param(SaCommandLine(), TEXT("SaAudioLog"));
    int32 Station = -1;
    if (FParse::Value(SaCommandLine(), TEXT("SaRadio="), Station) && Station >= 0 && Station < sa::radio::kOff)
    {
        // A listening aid until vehicles arrive: the player counts as sitting in a civilian car tuned to it.
        bTestRadio = true;
        TestCar.radioType = Station == sa::radio::kEmergency ? 3 : 0;
        TestCar.radioStation = static_cast<std::int8_t>(Station);
    }
    UE_LOG(LogSaAudio, Display, TEXT("Audio: %s, %d banks, %d tracks, 48 channels, output %d Hz%s."),
        *GameDir, static_cast<int32>(Engine.Config().banks.size()), static_cast<int32>(Engine.Config().tracks.size()),
        Output ? Output->SampleRate.load() : 48000,
        bTestRadio ? *FString::Printf(TEXT(", test radio station %d"), Station) : TEXT(""));
    return true;
}

void FSaAudio::StartLoadingTune()
{
    if (!Engine.Initialised())
    {
        return;
    }
    // The tune's two sounds were loaded by CAEFrontendAudioEntity::Initialise; the menu's
    // frames have serviced the bank loader since.
    for (int32 I = 0; I < 200 && Engine.Hardware().BankLoader().PendingRequests() > 0; ++I)
    {
        Engine.Hardware().WaitForBankReads();
        Engine.Hardware().Service();
    }
    Engine.StartLoadingTune();
    UE_LOG(LogSaAudio, Display, TEXT("Audio: loading tune %s (CAudioEngine::StartLoadingTune)."),
        Engine.IsLoadingTuneActive() ? TEXT("playing") : TEXT("not loaded, silent"));
}

void FSaAudio::ServiceLoadingTune(float Volume)
{
    if (Engine.Initialised())
    {
        Engine.ServiceLoadingTune(Volume);
    }
}

void FSaAudio::InitialisePostLoading()
{
    if (!Engine.Initialised() || bPostLoadingDone)
    {
        return;
    }
    bPostLoadingDone = true;
    const bool Tune = Engine.IsLoadingTuneActive();
    const bool Resident = Engine.InitialisePostLoading();
    UE_LOG(LogSaAudio, Display, TEXT("Audio: InitialisePostLoading, resident banks %s%s."),
        Resident ? TEXT("loaded") : TEXT("pending"), Tune ? TEXT(", the loading tune stops") : TEXT(""));
}

void FSaAudio::FinishWav()
{
    if (!Wav)
    {
        return;
    }
    const uint32 DataBytes = WavFrames * 4;
    const auto Put32 = [](uint8* P, uint32 V) { P[0] = V & 0xFF; P[1] = (V >> 8) & 0xFF; P[2] = (V >> 16) & 0xFF; P[3] = V >> 24; };
    const auto Put16 = [](uint8* P, uint16 V) { P[0] = V & 0xFF; P[1] = V >> 8; };
    uint8 H[44];
    FMemory::Memcpy(H, "RIFF", 4);
    Put32(H + 4, 36 + DataBytes);
    FMemory::Memcpy(H + 8, "WAVEfmt ", 8);
    Put32(H + 16, 16);
    Put16(H + 20, 1);
    Put16(H + 22, 2);
    Put32(H + 24, 48000);
    Put32(H + 28, 48000 * 4);
    Put16(H + 32, 4);
    Put16(H + 34, 16);
    FMemory::Memcpy(H + 36, "data", 4);
    Put32(H + 40, DataBytes);
    Wav->Seek(0);
    Wav->Serialize(H, sizeof(H));
    Wav->Close();
    Wav.Reset();
}

void FSaAudio::PullWav(float DeltaSeconds)
{
    WavDebt += DeltaSeconds * 48000.0;
    const int32 Frames = static_cast<int32>(WavDebt);
    if ((!Wav && !bPullWithoutDevice) || Frames <= 0)
    {
        return;
    }
    WavDebt -= Frames;
    TArray<float> Mix;
    Mix.SetNumZeroed(Frames * 2);
    const double Start = FPlatformTime::Seconds();
    Engine.Mix(Mix.GetData(), static_cast<uint32>(Frames), 48000);
    WavMixSeconds += FPlatformTime::Seconds() - Start;
    if (!Wav)
    {
        return;
    }
    TArray<int16> Pcm;
    Pcm.SetNumUninitialized(Frames * 2);
    for (int32 I = 0; I < Frames * 2; ++I)
    {
        const float V = FMath::Clamp(Mix[I], -1.f, 1.f);
        Pcm[I] = static_cast<int16>(V * 32767.f);
        WavPeak = FMath::Max(WavPeak, FMath::Abs(V));
        WavSquares += V * V;
    }
    Wav->Serialize(Pcm.GetData(), Pcm.Num() * sizeof(int16));
    WavFrames += static_cast<uint32>(Frames);
    WavWindowFrames += Frames;
}

void FSaAudio::Shutdown()
{
    MeleeSounds.clear();
    FinishWav();
    for (auto& Pair : PedSpeeches)
    {
        Pair.Value->Entity.Terminate();
    }
    PedSpeeches.Reset();
    for (auto& Pair : OtherPeds)
    {
        Pair.Value->Weapon.Reset();
        Pair.Value->Entity.Terminate();
    }
    OtherPeds.Reset();
    for (auto& Pair : OtherVehicles)
    {
        Pair.Value->Entity.Terminate();
    }
    OtherVehicles.Reset();
    for (auto& Pair : Vehicles)
    {
        Pair.Value->Terminate();
    }
    Vehicles.Reset();
    if (Output)
    {
        Output->Stop();
        Output->Engine = nullptr;
        Output = nullptr;
    }
    PlayerSpeech.Terminate();
    PlayerAudio.Terminate();
    Engine.Shutdown();
}

FSaAudio::~FSaAudio()
{
    Shutdown();
}

void FSaAudio::InitialiseUserTracks()
{
    // CAEUserRadioTrackManager::Initialise (0x4F35B0): sa-utrax.dat / sa-ufiles.dat in the user
    // files, which CAEUserRadioTrackManager::ScanUserTracks writes. The scan is not ported, so the
    // port reads the list a scan left in its own user files, or else (read only) the original's.
    // -SaUserTracksDir=<directory> names another folder holding the two files.
    FString Directory;
    if (!FParse::Value(SaCommandLine(), TEXT("SaUserTracksDir="), Directory))
    {
        Directory = SaUserFiles::Directory();
        if (!FPaths::FileExists(FPaths::Combine(Directory, TEXT("sa-utrax.dat"))))
        {
            Directory = SaUserFiles::OriginalDirectory();
        }
    }
    Engine.UserTracks().notPortedLog = [](const std::string& What)
    {
        UE_LOG(LogSaAudio, Warning, TEXT("Audio: %s."), UTF8_TO_TCHAR(What.c_str()));
    };
    Engine.InitialiseUserTracks(std::filesystem::path(*Directory), 0, 0);
    UE_LOG(LogSaAudio, Display, TEXT("Audio: %d user tracks listed in %s (the scan is not ported)."),
        static_cast<int32>(Engine.UserTracks().Count()), *Directory);
}

void FSaAudio::ApplySettings(const sa::MenuSettings& InSettings)
{
    // -SaRadioVolume= / -SaSfxVolume= (0..64): listening aids; gta_sa.set is never written.
    sa::MenuSettings Settings = InSettings;
    int32 Override = 0;
    if (FParse::Value(SaCommandLine(), TEXT("SaRadioVolume="), Override))
    {
        Settings.radioVolume = static_cast<std::uint8_t>(FMath::Clamp(Override, 0, 64));
    }
    if (FParse::Value(SaCommandLine(), TEXT("SaSfxVolume="), Override))
    {
        Settings.sfxVolume = static_cast<std::uint8_t>(FMath::Clamp(Override, 0, 64));
    }
    // CMenuManager::LoadSettings / the audio page: CAudioEngine::SetMusicMasterVolume and
    // SetEffectsMasterVolume, the radio equaliser and auto-retune switches.
    if (Settings.sfxVolume != LoggedSfx || Settings.radioVolume != LoggedRadio)
    {
        LoggedSfx = Settings.sfxVolume;
        LoggedRadio = Settings.radioVolume;
        UE_LOG(LogSaAudio, Display, TEXT("Audio: sfx volume %d/64, radio volume %d/64, radio eq %d, auto retune %d."),
            Settings.sfxVolume, Settings.radioVolume, Settings.radioEq ? 1 : 0, Settings.radioAutoSelect ? 1 : 0);
    }
    Engine.SetMusicMasterVolume(static_cast<std::int8_t>(Settings.radioVolume));
    Engine.SetEffectsMasterVolume(static_cast<std::int8_t>(Settings.sfxVolume));
    Engine.Radio().SetBassEnhanceOnOff(Settings.radioEq);
    Engine.Radio().SetRadioAutoRetuneOnOff(Settings.radioAutoSelect);
    // CMenuManager::m_RadioMode and m_UserTrackIndex are the variables the user track manager
    // reads; the index is taken from gta_sa.set once and the host writes it back.
    Engine.UserTracks().SetPlayMode(Settings.radioMode);
    if (!bUserTrackIndexRestored)
    {
        bUserTrackIndexRestored = true;
        Engine.UserTracks().RestoreTrackIndex(static_cast<std::int32_t>(Settings.userTrackIndex));
    }
}

void FSaAudio::PlayerFootsteps(const sa::AnimBlendClump& Clump, sa::PedMoveState MoveState, bool Standing, bool PlayerSneak,
    bool Ducking)
{
    PlayFootstep(Footstep(Clump, MoveState, Standing, PlayerSneak, Ducking));
}

void FSaAudio::PlayFootstep(const sa::AudioFootstep& Step)
{
    if (Step.event)
    {
        PlayerAudio.AddAudioEvent(Step.event, Step.volume, Step.speed);
    }
}

sa::AudioFootstep FSaAudio::Footstep(const sa::AnimBlendClump& Clump, sa::PedMoveState MoveState, bool Standing,
    bool PlayerSneak, bool Ducking)
{
    sa::AudioFootstepInputs In;
    In.isStanding = Standing;
    In.isDucking = Ducking;
    const sa::AnimBlendAssociation* Walk = nullptr;
    for (const sa::AnimBlendAssociation& A : Clump.associations)
    {
        if (A.HasFlag(sa::kAnimWalk))
        {
            In.walkBlend += A.blendAmount;
            Walk = &A;
        }
        else if (!A.HasFlag(sa::kAnimDontAddToPartialBlend) && A.HasFlag(sa::kAnimPartial))
        {
            In.idleBlend += A.blendAmount;
        }
    }
    if (Walk && Walk->hierarchy)
    {
        In.hasWalkAnim = true;
        In.walkTotalTime = Walk->hierarchy->totalTime;
        In.walkCurrentTime = Walk->currentTime;
        In.walkTimeStep = Walk->timeStep;
    }
    In.moveState = static_cast<std::int32_t>(MoveState);
    In.playerSneak = PlayerSneak;
    return sa::AudioPlayFootSteps(In);
}

// What ProcessVehicleSkidding (0x4F8F10) and ProcessEngineDamage (0x4FAE20) read of the vehicle:
// m_nVehicleType (a BMX is a bike, 9), the pedal, health, wheels and the contact surface's
// audio class (SurfaceInfos_c::IsAudio*).
void FSaAudio::FillSkidAndDamage(sa::AudioVehicleState& S, const sa::VehiclePhysicsState& V, const sa::Transmission& Gears) const
{
    const bool Bike = V.kind == sa::VehicleKind::Bike || V.kind == sa::VehicleKind::Bmx;
    S.vehicleType = Bike ? 9u : V.kind == sa::VehicleKind::Boat ? 5u : 0u;
    S.gasPedal = V.gasPedal;
    S.health = V.health;
    S.contactWheels = V.numContactWheels;
    S.wheelStates = V.wheelStates;
    S.wheelCounts = V.wheelCounts;
    S.driveType = Gears.driveType;
    const std::uint32_t Surface = V.contactSurface;
    S.skidGrass = Surfaces.IsAudioGrass(Surface);
    S.skidLongGrass = Surfaces.IsAudioLongGrass(Surface);
    S.skidGravel = Surfaces.IsAudioGravel(Surface);
    S.skidSand = Surfaces.IsAudioSand(Surface);
    S.skidWater = Surfaces.IsAudioWater(Surface);
}

void FSaAudio::Vehicle(const void* Key, sa::VehiclePhysicsState& V, const sa::Transmission& Gears, bool PlayerDriver,
    const sa::VehiclePadInput& Pad, bool Horn)
{
    SA_SYSTEM_SCOPE(Audio);
    if (!Engine.Initialised())
    {
        return;
    }
    TUniquePtr<sa::AudioVehicleEntity>& Entity = Vehicles.FindOrAdd(Key);
    if (!Entity)
    {
        Entity = MakeUnique<sa::AudioVehicleEntity>();
        Entity->Initialise(Engine, V.modelId);
    }
    // A traffic car the player took keeps its entity.
    TrafficKeys.Remove(Key);
    sa::AudioVehicleState S;
    S.position = V.matrix.position;
    S.forward = V.matrix.forward;
    S.moveSpeed = V.moveSpeed;
    S.abandoned = V.status == 4;
    S.wrecked = V.status == 5;
    S.engineOn = (V.vehicleFlags & sa::VehicleFlag::kEngineOn) != 0;
    S.handbrakeOn = (V.vehicleFlags & sa::VehicleFlag::kIsHandbrakeOn) != 0;
    S.drowning = (V.vehicleFlags & sa::VehicleFlag::kIsDrowning) != 0;
    S.playerDriver = PlayerDriver;
    S.accelerate = Pad.accelerate;
    S.brake = Pad.brake;
    S.currentGear = V.currentGear;
    S.wheelSpinForAudio = V.wheelSpinForAudio;
    S.driveWheelsOnGround = V.numDriveWheelsOnGround;
    S.horn = Horn && PlayerDriver;
    S.bikeLeanAngle = V.bike.leanAngle;
    S.bikeContactWheels = V.numContactWheels;
    S.bmxControlPedaling = V.bike.controlPedaling;
    S.bmxCrankAngle = V.bike.crankAngle;
    S.bmxFreewheeling = V.bike.freewheeling;
    FillSkidAndDamage(S, V, Gears);
    S.maxVelocity = Gears.maxVelocity;
    S.numberOfGears = Gears.numberOfGears;
    for (int32 I = 0; I < 6; ++I)
    {
        S.gears[I] = {Gears.gears[I].maxVelocity, Gears.gears[I].changeUpVelocity, Gears.gears[I].changeDownVelocity};
    }
    if (Entity->Service(S))
    {
        V.vehicleFlags |= sa::VehicleFlag::kAudioChangingGear;
    }
    else
    {
        V.vehicleFlags &= ~sa::VehicleFlag::kAudioChangingGear;
    }
    LogBicycle(*Entity, V.modelId);
    // Bugs 119 and 125: the first damaged-engine loops and the first skid loop.
    for (int32 I = 0; I < 2; ++I)
    {
        const sa::AudioSound* Sound = Entity->EngineSound(9 + I);
        if (Sound && !bLoggedEngineDamage[I])
        {
            bLoggedEngineDamage[I] = true;
            UE_LOG(LogSaAudio, Display, TEXT("Audio: damaged engine loop %d (model %d, health %.0f): slot %d, sound %d, volume %.2f, speed %.3f."),
                9 + I, V.modelId, V.health, Sound->bankSlot, Sound->soundId, Sound->volume, Sound->speed);
        }
    }
    if (Entity->SkidSound() != -1 && !bLoggedSkid)
    {
        bLoggedSkid = true;
        UE_LOG(LogSaAudio, Display, TEXT("Audio: skid loop sound %d (model %d, sound type %d)."), Entity->SkidSound(),
            V.modelId, Entity->SoundType());
    }
}

void FSaAudio::LogBicycle(const sa::AudioVehicleEntity& Entity, int32 ModelId)
{
    if (Entity.SoundType() != 2)
    {
        return;
    }
    static const TCHAR* const Names[4] = {TEXT("rolling"), TEXT("freewheel tick"), TEXT("chain clang"), TEXT("bell")};
    for (int32 I = 0; I < 4; ++I)
    {
        const sa::AudioSound* Sound = I < 3 ? Entity.EngineSound(I + 1) : Entity.HornSound();
        const bool On = Sound != nullptr;
        if (On && !bLoggedBicycle[I])
        {
            bLoggedBicycle[I] = true;
            UE_LOG(LogSaAudio, Display, TEXT("Audio: bicycle (model %d): %s."), ModelId, Names[I]);
            if (Sound)
            {
                UE_LOG(LogSaAudio, Display, TEXT("Audio: bicycle sound %d: slot %d, sound %d, volume %.2f, speed %.3f."),
                    I + 1, Sound->bankSlot, Sound->soundId, Sound->volume, Sound->speed);
            }
        }
    }
}

bool FSaAudio::TrafficVehicle(const void* Key, sa::VehiclePhysicsState& V, const sa::Transmission& Gears,
    std::uint8_t Status, float AutopilotSpeed, sa::VehicleHorn& Horn)
{
    SA_SYSTEM_SCOPE(Audio);
    if (!Engine.Initialised())
    {
        return false;
    }
    TUniquePtr<sa::AudioVehicleEntity>& Entity = Vehicles.FindOrAdd(Key);
    if (!Entity)
    {
        // CAEVehicleAudioEntity::Initialise (0x4F7670) with the vehicle.
        Entity = MakeUnique<sa::AudioVehicleEntity>();
        Entity->Initialise(Engine, V.modelId);
    }
    TrafficKeys.Add(Key);
    sa::AudioVehicleState S;
    S.position = V.matrix.position;
    S.forward = V.matrix.forward;
    S.moveSpeed = V.moveSpeed;
    S.statusSimple = Status == 2;
    S.autopilotSpeed = AutopilotSpeed;
    S.abandoned = Status == 4;
    S.wrecked = Status == 5;
    S.engineOn = (V.vehicleFlags & sa::VehicleFlag::kEngineOn) != 0;
    S.handbrakeOn = (V.vehicleFlags & sa::VehicleFlag::kIsHandbrakeOn) != 0;
    S.drowning = (V.vehicleFlags & sa::VehicleFlag::kIsDrowning) != 0;
    S.currentGear = V.currentGear;
    S.wheelSpinForAudio = V.wheelSpinForAudio;
    S.driveWheelsOnGround = V.numDriveWheelsOnGround;
    S.aiHorn = &Horn;
    S.status = Status;
    S.bikeLeanAngle = V.bike.leanAngle;
    S.bikeContactWheels = V.numContactWheels;
    S.bmxControlPedaling = V.bike.controlPedaling;
    S.bmxCrankAngle = V.bike.crankAngle;
    S.bmxFreewheeling = V.bike.freewheeling;
    FillSkidAndDamage(S, V, Gears);
    S.maxVelocity = Gears.maxVelocity;
    S.numberOfGears = Gears.numberOfGears;
    for (int32 I = 0; I < 6; ++I)
    {
        S.gears[I] = {Gears.gears[I].maxVelocity, Gears.gears[I].changeUpVelocity, Gears.gears[I].changeDownVelocity};
    }
    // A new honk: the counter is at the pattern's first call (44) for the first time. PlayCarHorn
    // sets 45 and ReduceHornCounter takes it to 44 in the same step, before this service, as in
    // the executable (ProcessControl before the audio entity's service).
    // GetHornState clamps a counter above 44 to 44, so the counter after the service is kept.
    const bool HornStarting = Horn.hornCounter > 44 ||
                              (Horn.hornCounter == 44 && TrafficHornCounters.FindRef(Key) != 44u);
    if (Entity->Service(S))
    {
        V.vehicleFlags |= sa::VehicleFlag::kAudioChangingGear;
    }
    else
    {
        V.vehicleFlags &= ~sa::VehicleFlag::kAudioChangingGear;
    }
    const bool HornOn = Entity->HornOn();
    TrafficHornCounters.Add(Key, Horn.hornCounter);
    if (HornStarting)
    {
        // A new honk: GetHornState chose its pattern this step.
        ++TrafficHornsStarted;
        if (TrafficHornsLogged < 20)
        {
            ++TrafficHornsLogged;
            UE_LOG(LogSaAudio, Display, TEXT("Audio: traffic car (model %d) sounds its horn, pattern %d."), V.modelId,
                static_cast<int32>(Horn.hornPattern));
        }
    }
    return HornOn;
}

void FSaAudio::TrafficText(FString& Text) const
{
    int32 Cars = 0, Idle = 0, Cruise = 0, Off = 0, Horns = 0, Waiting = 0;
    for (const auto& Pair : Vehicles)
    {
        if (!TrafficKeys.Contains(Pair.Key))
        {
            continue;
        }
        ++Cars;
        const sa::AudioVehicleEntity& E = *Pair.Value;
        Idle += E.state == sa::AudioVehicleEntity::EState::DummyId ? 1 : 0;
        Cruise += E.state == sa::AudioVehicleEntity::EState::DummyCrz ? 1 : 0;
        Off += E.state == sa::AudioVehicleEntity::EState::CarOff ? 1 : 0;
        Horns += E.HornOn() ? 1 : 0;
        Waiting += E.DummySlot() == -1 ? 1 : 0;
    }
    if (Cars > 0 || TrafficHornsStarted > 0)
    {
        Text += FString::Printf(TEXT(", traffic %d cars: engines idle %d cruise %d off %d, no bank slot %d, horns %d (started %d)"),
            Cars, Idle, Cruise, Off, Waiting, Horns, TrafficHornsStarted);
    }
}

void FSaAudio::ParkedVehicle(const void* Key, sa::VehiclePhysicsState& V, const sa::Transmission& Gears, std::uint8_t Status)
{
    TUniquePtr<sa::AudioVehicleEntity>* Found = Vehicles.Find(Key);
    if (!Engine.Initialised() || !Found)
    {
        return;
    }
    sa::AudioVehicleEntity& Entity = **Found;
    TrafficKeys.Remove(Key);
    sa::AudioVehicleState S;
    S.position = V.matrix.position;
    S.forward = V.matrix.forward;
    S.moveSpeed = V.moveSpeed;
    S.status = Status;
    S.statusSimple = Status == 2;
    S.abandoned = Status == 4;
    S.wrecked = Status == 5;
    S.engineOn = (V.vehicleFlags & sa::VehicleFlag::kEngineOn) != 0;
    S.handbrakeOn = (V.vehicleFlags & sa::VehicleFlag::kIsHandbrakeOn) != 0;
    S.drowning = (V.vehicleFlags & sa::VehicleFlag::kIsDrowning) != 0;
    S.currentGear = V.currentGear;
    S.wheelSpinForAudio = V.wheelSpinForAudio;
    S.driveWheelsOnGround = V.numDriveWheelsOnGround;
    S.bikeLeanAngle = V.bike.leanAngle;
    S.bikeContactWheels = V.numContactWheels;
    S.bmxControlPedaling = V.bike.controlPedaling;
    S.bmxCrankAngle = V.bike.crankAngle;
    S.bmxFreewheeling = V.bike.freewheeling;
    FillSkidAndDamage(S, V, Gears);
    S.maxVelocity = Gears.maxVelocity;
    S.numberOfGears = Gears.numberOfGears;
    for (int32 I = 0; I < 6; ++I)
    {
        S.gears[I] = {Gears.gears[I].maxVelocity, Gears.gears[I].changeUpVelocity, Gears.gears[I].changeDownVelocity};
    }
    if (Entity.Service(S))
    {
        V.vehicleFlags |= sa::VehicleFlag::kAudioChangingGear;
    }
    else
    {
        V.vehicleFlags &= ~sa::VehicleFlag::kAudioChangingGear;
    }
}

void FSaAudio::RemoveVehicle(const void* Key)
{
    TrafficKeys.Remove(Key);
    TrafficHornCounters.Remove(Key);
    if (TUniquePtr<sa::AudioVehicleEntity>* Entity = Vehicles.Find(Key))
    {
        (*Entity)->Terminate();
        Vehicles.Remove(Key);
    }
}

void FSaAudio::VehicleAudioEvent(const void* Key, int32 Event)
{
    if (!Engine.Initialised() || Event == 0)
    {
        return;
    }
    TUniquePtr<sa::AudioVehicleEntity>* Entity = Vehicles.Find(Key);
    if (!Entity)
    {
        if (!bLoggedVehicleEvent)
        {
            bLoggedVehicleEvent = true;
            UE_LOG(LogSaAudio, Warning, TEXT("Audio: vehicle event 0x%x for a vehicle without its audio entity; no sound."), Event);
        }
        return;
    }
    const int32 Sounds = (*Entity)->AddAudioEvent(Event);
    UE_LOG(LogSaAudio, Display, TEXT("Audio: vehicle event 0x%x (%s): %d sounds."), Event,
        Event < sa::audio_event::kCarBonnetClose ? TEXT("door opens") : TEXT("door closes"), Sounds);
}

int32 FSaAudio::CollisionAudio(const sa::AudioCollisionReport& Report)
{
    if (!Engine.Initialised())
    {
        return 0;
    }
    sa::AudioCollisionEntity& Collision = Engine.Collision();
    const uint32 Before = Collision.RequestedSounds();
    Collision.Report(Report);
    const int32 Sounds = static_cast<int32>(Collision.RequestedSounds() - Before);
    ++CollisionReports;
    CollisionSounds += Sounds;
    if (Sounds > 0 && CollisionLogged < 60)
    {
        ++CollisionLogged;
        const auto Kind = [](std::uint8_t Type)
        {
            return Type == 1 ? TEXT("building") : Type == 2 ? TEXT("vehicle") : Type == 3 ? TEXT("ped") : TEXT("object");
        };
        UE_LOG(LogSaAudio, Display,
            TEXT("Audio: collision %s (model %d) with %s (model %d), surfaces %d/%d, impulse %.4f: %d sounds at %.1f, %.1f, %.1f; %d in the list (reports %d, sounds %d)."),
            Kind(Report.a.type), Report.a.modelId, Kind(Report.b.type), Report.b.modelId, Report.surfaceA, Report.surfaceB,
            Report.impulse, Sounds, Report.position.x, Report.position.y, Report.position.z, Collision.State().numActive,
            CollisionReports, CollisionSounds);
    }
    return Sounds;
}

void FSaAudio::VehiclePedHitAudio(const void* Key, int32 ModelId, const sa::Vector3& Position, int32 Event)
{
    if (!Engine.Initialised() || Event == 0)
    {
        return;
    }
    const TCHAR* Name = Event == sa::audio_event::kPedCrunch ? TEXT("ped crunch")
        : Event == sa::audio_event::kPedKnockDown ? TEXT("ped knock-down")
        : Event == sa::audio_event::kPedBounce ? TEXT("ped bounce") : TEXT("ped hit");
    int32 Sounds;
    const TCHAR* Whose;
    if (TUniquePtr<sa::AudioVehicleEntity>* Entity = Vehicles.Find(Key))
    {
        Sounds = (*Entity)->AddAudioEvent(Event);
        Whose = TEXT("player's");
    }
    else
    {
        TUniquePtr<FOtherVehicle>& Other = OtherVehicles.FindOrAdd(Key);
        if (!Other || Other->ModelId != ModelId)
        {
            if (Other)
            {
                Other->Entity.Terminate();
            }
            Other = MakeUnique<FOtherVehicle>();
            Other->Entity.Initialise(Engine, ModelId);
            Other->ModelId = ModelId;
        }
        Other->LastEventMs = Engine.Clock().timeMs;
        Sounds = Other->Entity.AddAudioEvent(Event, Position);
        Whose = TEXT("traffic");
    }
    UE_LOG(LogSaAudio, Display, TEXT("Audio: %s vehicle (model %d) event 0x%x (%s): %d sounds at %.2f, %.2f, %.2f."), Whose,
        ModelId, Event, Name, Sounds, Position.x, Position.y, Position.z);
}

void FSaAudio::PedAudioEvent(int32 PedId, const sa::Vector3& Position, int32 Event)
{
    if (!Engine.Initialised() || Event == 0)
    {
        return;
    }
    TUniquePtr<FOtherPed>& Ped = OtherPeds.FindOrAdd(PedId);
    if (!Ped)
    {
        Ped = MakeUnique<FOtherPed>();
        Ped->Entity.Initialise(Engine, Ped.Get());
    }
    Ped->State.position = Position;
    Ped->LastUpdateMs = Engine.Clock().timeMs;
    Ped->Entity.AddAudioEvent(Event, 0.f, 1.f);
    UE_LOG(LogSaAudio, Display, TEXT("Audio: ped %d event 0x%x (jacked): %d sounds, %d bank loads, at %.2f, %.2f, %.2f."),
        PedId, Event, Ped->Entity.LastJackedSounds(), Ped->Entity.LastJackedLoads(), Position.x, Position.y, Position.z);
}

void FSaAudio::UpdatePedAudio(int32 PedId, const sa::Vector3& Position)
{
    SA_SYSTEM_SCOPE(Audio);
    if (TUniquePtr<FOtherPed>* Ped = OtherPeds.Find(PedId))
    {
        (*Ped)->State.position = Position;
        (*Ped)->LastUpdateMs = Engine.Clock().timeMs;
    }
}

bool FSaAudio::PedWeaponAudio(int32 PedId, const sa::Vector3& Position, std::int32_t WeaponType, std::int32_t Event,
    FString* Detail)
{
    SA_SYSTEM_SCOPE(Audio);
    // CAEPedWeaponAudioEntity::AddAudioEvent (0x4E69F0) of the ped's own entity, as
    // PlayerWeaponAudio does for the player's.
    if (!Engine.Initialised() || WeaponType == 0)
    {
        return false;
    }
    TUniquePtr<FOtherPed>& Ped = OtherPeds.FindOrAdd(PedId);
    if (!Ped)
    {
        Ped = MakeUnique<FOtherPed>();
        Ped->Entity.Initialise(Engine, Ped.Get());
    }
    if (!Ped->bWeaponInitialised)
    {
        Ped->Weapon.Initialise(Engine); // CAEPedWeaponAudioEntity::Initialise (0x503450)
        Ped->bWeaponInitialised = true;
    }
    Ped->State.position = Position;
    Ped->LastUpdateMs = Engine.Clock().timeMs;
    if (Event == sa::audio_event::kWeaponFire)
    {
        Ped->Weapon.WeaponFire(WeaponType, Ped.Get(), Event);
        return true;
    }
    if (Event != sa::audio_event::kWeaponReloadA && Event != sa::audio_event::kWeaponReloadB)
    {
        return false;
    }
    const sa::AudioWeaponReloadPlan Plan = Ped->Weapon.WeaponReload(WeaponType, Ped.Get(), Event);
    if (Detail)
    {
        *Detail = Plan.action == sa::AudioWeaponReloadAction::Play
            ? FString::Printf(TEXT("bank slot %d sound %d"), Plan.bankSlot, Plan.soundId)
            : Plan.action == sa::AudioWeaponReloadAction::LoadBank ? FString(TEXT("the weapon bank is being loaded"))
            : FString(TEXT("the weapon has none"));
    }
    return Plan.action == sa::AudioWeaponReloadAction::Play;
}

bool FSaAudio::AddPedSpeech(int32 PedId, sa::AudioPedVoice& Voice, int32 PedType, const sa::Vector3& Position)
{
    if (!Engine.Initialised())
    {
        return false;
    }
    RemovePedSpeech(PedId);
    TUniquePtr<FPedSpeech> Speech = MakeUnique<FPedSpeech>();
    Speech->Source.State.position = Position;
    Speech->Source.State.alive = true;
    Speech->Source.State.isFocusPlayer = false;
    Speech->Source.State.inPlayerVehicle = false;
    if (!Speech->Entity.InitialiseForModel(Engine, &Speech->Source, Voice, PedType))
    {
        return false;
    }
    PedSpeeches.Add(PedId, MoveTemp(Speech));
    return true;
}

void FSaAudio::PedSpeechState(int32 PedId, const sa::Vector3& Position, bool Alive)
{
    SA_SYSTEM_SCOPE(Audio);
    if (TUniquePtr<FPedSpeech>* Speech = PedSpeeches.Find(PedId))
    {
        (*Speech)->Source.State.position = Position;
        (*Speech)->Source.State.alive = Alive;
    }
}

std::int16_t FSaAudio::PedSay(int32 PedId, std::int16_t Context, uint32 DelayMs, float Probability)
{
    TUniquePtr<FPedSpeech>* Speech = PedSpeeches.Find(PedId);
    if (!Speech || !Engine.Initialised())
    {
        return -1;
    }
    const std::int16_t Said = (*Speech)->Entity.Say(Context, DelayMs, Probability);
    if (Said >= 0)
    {
        ++PedLines;
        if (bLog)
        {
            UE_LOG(LogSaAudio, Display, TEXT("Audio: ped %d (type %d voice %d) says context 0x%X (bank %d sound %d)."),
                PedId, (*Speech)->Entity.PedAudioType(), (*Speech)->Entity.Voice(), Context, (*Speech)->Entity.BankId(),
                (*Speech)->Entity.SoundId());
        }
    }
    return Said;
}

void FSaAudio::MovePedSpeech(int32 FromId, int32 ToId)
{
    TUniquePtr<FPedSpeech> Speech;
    if (FromId != ToId && PedSpeeches.RemoveAndCopyValue(FromId, Speech) && Speech)
    {
        RemovePedSpeech(ToId);
        PedSpeeches.Add(ToId, MoveTemp(Speech));
    }
}

bool FSaAudio::PedFemaleForAudio(int32 PedId) const
{
    const TUniquePtr<FPedSpeech>* Speech = PedSpeeches.Find(PedId);
    return Speech && *Speech && (*Speech)->Entity.IsPedFemaleForAudio();
}

std::int16_t FSaAudio::PlayerSay(std::int16_t Context, uint32 DelayMs, float Probability)
{
    if (!Engine.Initialised())
    {
        return -1;
    }
    const std::int16_t Said = PlayerSpeech.Say(Context, DelayMs, Probability);
    if (Said >= 0 && bLog)
    {
        UE_LOG(LogSaAudio, Display, TEXT("Audio: CJ says context 0x%X (bank %d sound %d)."), Context,
            PlayerSpeech.BankId(), PlayerSpeech.SoundId());
    }
    return Said;
}

void FSaAudio::RemovePedSpeech(int32 PedId)
{
    TUniquePtr<FPedSpeech> Speech;
    if (PedSpeeches.RemoveAndCopyValue(PedId, Speech) && Speech)
    {
        Speech->Entity.Terminate();
    }
}

void FSaAudio::ExplosionAudio(const sa::Vector3& Position, float Volume)
{
    if (!Engine.Initialised())
    {
        return;
    }
    const sa::AudioEventPlan Plan = Engine.Explosion().AddAudioEvent(sa::audio_event::kExplosion, Position, Volume);
    UE_LOG(LogSaAudio, Display, TEXT("Audio: explosion at %.2f, %.2f, %.2f, volume %.0f: %d sounds%s."),
        Position.x, Position.y, Position.z, Volume, static_cast<int32>(Plan.sounds.size()),
        Plan.loads.empty() ? TEXT("") : TEXT(", the explosion bank is loading"));
}

FString FSaAudio::CarText() const
{
    FString Text;
    for (const auto& Pair : Vehicles)
    {
        if (TrafficKeys.Contains(Pair.Key))
        {
            continue;
        }
        Text += FString::Printf(TEXT(", car state %d gear %d"), static_cast<int32>(Pair.Value->State()),
            static_cast<int32>(Pair.Value->AuGear()));
    }
    TrafficText(Text);
    return Text;
}

void FSaAudio::PlayerTaskAudio(std::int32_t PedEvent, std::int32_t TaskSaid, std::int32_t DamageSaid)
{
    if (!Engine.Initialised())
    {
        return;
    }
    if (PedEvent != 0)
    {
        PlayerAudio.AddAudioEvent(PedEvent, 0.f, 1.f);
        if (PedEvent == 0x77 && bLog)
        {
            // CTaskComplexDie::SayDeathSample's AE_PED_CRUNCH of a fall death (0x630100).
            UE_LOG(LogSaAudio, Display, TEXT("Audio: CJ death crunch, %d sounds."), PlayerAudio.LastCrunchSounds());
        }
    }
    for (const std::int32_t Context : {TaskSaid, DamageSaid})
    {
        if (Context >= 0 && PlayerSpeech.Say(static_cast<std::int16_t>(Context)) >= 0 && bLog)
        {
            UE_LOG(LogSaAudio, Display, TEXT("Audio: CJ says context 0x%X (bank %d sound %d)."), Context,
                PlayerSpeech.BankId(), PlayerSpeech.SoundId());
        }
    }
}

bool FSaAudio::PlayerWeaponAudio(std::int32_t WeaponType, std::int32_t Event, FString* Detail)
{
    SA_SYSTEM_SCOPE(Audio);
    // CAEPedWeaponAudioEntity::AddAudioEvent (0x4E69F0): nothing for the unarmed slot; the fire
    // events go to CAEWeaponAudioEntity::WeaponFire and the reload events (0x92, 0x93) to
    // WeaponReload, both with the active weapon's type and the ped. The chainsaw and the
    // stealth kill are not ported.
    if (!Engine.Initialised() || WeaponType == 0)
    {
        return false;
    }
    if (Event == sa::audio_event::kWeaponFire)
    {
        Engine.Weapons().WeaponFire(WeaponType, this, Event);
        return true;
    }
    if (Event != sa::audio_event::kWeaponReloadA && Event != sa::audio_event::kWeaponReloadB)
    {
        return false;
    }
    const sa::AudioWeaponReloadPlan Plan = Engine.Weapons().WeaponReload(WeaponType, this, Event);
    if (Detail)
    {
        *Detail = Plan.action == sa::AudioWeaponReloadAction::Play
            ? FString::Printf(TEXT("bank slot %d sound %d at %.0f dB"), Plan.bankSlot, Plan.soundId,
                Engine.DefaultVolume(Plan.volumeEvent) + Plan.volumeOffset)
            : Plan.action == sa::AudioWeaponReloadAction::LoadBank ? FString(TEXT("the weapon bank is being loaded"))
            : FString(TEXT("the weapon has none"));
    }
    return Plan.action == sa::AudioWeaponReloadAction::Play;
}

void FSaAudio::PlayerWeaponService(bool InVehicle, bool Swimming, std::int32_t WeaponType)
{
    if (!Engine.Initialised())
    {
        return;
    }
    sa::AudioPedWeaponServiceInputs In;
    In.hasPed = true;
    In.inVehicle = InVehicle;
    In.swimming = Swimming;
    In.activeWeaponType = WeaponType;
    const bool Before = Engine.Weapons().AreaState().flameThrowerIdleGasLoop != 0;
    Engine.Weapons().Service(this, In);
    const bool After = Engine.Weapons().AreaState().flameThrowerIdleGasLoop != 0;
    if (Before != After && bLog)
    {
        UE_LOG(LogSaAudio, Display, TEXT("Audio: flamethrower idle gas loop %s."), After ? TEXT("starts") : TEXT("stops"));
    }
}

void FSaAudio::PlayerJetPackOn()
{
    if (!Engine.Initialised())
    {
        return;
    }
    // CTaskSimpleJetPack asks every step; TurnOnJetPack does nothing while the loops play.
    if (PlayerAudio.JetPack().playing)
    {
        return;
    }
    PlayerAudio.TurnOnJetPack();
    JetPackUpdates = 0;
    UE_LOG(LogSaAudio, Display, TEXT("Audio: jetpack on, %d of 3 loops (slot 19 sound 26, slot 5 sound 10, slot 0 sound 0)."),
        PlayerAudio.JetPackSounds());
}

void FSaAudio::PlayerJetPackUpdate(float ThrustFwd, float ThrustAngle)
{
    if (!Engine.Initialised())
    {
        return;
    }
    PlayerAudio.UpdateJetPack(ThrustFwd, ThrustAngle);
    if (bLog && ++JetPackUpdates % 30 == 0)
    {
        const sa::JetPackAudio& J = PlayerAudio.JetPack();
        UE_LOG(LogSaAudio, Display,
            TEXT("Audio: jetpack loops %d, thrust %.2f, volumes %.1f / %.1f / %.1f dB, speeds %.3f / %.3f / %.3f."),
            PlayerAudio.JetPackSounds(), ThrustFwd, J.soundVolume[0], J.soundVolume[1], J.soundVolume[2], J.soundSpeed[0],
            J.soundSpeed[1], J.soundSpeed[2]);
    }
}

void FSaAudio::PlayerJetPackOff()
{
    if (!Engine.Initialised())
    {
        return;
    }
    const bool Was = PlayerAudio.JetPack().playing;
    PlayerAudio.TurnOffJetPack();
    if (Was)
    {
        UE_LOG(LogSaAudio, Display, TEXT("Audio: jetpack off."));
    }
}

void FSaAudio::Weather(bool Thunder, const sa::AudioWeatherInputs& Inputs)
{
    if (!Engine.Initialised())
    {
        return;
    }
    if (Thunder)
    {
        Engine.Weather().Thunder(Inputs);
        if (bLog)
        {
            UE_LOG(LogSaAudio, Display, TEXT("Audio: thunder, lightning duration %u."), Inputs.lightningDuration);
        }
    }
    Engine.Weather().Service(Inputs);
}

void FSaAudio::MenuEvents(const std::vector<std::int32_t>& Events)
{
    for (const std::int32_t Event : Events)
    {
        if (Event == sa::ui::FrontendMenu::kAudioStopRadio)
        {
            Engine.Radio().StopRadio(nullptr, false);
        }
        else if (Event == sa::ui::FrontendMenu::kAudioStartRadio || Event == sa::ui::FrontendMenu::kAudioReset)
        {
            // CAudioEngine::StartRadio on the audio page and CAudioEngine::Reset before a new
            // game: the menu's radio and the engine reset are not ported.
            static TSaPerRun<bool> bLogged;
            if (!bLogged)
            {
                bLogged = true;
                UE_LOG(LogTemp, Display, TEXT("Audio: the menu's radio preview and CAudioEngine::Reset are not ported."));
            }
        }
        else
        {
            Engine.ReportFrontendAudioEvent(Event);
        }
    }
}

void FSaAudio::Tick(const FFrame& Frame)
{
    SA_SYSTEM_SCOPE(Audio);
    for (auto It = OtherPeds.CreateIterator(); It; ++It)
    {
        if (Frame.Clock.timeMs - It.Value()->LastUpdateMs > 5000)
        {
            It.Value()->Weapon.Reset();
            It.Value()->Entity.Terminate();
            It.RemoveCurrent();
        }
    }
    for (auto It = OtherVehicles.CreateIterator(); It; ++It)
    {
        if (Frame.Clock.timeMs - It.Value()->LastEventMs > 5000)
        {
            It.Value()->Entity.Terminate();
            It.RemoveCurrent();
        }
    }
    for (auto It = MeleeSounds.begin(); It != MeleeSounds.end();)
    {
        if (static_cast<int32>(Frame.Clock.timeMs - It->Due) >= 0)
        {
            const bool bPlaying = Engine.Sounds().PlaySound(It->Sound) != nullptr;
            LogMeleeSound(It->Sound, bPlaying, It->bVictimPed);
            It = MeleeSounds.erase(It);
        }
        else
        {
            ++It;
        }
    }

    if (!Engine.Initialised())
    {
        return;
    }
    PedState.position = Frame.PlayerPosition;
    PedState.inTheAir = Frame.PlayerInTheAir;
    PedState.contactSurface = Frame.PlayerSurface;
    SpeechSource.State.position = Frame.PlayerPosition;
    SpeechSource.State.alive = Frame.PlayerAlive;
    SpeechSource.State.isFocusPlayer = Frame.HasPlayer;
    SpeechSource.State.inPlayerVehicle = Frame.PlayerInVehicle;

    sa::AudioFrameInputs In;
    In.clock = Frame.Clock;
    In.cutsceneRunning = Frame.CutsceneRunning;
    // TheCamera's matrix: forward, up from GetVectorsReadyForRW, right = up x forward (pointing left).
    sa::Vector3 Forward = Frame.CameraForward;
    const float Length = std::sqrt(Forward.x * Forward.x + Forward.y * Forward.y + Forward.z * Forward.z);
    if (Length > 0.f)
    {
        Forward = {Forward.x / Length, Forward.y / Length, Forward.z / Length};
    }
    sa::Vector3 Right{Forward.y * 1.f - 0.f, 0.f - Forward.x * 1.f, 0.f}; // forward x (0,0,1): points right
    const float RightLength = std::sqrt(Right.x * Right.x + Right.y * Right.y);
    Right = RightLength > 1e-5f ? sa::Vector3{Right.x / RightLength, Right.y / RightLength, 0.f} : sa::Vector3{1.f, 0.f, 0.f};
    const sa::Vector3 Up{Right.y * Forward.z - Right.z * Forward.y, Right.z * Forward.x - Right.x * Forward.z,
        Right.x * Forward.y - Right.y * Forward.x};
    In.listener.position = Frame.CameraPosition;
    In.listener.forward = Forward;
    In.listener.right = {-Right.x, -Right.y, -Right.z};
    In.listener.up = Up;
    In.listener.hasPlayer = Frame.HasPlayer;
    In.listener.playerPosition = Frame.PlayerPosition;
    // Bug 295: CAEAudioEnvironment::GetPositionRelativeToCamera (0x4D80B0) hears from the camera
    // in every mode, the cinematic ones too; only the first-person modes move it 2 m back.
    sa::SetAudioListenerCameraMode(In.listener, Frame.CameraMode);
    In.listener.justSwitched = Frame.CameraJustSwitched;

    sa::AudioRadioWorld& World = Engine.radioWorld;
    World.gameHours = Frame.GameHours;
    World.gameDays = Frame.GameDays;
    World.nextStationJustUp = Frame.NextStation;
    World.laRiotsActiveHere = Frame.LaRiotsActiveHere;
    World.lastStationJustUp = Frame.LastStation;
    World.stationWheelNotches = Frame.StationWheelNotches;
    World.trackSkipJustDown = Frame.TrackSkip;
    World.gameMonth = Frame.GameMonth;
    if (Frame.Stats)
    {
        World.statValue = [Stats = Frame.Stats](std::uint16_t Id) { return Stats->GetStatValue(Id); };
    }
    else
    {
        World.statValue = nullptr;
    }
    if (bTestRadio)
    {
        World.playerVehicle = &TestCar;
    }
    if (bTestRadio && !Engine.Radio().IsRadioOn() && TestCar.radioStation != sa::radio::kOff && !Frame.Clock.paused)
    {
        // CAEVehicleAudioEntity::JustGotInVehicleAsDriver starts the radio of the car.
        Engine.Radio().StartRadio(TestCar);
    }

    // What AddSayEvent reads: the camera, the radio vehicle (s_pVehicleAudioSettingsForRadio) and
    // CWeather::UnderWaterness. No widescreen, logo or streaming load in the port.
    sa::AudioSpeechWorld& Speech = Engine.Speech().world;
    Speech.cameraPosition = Frame.CameraPosition;
    Speech.vehicleRadioSettings = World.playerVehicle != nullptr;
    Speech.underWaterness = Frame.UnderWaterness;

    const double Start = FPlatformTime::Seconds();
    Engine.Service(In);
    ServiceSeconds += FPlatformTime::Seconds() - Start;
    ++ServiceFrames;

    // One line whenever the radio changes station, track or mode, for unattended checks.
    const sa::AudioRadioTrackManager& Radio = Engine.Radio();
    const sa::AudioRadioTrackManager::Settings& Active = Radio.Active();
    const int32 Station = Active.stationId;
    const int32 Track = Active.currTrackId;
    const int32 Mode = static_cast<int32>(Radio.CurrentMode());
    if (Station != LoggedRadioStation || Track != LoggedRadioTrack || Mode != LoggedRadioMode)
    {
        LoggedRadioStation = Station;
        LoggedRadioTrack = Track;
        LoggedRadioMode = Mode;
        UE_LOG(LogSaAudio, Display,
            TEXT("Radio: station %d (%hs), mode %d, track %d (type %d), next %d, position %d ms of %d, requested %d, in a car %d."),
            Station, sa::AudioRadioTrackManager::GetRadioStationNameKey(static_cast<std::int8_t>(Station)).c_str(), Mode,
            Track, static_cast<int32>(Active.currTrackType), Active.trackQueue[1], Active.playTime, Active.trackLengthMs,
            static_cast<int32>(Radio.Requested().stationId), World.playerVehicle ? 1 : 0);
    }
}

void FSaAudio::Pump(float DeltaSeconds)
{
    SA_SYSTEM_SCOPE(Audio);
    if (!Engine.Initialised())
    {
        return;
    }
    PullWav(DeltaSeconds);
    LogSeconds += DeltaSeconds;
    if (bLog && (Output || Wav) && LogSeconds >= 1.0)
    {
        const int32 Frames = FMath::Max(Output ? Output->MixedFrames.exchange(0) : std::exchange(WavWindowFrames, 0), 1);
        const float Rms = std::sqrt((Output ? Output->SumSquares.exchange(0.f) : std::exchange(WavSquares, 0.0)) / (2.f * Frames));
        const float Peak = Output ? Output->PeakLevel.exchange(0.f) : std::exchange(WavPeak, 0.f);
        const double Mix = Output ? Output->MixSeconds.exchange(0.0) : std::exchange(WavMixSeconds, 0.0);
        const auto Db = [](float V) { return V > 1e-6f ? 20.f * std::log10(V) : -120.f; };
        const sa::AudioRadioTrackManager& Radio = Engine.Radio();
        UE_LOG(LogSaAudio, Display,
            TEXT("Audio: rms %.1f dBFS peak %.1f dBFS, sounds %d physical %d channels %d, radio mode %d station %d track %d next %d, rain %.1f dB, service %.3f ms/frame, mix %.2f%% of a core%s"),
            Db(Rms), Db(Peak), Engine.Sounds().ActiveSounds(), Engine.Sounds().PhysicalSounds(),
            Engine.Hardware().PlayingStaticChannels(), static_cast<int32>(Radio.CurrentMode()),
            static_cast<int32>(Radio.Active().stationId), Engine.Hardware().GetPlayingTrackID(), Radio.Active().trackQueue[1],
            Engine.Weather().RainVolume(),
            ServiceFrames ? ServiceSeconds * 1000.0 / ServiceFrames : 0.0, Mix / LogSeconds * 100.0, *CarText());
        LogSeconds = 0;
        ServiceSeconds = 0;
        ServiceFrames = 0;
    }
}

void FSaAudio::PlayerMeleeAudio(int32 Weapon, int32 Event, float Volume, float, bool VictimPed, int32 Surface, int32 Delay)
{
    if (!Engine.Initialised() || !Engine.EnsureSoundBankIsLoaded(143, 5))
    {
        return;
    }
    const auto RandomRange = [this](int32 A, int32 B) { return sa::AudioRandomInt(Engine.Random(), A, B); };
    for (auto& Sound : sa::FightSounds(Weapon, Event, VictimPed, Surface, Volume, Engine.DefaultVolume(Event), RandomRange))
    {
        Sound.entity = &PlayerAudio;
        Sound.position = PedState.position;
        Sound.registerWith = this;
        if (Delay > 0)
        {
            MeleeSounds.push_back({Engine.Clock().timeMs + static_cast<uint32>(Delay), Sound, VictimPed});
        }
        else
        {
            const bool bPlaying = Engine.Sounds().PlaySound(Sound) != nullptr;
            LogMeleeSound(Sound, bPlaying, VictimPed);
        }
    }
}

void FSaAudio::LogMeleeSound(const sa::AudioPlayParams& Sound, bool bPlaying, bool bVictimPed) const
{
    // -SaAudioLog: every melee sound handed to the sound manager (bug 268: the ground kick, event
    // 0x40, is sound 82 of bank slot 5 at -6 dB on a ped, CAEPedAudioEntity::HandlePedHit 0x4E1F77).
    if (bLog)
    {
        UE_LOG(LogSaAudio, Display, TEXT("Audio: melee event 0x%X on %s, slot %d sound %d, volume %.1f dB: %s."), Sound.event,
            bVictimPed ? TEXT("a ped") : TEXT("an entity"), Sound.bankSlot, Sound.soundId, Sound.volume,
            bPlaying ? TEXT("playing") : TEXT("refused by the sound manager"));
    }
}
