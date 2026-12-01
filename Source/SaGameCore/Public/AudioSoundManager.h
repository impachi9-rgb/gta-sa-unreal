#pragma once

#include "AudioHardware.h"
#include "SaCoreExport.h"
#include "TimeCycle.h"
#include "Weather.h"

#include <array>
#include <cstdint>

namespace sa {

class AudioSound;
class AudioSoundManager;

// What a sound can be tied to (notsa::EntityRef in CAESound): the owner calls
// AudioSoundManager::ForgetPhysical when the entity goes away, as CEntity::CleanUpOldReference does.
class SA_CORE_API AudioPhysical {
public:
    virtual ~AudioPhysical() = default;
    virtual Vector3 AudioPosition() const = 0;
};

// CAEAudioEntity: receives UpdateParameters for sounds with SOUND_REQUEST_UPDATES.
class SA_CORE_API AudioEntity {
public:
    virtual ~AudioEntity() = default;
    virtual void UpdateParameters(AudioSound&, std::int16_t) {}
};

// CAESound flags (eSoundEnvironment).
enum AudioSoundFlags : std::uint16_t {
    kSoundFrontEnd = 0x1,
    kSoundUncancellable = 0x2,
    kSoundRequestUpdates = 0x4,
    kSoundPlayPhysically = 0x8,
    kSoundUnpausable = 0x10,
    kSoundStartPercentage = 0x20,
    kSoundMusicMastered = 0x40,
    kSoundLifespanTiedToPhysical = 0x80,
    kSoundUnduckable = 0x100,
    kSoundIncompressible = 0x200,
    kSoundRolledOff = 0x400,
    kSoundSmoothDucking = 0x800,
    kSoundForcedFront = 0x1000,
};

// The camera as CAEAudioEnvironment reads it: TheCamera's matrix (right points left, as in
// RenderWare), the active camera mode and the player's position.
struct AudioListener {
    Vector3 position{};
    Vector3 right{-1.f, 0.f, 0.f};
    Vector3 forward{0.f, 1.f, 0.f};
    Vector3 up{0.f, 0.f, 1.f};
    bool firstPersonMode{}; // MODE_SNIPER, MODE_ROCKETLAUNCHER or MODE_1STPERSON
    bool cameraMode{};      // MODE_CAMERA (the photo camera): no slow-motion pitch
    bool justSwitched{};    // TheCamera.Get_Just_Switched_Status
    bool hasPlayer{};
    Vector3 playerPosition{};
};

// The listener's camera-mode flags from TheCamera.Cams[ActiveCam].m_nMode (eCamMode):
// firstPersonMode for MODE_SNIPER (7), MODE_ROCKETLAUNCHER (8) and MODE_1STPERSON (16), the modes
// CAEAudioEnvironment::GetPositionRelativeToCamera (0x4D80B0) puts the listener 2 m behind the
// camera for; cameraMode for MODE_CAMERA (46), which CAESound::GetSlowMoFrequencyScalingFactor
// (0x4EF440) and CAESoundManager::Service (0x4F0000) exempt from the slow-motion pitch.
SA_CORE_API void SetAudioListenerCameraMode(AudioListener& listener, std::int16_t camMode);

// CAEAudioEnvironment (0x4D7E40..0x4D8340) and the parts of CAEAudioUtility the sound code uses.
class SA_CORE_API AudioEnvironment {
public:
    static float GetDopplerRelativeFrequency(float prevDist, float curDist, std::uint32_t prevTime,
                                             std::uint32_t curTime, float dopplerScale, bool justSwitched);
    static float GetDistanceAttenuation(float distance);
    static float GetDirectionalMikeAttenuation(const Vector3& direction);
    static Vector3 GetPositionRelativeToCamera(const AudioListener& listener, const Vector3& point);
};

// CAEAudioUtility::GetRandomNumberInRange<int32> (0x4D9C10), <float> (0x4D9C50) and
// ResolveProbability (0x4D9C80) on the game's rand().
SA_CORE_API std::int32_t AudioRandomInt(CrtRandom& random, std::int32_t min, std::int32_t max);
SA_CORE_API float AudioRandomFloat(CrtRandom& random, float min, float max);
SA_CORE_API bool AudioResolveProbability(CrtRandom& random, float probability);
// CAEAudioUtility::AudioLog10 (0x4D9E50).
SA_CORE_API float AudioLog10(float value);

// CAESound (0x4EF1A0..0x4EFFD0).
class SA_CORE_API AudioSound {
public:
    std::int16_t bankSlot{};
    std::int16_t soundId{};
    AudioEntity* entity{};
    AudioPhysical* physical{};
    std::int32_t event{-1};
    float clientVariable{-1.f};
    float volume{};
    float rollOff{};
    float speed{};
    float speedVariance{};
    Vector3 currPos{}, prevPos{};
    std::int32_t lastFrameUpdatedAt{};
    std::int32_t currTimeUpdateMs{}, prevTimeUpdateMs{};
    float currCamDist{}, prevCamDist{};
    float doppler{};
    std::uint8_t frameDelay{};
    std::uint16_t flags{};
    bool inUse{true};
    bool hardwareAware{};
    std::int16_t playTime{};
    bool physicallyPlaying{};
    float listenerVolume{-100.f};
    float listenerSpeed{1.f};
    bool requestedStop{};
    float headroom{};
    std::int16_t length{-1};

    bool Has(std::uint16_t flag) const { return (flags & flag) != 0; }
    void SetFlags(std::uint16_t flag, bool enabled) { flags = enabled ? (flags | flag) : (flags & ~flag); }
    void SetPosition(const Vector3& position);
    void StopSound();
    void StopSoundAndForget();
    void UnregisterWithPhysicalEntity() { physical = nullptr; }
    void RegisterWithPhysicalEntity(AudioPhysical* p) { physical = p; }

private:
    friend class AudioSoundManager;
    AudioSoundManager* manager_{};
};

// CAESoundManager::tSoundPlayParams.
struct AudioPlayParams {
    std::int16_t bankSlot{};
    std::int16_t soundId{};
    AudioEntity* entity{};
    Vector3 position{};
    float volume{};
    float rollOff{1.f};
    float speed{1.f};
    float doppler{1.f};
    std::uint8_t frameDelay{};
    std::uint16_t flags{};
    float speedVariance{};
    std::int16_t playTime{};
    AudioPhysical* registerWith{};
    std::int32_t event{-1};
    float clientVariable{};
};

// CAESoundManager (0x4EF4D0..0x5B9690): 300 virtual sounds on the channels the hardware gives it,
// the loudest (and physically requested) ones played.
class SA_CORE_API AudioSoundManager {
public:
    bool Initialise(AudioHardware& hardware, CrtRandom& random);
    void Terminate();
    void Reset();
    void PauseManually(bool pause) { manuallyPaused_ = pause; }
    void Service();
    AudioSound* RequestNewSound(const AudioSound& sound);
    AudioSound* PlaySound(const AudioPlayParams& params);
    std::int16_t AreSoundsPlayingInBankSlot(std::int16_t slot) const;
    std::int16_t AreSoundsOfThisEventPlayingForThisEntity(std::int32_t event, const AudioEntity* entity) const;
    void CancelSoundsOfThisEventPlayingForThisEntity(std::int32_t event, const AudioEntity* entity);
    void CancelSoundsInBankSlot(std::int16_t slot, bool fullStop);
    void CancelSoundsOwnedByAudioEntity(const AudioEntity* entity, bool fullStop);
    void ForgetPhysical(const AudioPhysical* physical);

    void SetClock(const AudioClock& clock) { clock_ = clock; }
    void SetListener(const AudioListener& listener) { listener_ = listener; }
    const AudioClock& Clock() const { return clock_; }
    const AudioListener& Listener() const { return listener_; }
    CrtRandom& Random() { return *random_; }
    AudioHardware& Hardware() { return *hardware_; }
    bool IsPaused() const { return clock_.paused || manuallyPaused_; }
    bool IsSoundPaused(const AudioSound& s) const { return IsPaused() && !s.Has(kSoundUnpausable); }
    std::int32_t ActiveSounds() const;
    std::int32_t PhysicalSounds() const;
    const std::array<AudioSound, kAudioMaxVirtualSounds>& Sounds() const { return sounds_; }

    // Used by AudioSound.
    Vector3 RelativePosition(const AudioSound& s) const;
    void CalculateVolume(AudioSound& s) const;
    float RelativeFrequencyWithDoppler(const AudioSound& s) const;
    float SlowMoFactor(const AudioSound& s) const;
    // CAESound::UpdatePlayTime (0x4EF2E0), as Service runs it for each virtual sound; public for
    // tests/sound_manager_comparison.cpp.
    void UpdatePlayTime(AudioSound& s, std::int16_t length, std::int16_t loopStart, std::int16_t progress);

private:
    void UpdateParameters(AudioSound& s, std::int16_t position);
    void SoundHasFinished(AudioSound& s);

    AudioHardware* hardware_{};
    CrtRandom* random_{};
    AudioClock clock_{};
    AudioListener listener_{};
    std::uint16_t numChannels_{};
    std::int16_t handle_{-1};
    std::array<AudioSound, kAudioMaxVirtualSounds> sounds_{};
    std::array<std::int16_t, kAudioMaxChannels> physicallyPlaying_{};
    std::array<std::int16_t, kAudioMaxChannels> channelPosition_{};
    std::array<std::int16_t, kAudioMaxChannels> prioritised_{};
    std::array<std::int16_t, kAudioMaxVirtualSounds> lengths_{};
    std::array<std::int16_t, kAudioMaxVirtualSounds> loopStarts_{};
    std::uint32_t timeLastCalled_{};
    bool wasPausedLastFrame_{};
    bool manuallyPaused_{};
    std::uint32_t timeLastCalledUnpaused_{};
};

}
