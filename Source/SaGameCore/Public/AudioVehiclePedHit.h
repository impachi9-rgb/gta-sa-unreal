#pragma once

#include "AudioJackExplosion.h"
#include "AudioSoundManager.h"
#include "SaCoreExport.h"

#include <cstdint>
#include <functional>

// The sounds of a vehicle hitting a ped, from the gta_sa.exe 1.0 US disassembly (gta-reversed as
// the map of names only): CPed::KillPedWithCar (0x5F0360) raises AE_PED_CRUNCH, AE_PED_KNOCK_DOWN
// or AE_PED_BOUNCE on the vehicle's CAEVehicleAudioEntity, and its AddAudioEvent (0x4F6420) plays
// body hits and bone crunches of the collision bank. docs/notes/audio-vehicle-ped-hit.ru.md.
namespace sa {

class AudioEngine;

namespace audio_event {
inline constexpr std::int32_t kPedCrunch = 0x77,    // run over or knocked down (KillPedWithCar 0x5F0BBA)
                              kPedDriveOver = 0x78, // not raised by KillPedWithCar
                              kPedKnockDown = 0x79, // a light hit (0x5F1104)
                              kPedBounce = 0x7A;    // thrown onto the bonnet (0x5F0B5B)
}

// What CAEVehicleAudioEntity::AddAudioEvent reads for these events besides the event.
struct AudioVehiclePedHitInputs {
    std::int8_t soundType{};                           // tVehicleAudioSettings::m_nVehicleSoundType (+0x80)
    std::function<float(std::int32_t)> eventVolume;    // EventVol.dat's row, (float)(int8)
    AudioBankLoadedQuery loaded;                       // CAEAudioHardware::IsSoundBankLoaded
    // CAESoundManager::AreSoundsOfThisEventPlayingForThisEntity(event, this) != 0.
    std::function<bool(std::int32_t)> eventPlaying;
    std::function<std::int32_t(std::int32_t, std::int32_t)> random; // GetRandomNumberInRange<int> (0x4D9C10)
    // CAESoundManager::RequestNewSound for each sound as it is made: the first sound of 0x79 and
    // 0x7A draws its speed variance from rand() before the second sound's random id is drawn.
    std::function<void(const AudioPlayParams&)> request;
};

// CAEVehicleAudioEntity::AddAudioEvent (0x4F6420) for events 0x77..0x7A: the general vehicle,
// collision and bullet hit banks must all be loaded (the switch's gate), then the collision bank
// again. 0x77: collision sound 0x1D, at 0.94 of its pitch from the start, or at 0.8 from 40 % of
// it while a 0x77 sound of this entity still plays. 0x78: one of sounds 0x2F..0x31, tagged as
// event 0x79. 0x79 / 0x7A: sound 0x21 / 0x1F 2 dB down from the start, then one of 0x14..0x1C
// from 55 % / 25 %. Volume: EventVol.dat's row of the event, 3 dB down for a bike, 6 dB for a BMX.
// The caller sets entity and position (the vehicle's). Other events give an empty plan.
SA_CORE_API AudioEventPlan AudioPlanVehiclePedHitEvent(std::int32_t event, const AudioVehiclePedHitInputs& in);

// CAEPedAudioEntity::AddAudioEvent (0x4E2BB0), case 0x77 (0x4E2CDA), raised on the dying ped by
// CTaskComplexDie::SayDeathSample (0x630100) for a fall with blood on: EventVol.dat's row plus the
// caller's volume; with the collision bank loaded and no 0x77 sound of this entity playing,
// collision sound 0x1D (event 0x77), then, unless a 0x79 sound of the entity plays, one of
// 0x2F..0x31 (event 0x79). Both at the caller's speed, roll-off 1.5, variance 0.06, flags 0, from
// the start. The caller sets entity and position (the ped's); in.soundType is not read.
SA_CORE_API AudioEventPlan AudioPlanPedCrunchEvent(float volume, float speed, const AudioVehiclePedHitInputs& in);

// AudioPlanVehiclePedHitEvent on an engine for one entity at a position: banks, volumes, rand()
// and the sound manager are the engine's. Returns the number of sounds requested.
SA_CORE_API std::int32_t AudioVehiclePedHitEvent(AudioEngine& engine, AudioEntity& entity, std::int8_t soundType,
                                                 const Vector3& position, std::int32_t event);

// A vehicle's CAEVehicleAudioEntity for a vehicle the host keeps no full audio entity for (the
// traffic): only its settings' sound type and its position, for the ped hit events.
class SA_CORE_API AudioVehiclePedHitEntity final : public AudioEntity {
public:
    void Initialise(AudioEngine& engine, std::int32_t modelId);
    void Terminate();
    // Returns the number of sounds requested, -1 for an event that is not one of these.
    std::int32_t AddAudioEvent(std::int32_t event, const Vector3& position);

private:
    AudioEngine* engine_{};
    std::int8_t soundType_{10};
};

}
