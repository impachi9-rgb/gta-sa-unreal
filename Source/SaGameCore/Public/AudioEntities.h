#pragma once

#include "AudioAreaWeapon.h"
#include "AudioSoundManager.h"
#include "JetPack.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <vector>

namespace sa {

class SurfaceInfos;

// Bank slots (eSoundBankSlot) and banks (eSoundBank) the ported entities use.
namespace audio_slot {
constexpr std::int16_t kFrontendGame = 0, kFrontendMenu = 1, kCollisions = 2, kBulletHits = 3, kExplosions = 4,
                       kWeaponGen = 5, kWeather = 6, kDummyEngine0 = 7, kHornAndSiren = 17, kCopHeli = 18,
                       kVehicleGen = 19, kFootstepsPlayer = 30, kDoors = 31, kSwimming = 32, kPlayerEngineP = 40,
                       kFootstepsGeneric = 41, kBulletPass = 42;
}
namespace audio_bank {
constexpr std::int16_t kDoors = 51;
constexpr std::int16_t kFeetGeneric = 0, kFeetGrass = 1, kFeetGravel = 2, kFeetMetal = 3, kFeetSand = 4,
                       kFeetTile = 5, kFeetWood = 6, kBulletPass1 = 28, kCollisions = 39, kFrontendGame = 59,
                       kFrontendMenu = 60, kLoading = 82, kSwimming = 128, kWeapons = 143;
}
// eAudioEvents values used here.
namespace audio_event {
constexpr std::int32_t kFrontendStart = 0, kFrontendSelect = 1, kFrontendBack = 2, kFrontendHighlight = 3,
                       kFrontendError = 4, kFrontendNoiseTest = 5, kFrontendPickupWeapon = 6,
                       kFrontendPickupMoney = 7, kFrontendPickupHealth = 8, kFrontendPickupInfo = 11,
                       kFrontendWakeupAmplifier = 31, kFrontendDisplayInfo = 32, kFrontendRadioRetuneStart = 34,
                       kFrontendRadioRetuneStop = 35, kFrontendRadioRetuneStopPaused = 36,
                       kFrontendRadioClickOn = 37, kFrontendRadioClickOff = 38, kFrontendLoadingTuneStart = 50,
                       kFrontendLoadingTuneStop = 51, kPedFootstepLeft = 54, kPedFootstepRight = 55,
                       kPedLandOnFeetAfterFall = 58, kPedCollapseAfterFall = 59, kWeaponFire = 145,
                       kGarageDoorOpening = 159, kGarageDoorOpened = 160, kGarageDoorClosing = 161,
                       kGarageDoorClosed = 162,
                       kWeaponReloadA = 146, kWeaponReloadB = 147,
                       kWeaponFirePlane = 149, kWeaponFireMinigunAmmo = 150, kWeaponFireMinigunPlane = 152;
}

// CAETwinLoopSoundEntity (0x4F28A0..0x4F2E90): two looping sounds that swap volumes every
// swapMin..swapMax ms so a short loop does not sound repetitive.
class SA_CORE_API AudioTwinLoopSound final : public AudioEntity {
public:
    void Initialise(AudioSoundManager& manager, std::int16_t bankSlot, std::int16_t soundA, std::int16_t soundB,
                    AudioEntity* parent, std::uint16_t swapMin, std::uint16_t swapMax, std::int16_t percentA = -1,
                    std::int16_t percentB = -1);
    void PlayTwinLoopSound(const Vector3& position, float volume, float speed, float rollOff, float doppler,
                           std::uint16_t flags);
    void UpdateTwinLoopSound(const Vector3& position, float volume, float speed);
    void StopSound();
    void StopSoundAndForget();
    bool IsActive() const { return inUse_; }
    bool IsPlaying() const { return sounds_[0] || sounds_[1]; }
    // DoSoundsSwitchThisFrame (0x4F2CA0): the pause-mode clock is past the swap time.
    bool DoSoundsSwitchThisFrame() const;
    void UpdateParameters(AudioSound& sound, std::int16_t position) override;

private:
    void SwapSounds();
    void RecalculateSwapTime();

    AudioSoundManager* manager_{};
    std::int16_t bankSlot_{};
    std::array<std::int16_t, 2> soundIds_{};
    std::array<std::int16_t, 2> percentages_{-1, -1};
    std::array<AudioSound*, 2> sounds_{};
    AudioEntity* parent_{};
    std::uint16_t swapMin_{}, swapMax_{};
    std::uint32_t swapAtMs_{};
    bool firstPlaying_{true};
    bool inUse_{};
};

class AudioEngine;

// CAEFrontendAudioEntity (0x5B9AB0, 0x4DD4A0): menu, pickup and radio retune sounds; checked
// against the executable's jump table at 0x4DECA0.
class SA_CORE_API AudioFrontendEntity final : public AudioEntity {
public:
    void Initialise(AudioEngine& engine);
    void Reset();
    void AddAudioEvent(std::int32_t event, float volumeChange = 0.f, float speed = 1.f);
    bool IsRadioTuneSoundActive() const;
    bool IsLoadingTuneActive() const;
    void UpdateParameters(AudioSound& sound, std::int16_t position) override;

private:
    void PlayPair(std::int16_t slot, std::int16_t left, std::int16_t right, float volume, float speed,
                  std::uint16_t flags, float doppler = 1.f);

    AudioEngine* engine_{};
    std::uint32_t lastFrameGeneral_{};
    std::uint32_t lastFrameMissionComplete_{};
    std::uint32_t lastTimeCarRespray_{}; // +0x90
    // The bullet passes (events 27..30): m_dwLastFrameBulletPass (+0x8C), m_nNumBulletSounds (+0x80)
    // and the bank of slot 42 they play from (+0x82, banks 28..31 in turn).
    std::uint32_t lastFrameBulletPass_{};
    std::int16_t numBulletSounds_{};
    std::int16_t bulletPassBank_{audio_bank::kBulletPass1};
    std::int16_t loadingTuneSeed_{};
    bool amplifierWakeUp_{};
    AudioSound* amplifierSound_{};
    AudioTwinLoopSound retune_;
    AudioTwinLoopSound retunePaused_;
};

// CAEDoorAudioEntity's garage door events (AddAudioEvent 0x4DC860, PlayDoorSound 0x4DC6D0,
// UpdateParameters 0x4DCA60): each CGarage owns one (+0x50). The entry-exit door's overload
// (0x4DC9F0) is not ported.
class SA_CORE_API AudioDoorEntity final : public AudioEntity {
public:
    static void StaticInitialise(AudioHardware& hardware); // 0x5B9A80
    void Initialise(AudioEngine& engine) { engine_ = &engine; }
    void Reset() { time_ = 0; }                           // 0x4DC6B0
    void AddAudioEvent(std::int32_t event, const Vector3& position, float volume = 0.f, float speed = 1.f);
    void UpdateParameters(AudioSound& sound, std::int16_t position) override;

private:
    void PlayDoorSound(std::int16_t sound, std::int32_t event, const Vector3& position, float volume, float speed);

    AudioEngine* engine_{};
    std::uint32_t time_{}; // m_nTime
};

// What the ped audio reads from CPed.
struct AudioPedState {
    Vector3 position{};
    bool isPlayer{};
    bool inTheAir{};          // bIsInTheAir
    std::uint32_t contactSurface{};
};

// The interface the ped and its entity share: the owner keeps it alive while sounds may refer to it.
class SA_CORE_API AudioPedSource : public AudioPhysical {
public:
    virtual AudioPedState AudioState() const = 0;
    Vector3 AudioPosition() const override { return AudioState().position; }
};

// CAEPedAudioEntity's footstep, landing, jacked and crunch events (0x4E13A0, 0x4E18E0, 0x4E2350,
// 0x4E2CDA) and the delayed start of its jack sounds (UpdateParameters 0x4E1180).
class SA_CORE_API AudioPedEntity final : public AudioEntity {
public:
    static void StaticInitialise(AudioHardware& hardware);
    void Initialise(AudioEngine& engine, AudioPedSource* ped);
    void Terminate();
    void AddAudioEvent(std::int32_t event, float volume, float speed, std::uint32_t forcedSurface = 0);
    void UpdateParameters(AudioSound& sound, std::int16_t position) override;
    // The sounds and bank loads the last jacked event (0x45..0x49) asked for, for the host's log.
    std::int32_t LastJackedSounds() const { return lastJackedSounds_; }
    std::int32_t LastJackedLoads() const { return lastJackedLoads_; }
    // The sounds the last AE_PED_CRUNCH (0x77) asked for, for the host's log.
    std::int32_t LastCrunchSounds() const { return lastCrunchSounds_; }
    // The jetpack's three loops (+0x84 .. +0xA4): TurnOnJetPack (0x4E28A0), TurnOffJetPack
    // (0x4E2A70, StopJetPackSound 0x4E1120) and UpdateJetPack (0x4E0EE0). The sounds follow the
    // ped (UpdateParameters 0x4E1180 sets their position) until they finish or are stopped.
    void TurnOnJetPack();
    void TurnOffJetPack();
    void UpdateJetPack(float thrustFwd, float thrustAngle);
    const JetPackAudio& JetPack() const { return jetPack_; }
    // How many of the three loops the sound manager holds (0 when it refused them).
    std::int32_t JetPackSounds() const { return (jetPackSounds_[0] ? 1 : 0) + (jetPackSounds_[1] ? 1 : 0) + (jetPackSounds_[2] ? 1 : 0); }

private:
    void HandleFootstepEvent(std::int32_t event, float volume, float speed, std::uint32_t forcedSurface);
    void HandleLandingEvent(std::int32_t event);
    void HandlePedJacked(std::int32_t event);
    void HandlePedCrunch(float volume, float speed);

    std::int32_t lastJackedSounds_{};
    std::int32_t lastCrunchSounds_{};
    std::int32_t lastJackedLoads_{};

    AudioEngine* engine_{};
    AudioPedSource* ped_{};
    bool canAddEvent_{};
    JetPackAudio jetPack_;
    // +0x9C (slot 19, sound 26), +0xA0 (slot 5, sound 10), +0xA4 (slot 0, sound 0).
    AudioSound* jetPackSounds_[3]{};
};

// CPed::PlayFootSteps (0x5E57F0) for the walk cycle: the inputs the animation system provides.
struct AudioFootstepInputs {
    bool isStanding{};
    bool isDucking{};
    bool hasWalkAnim{};      // a walk-flagged association exists
    float walkBlend{};       // sum of the walk associations' blend amounts
    float idleBlend{};       // partial (or ducking) non-walk, non-fight-idle associations
    float walkTotalTime{};   // the walk hierarchy's total time
    float walkCurrentTime{}; // the last walk association's current time and time step
    float walkTimeStep{};
    bool walkIsWalkRunSprint{};
    std::int32_t moveState{}; // PEDMOVE_*: 6 run, 7 sprint
    bool playerSneak{};       // ANIM_GROUP_PLAYERSNEAK
};

// Returns the footstep event to report (54 left, 55 right, 0 none) with its volume and speed.
struct AudioFootstep {
    std::int32_t event{};
    float volume{};
    float speed{};
};
SA_CORE_API AudioFootstep AudioPlayFootSteps(const AudioFootstepInputs& in);

// What CAEWeaponAudioEntity::WeaponReload (0x503690) does for one event: nothing, a request to
// load the weapon bank, or one sound at the ped with the arguments of CAESound::Initialise.
enum class AudioWeaponReloadAction : std::uint8_t { None, LoadBank, Play };
struct AudioWeaponReloadPlan {
    AudioWeaponReloadAction action{AudioWeaponReloadAction::None};
    std::int16_t bankSlot{};
    std::int16_t soundId{};
    std::int32_t volumeEvent{}; // the EventVol.dat row the volume starts from
    float volumeOffset{};       // added to that row's volume
    float rollOff{};
    float speed{};
    float doppler{};
    std::uint8_t frameDelay{};
    std::uint16_t flags{};
    float speedVariance{};
    std::int16_t playTime{};
};
// weaponType: eWeaponType; event: 0x92 for the first reload sound, anything else for the second.
SA_CORE_API AudioWeaponReloadPlan AudioPlanWeaponReload(std::int32_t weaponType, bool hasPed, std::int32_t event,
                                                        bool bankLoaded, bool loadingTuneActive);

// The firearms (eWeaponType 22..34) and the detonator (40) WeaponFire (0x504F80) passes to
// PlayGunSounds (0x503CE0).
SA_CORE_API bool AudioIsGunWeapon(std::int32_t weaponType);
// The sounds PlayGunSounds requests once the weapon bank is loaded and 25 ms have passed, in its
// order: eventRowVolume is EventVol.dat's row of the event, shooter the shooter's position. The
// entity and registerWith are left to the caller (flags 0x80: registered with the shooter).
// planePitchIndex is the entity's +0x7E, which plane fire (0x95) alternates.
SA_CORE_API std::vector<AudioPlayParams> AudioPlanGunShot(std::int32_t weaponType, std::int32_t event,
                                                          float eventRowVolume, const AudioListener& listener,
                                                          const Vector3& shooter, std::uint8_t& planePitchIndex,
                                                          CrtRandom& random);

// CAEWeaponAudioEntity::WeaponFire (0x504F80) for the firearms, and WeaponReload (0x503690).
class SA_CORE_API AudioWeaponEntity final : public AudioEntity {
public:
    void Initialise(AudioEngine& engine);
    void Reset();
    // weaponType: eWeaponType (22 pistol .. 34 sniper). shooter stays valid while its sounds play.
    void WeaponFire(std::int32_t weaponType, AudioPhysical* shooter, std::int32_t event = audio_event::kWeaponFire);
    // Returns what was done, with the sound's id and volume for the host's log.
    AudioWeaponReloadPlan WeaponReload(std::int32_t weaponType, AudioPhysical* ped, std::int32_t event);
    void SetCanSeeOutside(bool value) { canSeeOutside_ = value; }
    void UpdateParameters(AudioSound& sound, std::int16_t position) override;
    // CAEPedWeaponAudioEntity::Service (0x4E6AE0) of the ped this entity belongs to, once per
    // CPed::ProcessControl: the flamethrower's idle gas loop.
    void Service(AudioPhysical* ped, const AudioPedWeaponServiceInputs& in);
    const AudioAreaWeaponState& AreaState() const { return area_; }

private:
    class AreaCalls;

    AudioEngine* engine_{};
    std::uint32_t lastGunFireTimeMs_{};
    std::uint8_t lastPlaneFrequencyIndex_{};
    bool canSeeOutside_{true};
    AudioAreaWeaponState area_{};
};

}
