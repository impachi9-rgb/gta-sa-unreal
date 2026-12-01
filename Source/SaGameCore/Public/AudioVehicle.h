#pragma once

#include "AudioBicycle.h"
#include "AudioEntities.h"
#include "AudioRadio.h"
#include "AudioSoundManager.h"
#include "AudioVehicleSkid.h"
#include "SaCoreExport.h"
#include "VehicleHorn.h"

#include <array>
#include <cstdint>
#include <functional>

namespace sa {

class AudioEngine;

// One row (0x24 bytes) of the executable's per-model vehicle sound table at 0x860AF0, models
// 400..611, read from the player's executable at start-up.
struct AudioVehicleSettings {
    std::int8_t type{10};        // +0x00 sound type: 0 car, 1 motorcycle, 2 bicycle, 3 boat, ..., 10 none
    std::int16_t playerBank{-1}; // +0x02 the bank the player's engine plays from (slot 40)
    std::int16_t dummyBank{-1};  // +0x04 the bank of the shared engine loops (slots 7..16)
    std::int8_t bassSetting{};   // +0x06
    float bassFactor{};          // +0x08
    float enginePitch{1.f};      // +0x0C
    std::int8_t hornType{};      // +0x10 0 the bicycle bell, 1..9 a horn sound
    float hornPitch{1.f};        // +0x14
    std::int8_t doorType{};      // +0x18
    std::int8_t radioStation{radio::kOff}; // +0x1A
    std::int8_t radioType{-1};   // +0x1B
    std::int8_t typeForName{};   // +0x1C
    float engineVolumeOffset{};  // +0x20 added to every engine and horn volume
};
SA_CORE_API AudioVehicleSettings GetVehicleAudioSettings(std::int32_t modelId);

// The traffic engine: what CAEVehicleAudioEntity keeps for ProcessDummyVehicleEngine (0x501480)
// and ProcessDummyStateTransition (0x4FCA10).
struct AudioDummyEngine {
    std::uint8_t state{};      // entity +0xA9: 0 off, 1 idling, 2 revving, 10 handed back by the player
    float fadeIn{1.f};         // entity +0x23C, the fade of the loop the state plays
    float fadeOut{};           // entity +0x240, the fade of the loop the state leaves
    std::int16_t slot{-1};     // entity +0xE0, the dummy bank slot (7..16)
    std::int16_t bank{-1};     // entity +0xDC
};

struct AudioDummyEngineInputs {
    std::int32_t modelId{};
    bool engineOn{};           // CVehicle +0x428 bit 4
    bool abandoned{};          // status 4
    bool drowning{};           // CVehicle +0x42B bit 6
    bool towing{};             // CVehicle +0x4C8 (a vehicle on the tow hook)
    bool hasTransmission{true};
    float maxVelocity{1.f};    // cTransmission +0x58
    float speed{};             // the forward speed ProcessVehicle (0x501E10) works out
    float volumeOffset{};      // AudioVehicleSettings::engineVolumeOffset
    float generalVolume{};     // entity +0xD8
};

// What the traffic engine does to sounds. Engine sound 1 is the rev loop, 2 the idle loop.
class AudioDummyEngineSink {
public:
    virtual ~AudioDummyEngineSink() = default;
    virtual std::int16_t RequestBankSlot(std::int16_t bank) = 0;           // 0x4F4D10
    virtual std::int16_t DummySlotBank(std::int16_t index) const = 0;      // the bank of shared slot 7 + index
    virtual bool IsSoundBankLoaded(std::int16_t bank, std::int16_t slot) = 0;
    virtual void StartEngineEvent() = 0;                                   // the start-engine event (0x67)
    virtual bool HasEngineSound(int type) const = 0;
    // The held sound of the type takes this speed and volume.
    virtual void SetEngineSound(int type, float speed, float volume) = 0;
    // A new looped engine sound; false when the sound manager gave none.
    virtual bool PlayEngineSound(int type, std::int16_t slot, std::int16_t sfx, float rollOff, float speed,
                                 float volume) = 0;
    virtual void StopEngineSound(int type) = 0;                            // stop it and let it go
    virtual void AudioChangingGear() = 0;                                  // CVehicle +0x42B bit 5
};

SA_CORE_API void AudioProcessDummyVehicleEngine(AudioDummyEngine& engine, const AudioDummyEngineInputs& in,
                                                AudioDummyEngineSink& sink);
SA_CORE_API void AudioProcessDummyStateTransition(AudioDummyEngine& engine, std::uint8_t newState, float ratio,
                                                  const AudioDummyEngineInputs& in, AudioDummyEngineSink& sink);

// The player's engine: what CAEVehicleAudioEntity keeps for ProcessPlayerVehicleEngine (0x4FBB10).
struct AudioPlayerEngine {
    std::uint8_t state{};               // entity +0xA9: 0 off, 3 accelerating, 4 wheel spin, 5 cruising, 6 idling
    std::uint8_t accelGear{};           // entity +0xAA, the gear the acceleration loop is pitched for
    float cruiseCount{};                // entity +0xAC
    bool singleGear{};                  // entity +0xB0, set by Initialise for ten models
    std::uint32_t cruiseToAccelUntil{}; // entity +0xD0
    std::uint32_t accelToCruiseUntil{}; // entity +0xD4
    std::int16_t dummyBank{-1};         // entity +0xDC
    std::int16_t playerBank{-1};        // entity +0xDE
    std::int16_t slot{-1};              // entity +0xE0
    std::int16_t accelPosition{-1};     // entity +0x148, the acceleration loop's position this frame
    std::int16_t accelPositionBefore{-1}; // entity +0x14A, and the frame before
    std::int16_t framesSinceLoop{};     // entity +0x14C
    std::int16_t stoppedPercent{};      // entity +0x14E
    std::uint32_t stoppedTime{};        // entity +0x150
    std::int16_t stoppedPosition{};     // entity +0x154
};

struct AudioPlayerEngineInputs {
    std::int32_t modelId{};
    std::int8_t soundType{};            // AudioVehicleSettings::type (1 reads the bike lean)
    std::uint32_t vehicleType{};        // CVehicle +0x590: 0 automobile, 9 bike; others are not processed
    bool engineOn{};
    bool handbrake{};                   // CVehicle +0x428 bit 5
    bool drowning{};
    bool towing{};
    float speed{};
    float previousSpeed{};              // CAutomobile +0x8B0 / CBike +0x7B8: the speed of the last service
    float moveSpeedZ{};                 // CPhysical +0x4C
    float wheelSpin{};                  // CVehicle +0x4BC
    std::uint8_t driveWheelsOnGround{}; // CAutomobile +0x961 / CBike +0x805
    std::uint8_t currentGear{};         // CVehicle +0x4B4
    float bikeLean{};                   // CBike +0x648
    bool bikeBoost{};                   // CBike +0x614 bit 5
    std::int16_t accelerate{}, brake{}; // GetAccelAndBrake (0x4F5080)
    // cTransmission
    float maxVelocity{1.f};
    std::uint8_t numberOfGears{1};
    struct Gear {
        float maxVelocity{}, changeUpVelocity{}, changeDownVelocity{};
    };
    std::array<Gear, 6> gears{};
    float volumeOffset{};               // AudioVehicleSettings::engineVolumeOffset
    float generalVolume{};              // entity +0xD8
    bool nitroSound{};                  // entity +0x244, set by ProcessNitro
    float nitroLevel{-1.f};             // entity +0x248
    std::uint32_t timeMs{};             // CTimer::m_snTimeInMilliseconds
};

// What the player's engine does to sounds. Engine sounds: 1 rev, 2 idle, 3 cruise, 4 acceleration,
// 5 the engine-off note.
class AudioPlayerEngineSink {
public:
    virtual ~AudioPlayerEngineSink() = default;
    virtual bool IsSoundBankLoaded(std::int16_t bank, std::int16_t slot) = 0;
    virtual void StartEngineEvent() = 0;
    virtual bool ExtraAirResistance() = 0;           // CCullZones::DoExtraAirResistanceForPlayer (0x72DDD0)
    virtual bool HasEngineSound(int type) const = 0;
    virtual std::int16_t EngineSoundLength(int type) const = 0; // CAESound +0x70 of the held sound
    virtual void SetEngineSound(int type, float speed, float volume) = 0;
    // A new engine sound with bankSlot, soundId, volume, rollOff, speed, flags and playTime filled.
    virtual void PlayEngineSound(int type, const AudioPlayParams& params) = 0;
    virtual void StopEngineSound(int type) = 0;
    virtual void AudioChangingGear() = 0;
};

SA_CORE_API void AudioProcessPlayerVehicleEngine(AudioPlayerEngine& engine, const AudioPlayerEngineInputs& in,
                                                 AudioPlayerEngineSink& sink);
// UpdateParameters (0x4FB6C0) for the held acceleration loop: its position this frame.
SA_CORE_API void AudioNoteAccelerationPosition(AudioPlayerEngine& engine, std::int16_t position);

// CAEVehicleAudioEntity::GetHornState (0x4F61E0). Outside the player's vehicle (status 0) the
// counter steps through one of eight 44-step patterns, picked by GetRandomNumberInRange(0, 7)
// when the counter starts.
SA_CORE_API bool AudioGetHornState(VehicleHorn& horn, std::uint8_t status, bool soundsStopped,
                                   const std::function<std::int32_t(std::int32_t, std::int32_t)>& randomInt);

// What CAEVehicleAudioEntity reads of the vehicle, its transmission and the pad each service;
// the vehicle code fills it.
struct AudioVehicleState {
    Vector3 position{};
    Vector3 forward{0.f, 1.f, 0.f};
    Vector3 moveSpeed{};          // per step unit
    bool statusSimple{};          // status 2: the speed is the autopilot's
    float autopilotSpeed{};
    bool abandoned{};             // status 4
    bool wrecked{};               // status 5
    bool engineOn{};
    bool handbrakeOn{};
    bool drowning{};
    bool towing{};
    bool playerDriver{};
    bool playerPassenger{};
    bool playerArrestedOrDead{};  // Service (0x502280) then calls PlayerAboutToExitVehicleAsDriver
    std::int16_t accelerate{};    // CPad::GetAccelerate, 0..255
    std::int16_t brake{};         // CPad::GetBrake, 0..255
    std::uint8_t currentGear{};
    float wheelSpinForAudio{};
    std::uint8_t driveWheelsOnGround{};
    bool extraAirResistance{};    // CCullZones::DoExtraAirResistanceForPlayer
    bool horn{};                  // the player's horn key
    // Another vehicle's horn fields, which ProcessVehicleSirenAlarmHorn (0x5002C0) reads through
    // GetHornState instead of `horn`; status is the vehicle's status.
    VehicleHorn* aiHorn{};
    std::uint8_t status{};
    bool siren{}, fastSiren{};    // GetSirenState
    float bikeLeanAngle{};
    bool bikePlayerBoost{};
    // A bicycle (sound type 2): CBike's contact wheels and CBmx's pedalling.
    std::uint8_t bikeContactWheels{};
    float bmxControlPedaling{};
    float bmxCrankAngle{};
    bool bmxFreewheeling{};
    // ProcessVehicleSkidding (0x4F8F10) and ProcessEngineDamage (0x4FAE20).
    std::uint32_t vehicleType{};  // 0 automobile, 9 bike (a BMX too)
    float gasPedal{};
    float health{1000.f};
    std::uint8_t contactWheels{};
    std::array<std::uint32_t, 4> wheelStates{};
    std::array<float, 4> wheelCounts{};
    char driveType{'4'};
    bool skidGrass{}, skidLongGrass{}, skidGravel{}, skidSand{}, skidWater{};
    // cTransmission
    float maxVelocity{1.f};
    std::uint8_t numberOfGears{1};
    using Gear = AudioPlayerEngineInputs::Gear;
    std::array<Gear, 6> gears{};
};

// CAEVehicleAudioEntity (0x4F5700..0x502280) for cars, motorcycles and bicycles.
class SA_CORE_API AudioVehicleEntity final : public AudioEntity, public AudioPhysical {
public:
    void Initialise(AudioEngine& engine, std::int32_t modelId);
    void Terminate();
    // Service (0x502280) with ProcessVehicle (0x501E10). Returns the gear-change flag the engine
    // raised (CVehicle +0x42B bit 5).
    bool Service(const AudioVehicleState& state);
    void UpdateParameters(AudioSound& sound, std::int16_t position) override;
    // AddAudioEvent (0x4F6420) for the bonnet, boot and door events and the ped hit events
    // 0x77..0x7A; the number of sounds requested, -1 for an event that is not ported.
    std::int32_t AddAudioEvent(std::int32_t event);
    Vector3 AudioPosition() const override { return vehicle_.position; }
    AudioVehicleRadioSettings& RadioSettings() { return radio_; }
    std::uint8_t State() const { return static_cast<std::uint8_t>(state); }
    std::uint8_t AuGear() const { return player_.accelGear; }
    bool HornOn() const { return hornWas_; }
    std::int8_t SoundType() const { return settings_.type; }
    const AudioSound* HornSound() const { return hornSound_; }
    std::int16_t DummySlot() const { return player_.slot; }
    std::int16_t SkidSound() const { return skidId_; } // the skid loop playing, -1 none
    AudioSound* EngineSound(int type) const { return engineSounds_[static_cast<std::size_t>(type)]; }
    enum class EState : std::uint8_t { CarOff, DummyId, DummyCrz, PlayerAcFull, PlayerWheelSpin, PlayerCrz, PlayerId,
                                       PlayerReverse, PlayerReverseOff, PlayerFailingToAc, NumStates };
    EState state{EState::CarOff};

private:
    void ProcessVehicle(float speed);
    void ProcessSirenAlarmHorn();
    void PlayHornOrSiren(bool horn, bool siren, bool fastSiren);
    void ProcessBicycle(float speed);
    void ProcessVehicleSkidding(float speed);
    void ProcessEngineDamage(float speed);
    void PlaySkidSound(std::int16_t sound, float speed, float volume);
    void UpdateGenericVehicleSound(int type, std::int16_t slot, std::int16_t bank, std::int16_t sfx, float speed,
                                   float volume, float rollOff);
    void ProcessDummyEngine(float speed);
    void ProcessPlayerEngine(float speed);
    void JustGotInVehicleAsDriver();
    void JustGotOutOfVehicleAsDriver();
    void JustWreckedVehicle();
    void PlayerAboutToExitVehicleAsDriver();
    void TurnOnRadioForVehicle();
    void TurnOffRadioForVehicle();
    void CancelEngineSound(int type);
    void CancelEngineSoundsBut(int keep);
    void StopSoundAndClear(AudioSound*& sound);
    void PlayStartEngine();

    AudioEngine* engine_{};
    AudioVehicleState vehicle_{};
    AudioVehicleSettings settings_{};
    AudioVehicleRadioSettings radio_{};
    std::int32_t modelId_{};
    bool enabled_{};
    bool driver_{};
    bool passenger_{};
    bool leaving_{};          // +0xA7, PlayerAboutToExitVehicleAsDriver
    bool soundsStopped_{};    // +0xA8, the vehicle is wrecked
    float generalVolume_{};   // +0xD8
    AudioPlayerEngine player_{}; // the engine state, banks, slot and acceleration loop bookkeeping
    float fadeIn_{1.f}, fadeOut_{};
    float speedBefore_{};     // CAutomobile +0x8B0 / CBike +0x7B8
    float gasPedalRevs_{};    // CAutomobile +0x964 / CBike +0x808
    AudioTwinLoopSound skidLoop_; // +0x184
    std::int16_t skidId_{-1};     // +0x156
    bool gearFlag_{};
    std::array<AudioSound*, 12> engineSounds_{};
    AudioSound* hornSound_{};
    AudioSound* sirenSound_{};
    AudioSound* fastSirenSound_{};
    bool hornWas_{}, sirenWas_{}, fastSirenWas_{};
    float hornVolume_{kAudioVolumeSilence};
};

// The executable's shared dummy engine slots (0xB6B9A0, bank slots 7..16), the round-robin start
// of the next search (0xB6B998) and the player driver. Ten traffic engine banks are resident at
// once; a vehicle whose bank finds no free slot stays silent until one frees.
struct SA_CORE_API AudioVehicleShared {
    struct Slot {
        std::int16_t bank{-1};
        std::int16_t refs{};
    };
    std::array<Slot, 10> dummySlots{};
    std::int16_t nextDummySlot{};
    bool playerDriver{};
    AudioBicycleShared bicycle{}; // the bicycle statics (0xB6BAC8..0xB6BAD0)
    // `load` cancels the sounds of the slot and loads the bank into it.
    using LoadBank = std::function<void(std::int16_t bank, std::int16_t slot)>;
    std::int16_t RequestBankSlot(std::int16_t bank, const LoadBank& load); // 0x4F4D10
    std::int16_t DemandBankSlot(std::int16_t bank, const LoadBank& load);  // 0x4F4E60
    std::int16_t RequestBankSlot(AudioEngine& engine, std::int16_t bank);
    std::int16_t DemandBankSlot(AudioEngine& engine, std::int16_t bank);
    void StoppedUsingBankSlot(std::int16_t slot);                           // 0x4F4DF0
    bool DoesBankSlotContainThisBank(std::int16_t slot, std::int16_t bank) const; // 0x4F4E30
};

}
