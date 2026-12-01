#pragma once

#include "AudioSoundManager.h"
#include "SaCoreExport.h"

#include <cstdint>
#include <functional>
#include <vector>

// The sounds of a car jack, of car doors and of explosions, from the gta_sa.exe 1.0 US
// disassembly (gta-reversed as the map of names only): which event a ped pulled out of a car
// raises (CTaskComplexCarSlowBeDraggedOutAndStandUp::CreateFirstSubTask), what
// CAEPedAudioEntity::HandlePedJacked plays for it and when the delayed sounds start
// (CAEPedAudioEntity::UpdateParameters), the door event of CAutomobile::OpenDoor and its sound
// (CAEVehicleAudioEntity::AddAudioEvent), and CAEExplosionAudioEntity. docs/notes/audio-jack-explosion.ru.md.
namespace sa {

class AudioEngine;

// eAudioEvents values of these entities.
namespace audio_event {
inline constexpr std::int32_t kPedJackedCarPunch = 0x45, kPedJackedCarHeadBang = 0x46, kPedJackedCarKick = 0x47,
                              kPedJackedBike = 0x48, kPedJackedDozer = 0x49,
                              kCarBonnetOpen = 0x4E,  // + eDoors: 0 bonnet, 1 boot, 2..5 the doors
                              kCarBonnetClose = 0x54, // + eDoors
                              kExplosion = 0x81;
}

// What one of these functions asks of CAEAudioHardware: whether a bank sits in a slot.
using AudioBankLoadedQuery = std::function<bool(std::int16_t bank, std::int16_t slot)>;

// A LoadSoundBank call (bank, slot) the function makes.
struct AudioBankLoad {
    std::int16_t bank{};
    std::int16_t slot{};
};

// What an AddAudioEvent decided: the banks it asked to load and the sounds it requested, in
// order. A sound's position is filled by the caller where it is the entity's (see each function).
struct AudioEventPlan {
    std::vector<AudioBankLoad> loads;
    std::vector<AudioPlayParams> sounds;
};

// CTaskComplexCarSlowBeDraggedOutAndStandUp::CreateFirstSubTask (0x648A10): the
// CAEPedAudioEntity event the ped pulled out of the car raises before its
// CTaskSimpleCarSlowBeDraggedOut starts, by the vehicle's anim group (handling +0xDE) and the
// task's door; 0 for none. Groups 15 and 24, and group 16 through door 8, take the other
// subtask (0x2C0) without a sound.
SA_CORE_API std::int32_t CarSlowBeDraggedOutAudioEvent(std::uint8_t animGroup, std::int32_t door);

// CAEPedAudioEntity::HandlePedJacked (0x4E2350) for events 0x45..0x49: the weapon bank must sit
// in its slot (else it is loaded unless the loading tune plays, and nothing sounds), then a
// punch or head bang and a hit sound start after a delay, and the footstep bank's sound 0 later
// (the fall). eventVolume: EventVol.dat's row of the event. random: GetRandomNumberInRange<int>.
// The sounds belong to the ped: the caller sets entity, position and registerWith.
SA_CORE_API AudioEventPlan AudioPlanPedJacked(std::int32_t event, float eventVolume, std::uint32_t timeMs,
                                              bool loadingTuneActive, const AudioBankLoadedQuery& loaded,
                                              const std::function<std::int32_t(std::int32_t, std::int32_t)>& random);

// CAEPedAudioEntity::UpdateParameters (0x4E1180) for a sound of events 0x3C..0x49 (swings, hits,
// jacks) at a play position >= 0: the speed becomes 1 once the time passes the sound's client
// variable. Returns whether it did.
SA_CORE_API bool AudioPedDelayedSoundStarts(AudioSound& sound, std::int16_t position, std::uint32_t timeMs);

// CAutomobile::OpenDoor (0x6A6AE0): the vehicle audio event a door's move raises (0 none). door:
// eDoors (2 front left, 3 front right); wasClosed: CDoor::IsClosed before CDoor::Open;
// closedAfter: the angle after it equals the closed angle; ratio: the ratio given to Open.
SA_CORE_API std::int32_t CarOpenDoorAudioEvent(std::int32_t door, bool wasClosed, bool closedAfter, float ratio,
                                               bool playSound);

// CAEVehicleAudioEntity::AddAudioEvent (0x4F6420) for the bonnet, boot and door events
// (0x4E..0x59): the general vehicle, collision and bullet hit banks must all be loaded; one sound
// of the vehicle general bank by the vehicle's door type, at the volume of EventVol.dat's row
// 0x4E (opening) or 0x54 (closing). The caller sets entity and position (the vehicle's). Other
// events give an empty plan.
SA_CORE_API AudioEventPlan AudioPlanVehicleDoorEvent(std::int32_t event, std::int8_t doorType,
                                                     const std::function<float(std::int32_t)>& eventVolume,
                                                     const AudioBankLoadedQuery& loaded);

// What CAEExplosionAudioEntity::AddAudioEvent reads besides its arguments.
struct AudioExplosionInputs {
    float eventVolume{};          // EventVol.dat's row of AE_EXPLOSION
    Vector3 relativeToCamera{};   // CAEAudioEnvironment::GetPositionRelativeToCamera(position)
    std::function<float(float)> distanceAttenuation;  // CAEAudioEnvironment::GetDistanceAttenuation
    std::function<bool(float)> resolveProbability;    // CAEAudioUtility::ResolveProbability
    // CAESoundManager::RequestNewSound, called for each sound as it is made: the first three
    // draw their speed variance from rand() before ResolveProbability does (0x4DCCFC..0x4DCDEF).
    std::function<void(const AudioPlayParams&)> request;
};

// CAEExplosionAudioEntity::AddAudioEvent (0x4DCBE0) for AE_EXPLOSION: the explosion bank must be
// loaded (else it is loaded and nothing sounds); three sounds at the position and two in front
// of the listener, pitched by the entity's rotating index (speedIndex, +0x7C; it starts at 0 and
// must be >= -1, below that the executable reads before its table). The caller sets entity.
SA_CORE_API AudioEventPlan AudioPlanExplosion(std::int32_t event, const Vector3& position, float volume,
                                              std::int8_t& speedIndex, const AudioExplosionInputs& in,
                                              const AudioBankLoadedQuery& loaded);

// CAEExplosionAudioEntity::UpdateParameters (0x4DCB90): a playing sound loses 1 dB per update
// down to 0 dB.
SA_CORE_API void AudioExplosionUpdateParameters(AudioSound& sound, std::int16_t position);

// CAEExplosionAudioEntity: StaticInitialise (0x5B9A60) loads the explosion bank.
class SA_CORE_API AudioExplosionEntity final : public AudioEntity {
public:
    static void StaticInitialise(AudioHardware& hardware);
    void Initialise(AudioEngine& engine) { engine_ = &engine; speedIndex_ = 0; }
    // Returns what was requested, for the host's log.
    AudioEventPlan AddAudioEvent(std::int32_t event, const Vector3& position, float volume);
    void UpdateParameters(AudioSound& sound, std::int16_t position) override {
        AudioExplosionUpdateParameters(sound, position);
    }

private:
    AudioEngine* engine_{};
    std::int8_t speedIndex_{};
};

}
