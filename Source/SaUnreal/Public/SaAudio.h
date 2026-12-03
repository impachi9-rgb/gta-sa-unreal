#pragma once

#include "CoreMinimal.h"
#include "Components/SynthComponent.h"

#include "AudioEngine.h"
#include "AudioEntities.h"
#include "AudioVehiclePedHit.h"
#include "AnimBlendClump.h"
#include "FrontendMenu.h"
#include "MenuSettings.h"
#include "PlayerControl.h"
#include "VehiclePhysics.h"
#include "HandlingData.h"
#include "SurfaceInfos.h"
#include "Stats.h"

#include <atomic>
#include <memory>

#include "SaAudio.generated.h"

// The game's mixed output as an Unreal synth source: the audio render thread pulls the software
// DirectSound channels of sa::AudioHardware at the device rate.
UCLASS()
class SAUNREAL_API USaAudioOutput : public USynthComponent
{
    GENERATED_BODY()

public:
    USaAudioOutput(const FObjectInitializer& ObjectInitializer);
    sa::AudioEngine* Engine{};
    // Per-second output levels for the listening log (render thread writes, game thread reads).
    std::atomic<float> PeakLevel{0.f};
    std::atomic<float> SumSquares{0.f};
    std::atomic<int32> MixedFrames{0};
    std::atomic<int32> SampleRate{48000};
    std::atomic<double> MixSeconds{0.0};

protected:
    bool Init(int32& InSampleRate) override;
    int32 OnGenerateAudio(float* OutAudio, int32 NumSamples) override;
};

// CAudioEngine on the host: reads the player's AUDIO folder, owns the output component and feeds
// the engine the camera, clock, menu settings and the player's footsteps each frame.
class SAUNREAL_API FSaAudio : public sa::AudioPedSource
{
public:
    struct FFrame
    {
        sa::AudioClock Clock;
        sa::Vector3 CameraPosition;
        sa::Vector3 CameraForward{0.f, 1.f, 0.f};
        int16 CameraMode{-1};       // TheCamera.Cams[ActiveCam].m_nMode (eCamMode); -1: none
        bool CameraJustSwitched{};  // TheCamera.m_bJust_Switched: a cut, no Doppler this frame
        bool HasPlayer{};
        sa::Vector3 PlayerPosition;
        bool PlayerInTheAir{};
        bool PlayerAlive{true};
        bool NextStation{}, LastStation{};
        int32 StationWheelNotches{}; // bug 274: the frame's wheel notches on the station buttons, next positive
        bool TrackSkip{}; // CPad::IsRadioTrackSkipPressed (0x4E7F20): user tracks skip key just down
        bool LaRiotsActiveHere{}; // CGameLogic::LaRiotsActiveHere (DJ banter)
        bool PlayerInVehicle{};
        float UnderWaterness{};
        uint8 PlayerSurface{};
        uint8 GameHours{}, GameDays{}, GameMonth{1};
        const sa::Stats* Stats{}; // CStats for CheckForMissionStatsChanges (special DJ banter)
        bool CutsceneRunning{}; // CCutsceneMgr::ms_running
    };

    // GameDir: the player's GTA San Andreas folder (read only); ContentRoot: the converted content,
    // for data/surfaud.dat (the footstep surface classes).
    bool Initialise(AActor* Owner, const FString& GameDir, const FString& ContentRoot, sa::CrtRandom& Random);
    void Shutdown();
    // WinMain's state 8 (0x748CF1): CAudioEngine::StartLoadingTune before the game's
    // initialisation, ServiceLoadingTune from each loading screen frame that passes a volume,
    // InitialisePostLoading after it (the tune stops; the resident banks). A game started
    // without the front end calls only InitialisePostLoading.
    void StartLoadingTune();
    void ServiceLoadingTune(float Volume);
    void InitialisePostLoading();
    void ApplySettings(const sa::MenuSettings& Settings);
    // The user tracks a scan listed (CAEUserRadioTrackManager::Initialise); Initialise calls it.
    void InitialiseUserTracks();
    // CPed::PlayFootSteps for the player after the clump update.
    void PlayerFootsteps(const sa::AnimBlendClump& Clump, sa::PedMoveState MoveState, bool Standing, bool PlayerSneak,
        bool Ducking = false);
    // CPed::PlayFootSteps' choice of a landing foot for any ped's clump (54 left, 55 right, 0 none),
    // which CPed::DoFootLanded's footprints follow too; PlayFootstep sends its sound to the player.
    static sa::AudioFootstep Footstep(const sa::AnimBlendClump& Clump, sa::PedMoveState MoveState, bool Standing,
        bool PlayerSneak, bool Ducking);
    void PlayFootstep(const sa::AudioFootstep& Step);
    void MenuEvents(const std::vector<std::int32_t>& Events);
    // The end of CWeather::Update: thunder, then CAEWeatherAudioEntity::Service.
    void Weather(bool Thunder, const sa::AudioWeatherInputs& Inputs);
    // The step's player task audio: a CAEPedAudioEntity event (0 none), then the CPed::Say
    // contexts of the tasks and of the damage response (-1 none), in the order the step made them.
    void PlayerTaskAudio(std::int32_t PedEvent, std::int32_t TaskSaid, std::int32_t DamageSaid);
    // CAEPedWeaponAudioEntity::AddAudioEvent of the player's ped for an event of CWeapon::Fire or
    // CWeapon::Update (0x91 fire, 0x92 / 0x93 reload). Returns whether a sound was requested;
    // Detail receives what a reload event did (the sound and its volume, or why there is none).
    void PlayerMeleeAudio(int32 Weapon,int32 Event,float Volume,float Speed,bool VictimPed,int32 Surface,int32 Delay);
    bool PlayerWeaponAudio(std::int32_t WeaponType, std::int32_t Event, FString* Detail = nullptr);
    // CAEPedWeaponAudioEntity::Service of the player's ped (CPed::ProcessControl, 0x5E9524): the
    // flamethrower's idle gas loop while it is held on foot and not swimming.
    void PlayerWeaponService(bool InVehicle, bool Swimming, std::int32_t WeaponType);
    // CJ's CAEPedAudioEntity jetpack loops (CTaskSimpleJetPack's requests, docs/notes/jetpack.ru.md):
    // TurnOnJetPack, UpdateJetPack (every step in flight) and TurnOffJetPack.
    void PlayerJetPackOn();
    void PlayerJetPackUpdate(float ThrustFwd, float ThrustAngle);
    void PlayerJetPackOff();
    // CAEVehicleAudioEntity::Service for a vehicle after its physics step; sets or clears
    // vehicleFlags.bAudioChangingGear as the audio decides.
    void Vehicle(const void* Key, sa::VehiclePhysicsState& Vehicle, const sa::Transmission& Gears, bool PlayerDriver,
        const sa::VehiclePadInput& Pad, bool Horn);
    void RemoveVehicle(const void* Key);
    // CAEVehicleAudioEntity::Service of a vehicle no driver steps (a parked script car, the car
    // the player left for another) that already has an entity: no player in it, the exe's
    // status (4 abandoned, 5 wrecked) from the host (bug 270).
    void ParkedVehicle(const void* Key, sa::VehiclePhysicsState& Vehicle, const sa::Transmission& Gears, std::uint8_t Status);
    // The vehicle audio entities alive, and how many of them are the traffic's (bug 270's log).
    void VehicleEntityCounts(int32& Total, int32& Traffic) const { Total = Vehicles.Num(); Traffic = TrafficKeys.Num(); }
    // Entities whose vehicle IsLive does not know: a sound without a vehicle (bug 270).
    int32 OrphanVehicleEntities(TFunctionRef<bool(const void*)> IsLive) const
    {
        int32 Orphans = 0;
        for (const auto& Pair : Vehicles)
        {
            Orphans += IsLive(Pair.Key) ? 0 : 1;
        }
        return Orphans;
    }
    // CAEVehicleAudioEntity::Service of a traffic vehicle at the start of its CAutomobile::
    // ProcessControl (0x6B18F1): the dummy engine and the horn its AI counter plays. Status is
    // m_nStatus (2 on rails, 3 under physics, 4 abandoned, 5 wrecked); AutopilotSpeed is
    // CAutoPilot::m_speed, the speed of a car on rails. Returns whether the horn sounds.
    bool TrafficVehicle(const void* Key, sa::VehiclePhysicsState& Vehicle, const sa::Transmission& Gears,
        std::uint8_t Status, float AutopilotSpeed, sa::VehicleHorn& Horn);
    // CAEVehicleAudioEntity::AddAudioEvent of a vehicle that has its audio entity (Vehicle was
    // called for it): the door sounds of CAutomobile::OpenDoor.
    void VehicleAudioEvent(const void* Key, int32 Event);
    // CAEVehicleAudioEntity::AddAudioEvent of the vehicle that hit a ped (CPed::KillPedWithCar:
    // 0x77 crunch, 0x79 knock-down, 0x7A bounce). A vehicle without its audio entity (the traffic)
    // gets one for these events alone, which lives 5 s after its last event.
    void VehiclePedHitAudio(const void* Key, int32 ModelId, const sa::Vector3& Position, int32 Event);
    // CAudioEngine::ReportCollision (CAECollisionAudioEntity::ReportCollision, 0x4DBA10) of a
    // contact the physics reported (AudioCollision.h). Returns the sounds it requested.
    int32 CollisionAudio(const sa::AudioCollisionReport& Report);
    void SetCollisionModels(const sa::AudioCollisionModels& Models) { Engine.Collision().models = Models; }
    // CAEPedAudioEntity::AddAudioEvent of a ped other than the player (a ped pulled out of a car):
    // its entity lives while the host updates its position and 5 s after the last update.
    void PedAudioEvent(int32 PedId, const sa::Vector3& Position, int32 Event);
    void UpdatePedAudio(int32 PedId, const sa::Vector3& Position);
    // CAEPedWeaponAudioEntity::AddAudioEvent of a ped other than the player for an event of
    // CWeapon::Fire or Update (0x91 fire, 0x92 / 0x93 reload), at the ped's position: the
    // entity lives with the ped's other audio (5 s after the last update). Returns whether a
    // sound was requested; Detail as PlayerWeaponAudio's.
    bool PedWeaponAudio(int32 PedId, const sa::Vector3& Position, std::int32_t WeaponType, std::int32_t Event,
        FString* Detail = nullptr);
    // The CAEPedSpeechAudioEntity of a ped other than the player (docs/notes/ped-appear.ru.md):
    // AddPedSpeech is CPed's Initialise (0x4E68D0) with the model's next voice; PedSpeechState
    // keeps its position each step; PedSay is CPed::Say (0x5EFFE0); RemovePedSpeech its Terminate.
    bool AddPedSpeech(int32 PedId, sa::AudioPedVoice& Voice, int32 PedType, const sa::Vector3& Position);
    void PedSpeechState(int32 PedId, const sa::Vector3& Position, bool Alive);
    std::int16_t PedSay(int32 PedId, std::int16_t Context, uint32 DelayMs = 0, float Probability = 1.f);
    void RemovePedSpeech(int32 PedId);
    // The same CPed under a new host id (a traffic occupant pulled out of its car keeps its voice).
    void MovePedSpeech(int32 FromId, int32 ToId);
    bool HasPedSpeech(int32 PedId) const { return PedSpeeches.Contains(PedId); }
    // CAEPedSpeechAudioEntity::IsPedFemaleForAudio (0x4E4150) of a ped's speech; false without one.
    bool PedFemaleForAudio(int32 PedId) const;
    // CPed::Say (0x5EFFE0) of the player: CJ's voice follows his mood (AudioSpeech.h).
    std::int16_t PlayerSay(std::int16_t Context, uint32 DelayMs = 0, float Probability = 1.f);
    int32 PedSpeechCount() const { return PedSpeeches.Num(); }
    int32 PedLinesSaid() const { return PedLines; }
    // CAudioEngine's m_ExplosionAudioEntity.AddAudioEvent(AE_EXPLOSION, position, volume) of CExplosion::AddExplosion.
    void ExplosionAudio(const sa::Vector3& Position, float Volume);
    FString CarText() const;
    // The traffic's audio entities: engine states, missing bank slots and horns.
    FString TrafficAudioText() const
    {
        FString Text;
        TrafficText(Text);
        return Text;
    }
    // CAudioEngine::Service: once per game step (or per interface tick while paused).
    void Tick(const FFrame& Frame);
    // Per host frame: the WAV capture pulls the mix in real time and the listening log reports.
    void Pump(float DeltaSeconds);
    bool Initialised() const { return Engine.Initialised(); }
    sa::AudioEngine& Core() { return Engine; }
    ~FSaAudio() override;

    sa::AudioPedState AudioState() const override { return PedState; }

private:
    sa::AudioEngine Engine;
    std::unique_ptr<sa::AudioFileSystem> Files; // FSaAudioFiles (SaAudio.cpp)
    sa::AudioPedEntity PlayerAudio;
    int32 JetPackUpdates{};
    struct FMeleeSound
    {
        uint32 Due{};
        sa::AudioPlayParams Sound;
        bool bVictimPed{};
    };
    std::vector<FMeleeSound> MeleeSounds;
    void LogMeleeSound(const sa::AudioPlayParams& Sound, bool bPlaying, bool bVictimPed) const;
    // CJ's CAEPedSpeechAudioEntity and the ped state it reads.
    struct FSpeechSource final : sa::AudioSpeechSource
    {
        sa::AudioSpeechPedState State;
        sa::AudioSpeechPedState SpeechState() const override { return State; }
    };
    FSpeechSource SpeechSource;
    sa::AudioPedSpeechEntity PlayerSpeech;
    void FillSkidAndDamage(sa::AudioVehicleState& S, const sa::VehiclePhysicsState& V, const sa::Transmission& Gears) const;
    sa::SurfaceInfos Surfaces;
    sa::AudioPedState PedState;
    USaAudioOutput* Output{};
    bool bLog{};
    bool bPostLoadingDone{};
    double LogSeconds{};
    double ServiceSeconds{};
    int32 ServiceFrames{};
    TMap<const void*, TUniquePtr<sa::AudioVehicleEntity>> Vehicles;
    // The vehicles TrafficVehicle serves (until Vehicle serves one, as for a taken car).
    TSet<const void*> TrafficKeys;
    int32 TrafficHornsStarted{}, TrafficHornsLogged{};
    // Each traffic car's horn counter at its last service: a honk starts when the counter reaches
    // 44 (the pattern's first call), which ReduceHornCounter does in the step that started it.
    TMap<const void*, uint32> TrafficHornCounters;
    void TrafficText(FString& Text) const;
    // The CAEPedAudioEntity of peds other than the player and the position it reads.
    struct FOtherPed final : sa::AudioPedSource
    {
        sa::AudioPedState State;
        sa::AudioPedEntity Entity;
        // Its CAEPedWeaponAudioEntity (CPed +0x394): the gun sounds of a script ped (bug 319).
        sa::AudioWeaponEntity Weapon;
        bool bWeaponInitialised{};
        uint32 LastUpdateMs{};
        sa::AudioPedState AudioState() const override { return State; }
    };
    TMap<int32, TUniquePtr<FOtherPed>> OtherPeds;
    // The speech of peds other than the player; the slots point at the entity, so it stays put.
    struct FPedSpeech
    {
        FSpeechSource Source;
        sa::AudioPedSpeechEntity Entity;
    };
    TMap<int32, TUniquePtr<FPedSpeech>> PedSpeeches;
    int32 PedLines{};
    struct FOtherVehicle
    {
        sa::AudioVehiclePedHitEntity Entity;
        int32 ModelId{-1};
        uint32 LastEventMs{};
    };
    TMap<const void*, TUniquePtr<FOtherVehicle>> OtherVehicles;
    bool bLoggedVehicleEvent{};
    int32 CollisionReports{}, CollisionSounds{}, CollisionLogged{};
    // The bicycle sounds already logged: rolling, freewheel tick, chain clang, bell.
    bool bLoggedBicycle[4]{};
    bool bLoggedEngineDamage[2]{};
    bool bLoggedSkid{};
    void LogBicycle(const sa::AudioVehicleEntity& Entity, int32 ModelId);
    // -SaAudioWav=<file>: the mix written to a file instead of the device.
    void PullWav(float DeltaSeconds);
    void FinishWav();
    TUniquePtr<FArchive> Wav;
    // No audio device (-nosound, unattended checks): the game thread pulls the mix at real time
    // and drops it, so the sounds' play positions advance as they would on a device (a mission
    // waiting for HAS_MISSION_AUDIO_FINISHED goes on).
    bool bPullWithoutDevice{};
    uint32 WavFrames{};
    int32 WavWindowFrames{};
    double WavDebt{}, WavSquares{}, WavMixSeconds{};
    float WavPeak{};
    sa::AudioVehicleRadioSettings TestCar;
    bool bTestRadio{};
    int32 LoggedSfx{-1}, LoggedRadio{-1};
    bool bUserTrackIndexRestored{};
    // The radio's station, playing track and mode last written to the log (one line per change).
    int32 LoggedRadioStation{-100}, LoggedRadioTrack{-100}, LoggedRadioMode{-100};
};
