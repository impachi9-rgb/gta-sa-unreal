#pragma once

#include "SaCoreExport.h"

#include <cstdint>

namespace sa {

// The area-effect weapon sounds of CAEWeaponAudioEntity (gta_sa.exe 1.0 US, docs/notes/area-effect.ru.md):
// the flamethrower, spraycan and extinguisher branches of WeaponFire (0x504F80),
// PlayFlameThrowerSounds (0x504470), PlayWeaponLoopSound (0x504610), PlayFlameThrowerIdleGasLoop
// (0x503870), StopFlameThrowerIdleGasLoop (0x5034E0), CAEPedWeaponAudioEntity::Service (0x4E6AE0)
// and the categories 2, 3, 4 and the finished-sound branch of UpdateParameters (0x504B70).
// The functions take what they call through AudioAreaWeaponCalls, so the oracle can record it.

// What CAESound::Initialise receives, plus the m_nEvent written before RequestNewSound (-1 when the
// function leaves Initialise's value).
struct AudioAreaWeaponSound {
    std::int16_t bankSlot{};
    std::int16_t soundId{};
    float volume{};
    float rollOff{};
    float speed{};
    float doppler{};
    std::uint8_t frameDelay{};
    std::uint16_t flags{};
    float speedVariance{};
    std::int16_t playTime{};
    std::int32_t event{-1};
};

// The calls these functions make, in the order the executable makes them.
class SA_CORE_API AudioAreaWeaponCalls {
public:
    virtual ~AudioAreaWeaponCalls() = default;
    virtual bool IsSoundBankLoaded(std::int16_t bank, std::int16_t slot) = 0;
    virtual void LoadSoundBank(std::int16_t bank, std::int16_t slot) = 0;
    virtual bool IsLoadingTuneActive() = 0;
    // CAEAudioEntity::GetDefaultVolume: the EventVol.dat byte of the event, as a float.
    virtual float DefaultVolume(std::int32_t event) = 0;
    // Initialise at the physical's position, RegisterWithPhysicalEntity, RequestNewSound. Returns
    // the requested sound's handle (0 when none was free).
    virtual std::uintptr_t RequestSound(const AudioAreaWeaponSound& sound) = 0;
    // CAESound::StopSoundAndForget of a handle RequestSound returned.
    virtual void StopSoundAndForget(std::uintptr_t sound) = 0;
};

// The CAEWeaponAudioEntity fields these functions use (+0x84, +0x88, +0x8C, +0x9C).
struct AudioAreaWeaponState {
    std::uint32_t flameThrowerLastPlayedTimeMs{};
    std::uint32_t spraycanLastPlayedTimeMs{};
    std::uint32_t extinguisherLastPlayedTimeMs{};
    std::uintptr_t flameThrowerIdleGasLoop{}; // 0 when not playing
};

// WeaponFire for eWeaponType 37 (flamethrower), 41 (spraycan) and 42 (extinguisher); returns false
// for any other type, which the caller handles. nowMs: CTimer::m_snTimeInMilliseconds.
SA_CORE_API bool AudioAreaWeaponFire(AudioAreaWeaponState& state, AudioAreaWeaponCalls& calls, std::int32_t weaponType,
                                     std::int32_t event, std::uint32_t nowMs);

SA_CORE_API void AudioFlameThrowerSounds(AudioAreaWeaponCalls& calls, std::int16_t startSound, std::int16_t loopSound,
                                         std::int32_t event, float volumeOffset, float speed);
SA_CORE_API void AudioWeaponLoopSound(AudioAreaWeaponCalls& calls, std::int16_t sound, std::int32_t event,
                                      float volumeOffset, float speed, std::int32_t category);
SA_CORE_API void AudioPlayFlameThrowerIdleGasLoop(AudioAreaWeaponState& state, AudioAreaWeaponCalls& calls);
SA_CORE_API void AudioStopFlameThrowerIdleGasLoop(AudioAreaWeaponState& state, AudioAreaWeaponCalls& calls);

// CAEPedWeaponAudioEntity::Service, called from CPed::ProcessControl: the idle gas loop plays while
// the ped holds the flamethrower, is not in a vehicle and has no swim task.
struct AudioPedWeaponServiceInputs {
    bool hasPed{};
    bool inVehicle{};
    bool swimming{};
    std::int32_t activeWeaponType{};
};
SA_CORE_API void AudioPedWeaponService(AudioAreaWeaponState& state, AudioAreaWeaponCalls& calls,
                                       const AudioPedWeaponServiceInputs& in);

// UpdateParameters for one of this entity's sounds: the categories 2 (flamethrower loop), 3
// (spraycan) and 4 (extinguisher) and position -1 of the idle gas loop. Returns false when the
// category is not one of these, so the caller runs its own branches. volume and speed are the
// sound's m_fVolume and m_fSpeed.
SA_CORE_API bool AudioAreaWeaponUpdateParameters(AudioAreaWeaponState& state, AudioAreaWeaponCalls& calls,
                                                 std::uintptr_t sound, std::int32_t category, std::int16_t position,
                                                 float& volume, float& speed, std::uint32_t nowMs);

}
