#pragma once

#include "AudioSoundManager.h"
#include "SaCoreExport.h"

#include <cstdint>
#include <functional>
#include <vector>

// The sounds of a bicycle (eAEVehicleSoundType AE_BMX), from the gta_sa.exe 1.0 US disassembly
// (gta-reversed as the map of names only): CAEVehicleAudioEntity::ProcessPlayerBicycle (0x500040),
// ProcessDummyBicycle (0x4FFDC0), PlayBicycleSound (0x4F9710) and GetBaseVolumeForBicycleTyre
// (0x4F60B0). Three sounds: the wheels rolling (engine sound 1, the dummy bank's sound 0, its
// pitch rising with speed and the rider's lean), the freewheel ticking (sound 2, sound 1 of the
// slot, heard only while the rider does not pedal) and the chain clang when pedalling starts
// again (sound 3, from the collision bank). docs/notes/collision-audio.ru.md.
namespace sa {

// The executable keeps these four as statics shared by every bicycle.
struct AudioBicycleShared {
    float chainTimer{};          // 0xB6BACC: set to 6 when the cranks pass zero while pedalling hard
    float prevCrankAngle{};      // 0xB6BAD0: the player's bicycle's crank angle last frame
    bool playerFreewheeling{};   // 0xB6BAC9
    bool dummyFreewheeling{};    // 0xB6BAC8
};

// What the two functions read from the vehicle and its params.
struct AudioBicycleInputs {
    float speed{};               // tVehicleParams::Speed (+0x1C)
    float maxVelocity{1.f};      // the transmission's m_fMaxVelocity (+0x58)
    std::uint8_t contactWheels{}; // CBike::m_nNoOfContactWheels (+0x804)
    float leanAngle{};           // CBike +0x648, the ride anim lean (AudioVehicleState::bikeLeanAngle)
    float controlPedaling{};     // CBmx::m_fControlPedaling (+0x818)
    float crankAngle{};          // CBmx::m_fCrankAngle (+0x820)
    bool freewheeling{};         // CBmx::m_bIsFreewheeling (+0x834)
    float generalVolume{};       // m_fGeneralVehicleSoundVolume (+0xD8)
};

// One PlayBicycleSound call.
struct AudioBicycleSoundCall {
    std::int16_t type{};         // engine sound 1, 2 or 3
    std::int16_t slot{};
    std::int16_t sfx{};
    float volume{};
    float speed{};
};

// The calls ProcessPlayerBicycle / ProcessDummyBicycle make once their bank is there; the shared
// statics move on as they do.
SA_CORE_API std::vector<AudioBicycleSoundCall> AudioPlanBicycle(AudioBicycleShared& shared, const AudioBicycleInputs& in,
                                                                bool player, std::int16_t slot);
// GetBaseVolumeForBicycleTyre (0x4F60B0): 0, 0.3, 0.45, 0.85, 1 at 0, 0.1, 0.2, 0.5, 1.0001.
SA_CORE_API float AudioBicycleTyreVolume(float ratio);

// What PlayBicycleSound asks of the vehicle entity and the game.
class AudioBicycleSink {
public:
    virtual ~AudioBicycleSink() = default;
    virtual bool IsSoundBankLoaded(std::int16_t bank, std::int16_t slot) = 0;
    virtual std::int32_t RandomInt(std::int32_t min, std::int32_t max) = 0;     // 0x4D9C10
    virtual bool HasEngineSound(std::int16_t type) = 0;                          // m_EngineSounds[type]
    virtual void SetEngineSound(std::int16_t type, float volume, float speed) = 0;
    // RequestNewSound of the sound as PlayBicycleSound made it (entity and the vehicle's position
    // set by the sink), stored as engine sound `type`.
    virtual void PlayEngineSound(std::int16_t type, const AudioPlayParams& params) = 0;
};

// The entity's banks: the dummy bank and its slot (+0xDC, +0xE0) and the player bank (+0xDE).
struct AudioBicycleBanks {
    std::int16_t dummyBank{-1};
    std::int16_t dummySlot{-1};
    std::int16_t playerBank{-1};
};

// The bank checks at the head of the two functions.
class AudioBicycleSlots {
public:
    virtual ~AudioBicycleSlots() = default;
    virtual bool IsSoundBankLoaded(std::int16_t bank, std::int16_t slot) = 0;
    virtual std::int16_t RequestBankSlot(std::int16_t bank) = 0;           // 0x4F4D10
    virtual std::int16_t DummySlotBank(std::int16_t index) = 0;            // s_DummyEngineSlots[index].bank
};
// ProcessPlayerBicycle waits for the dummy bank in its slot; ProcessDummyBicycle first asks for a
// slot and, when another bank took it, asks again and resets m_nEngineState (+0xA9). False: no
// sound this frame.
SA_CORE_API bool AudioBicycleBankReady(AudioBicycleBanks& banks, std::uint8_t& engineState, bool player,
                                       AudioBicycleSlots& slots);

// CAEVehicleAudioEntity::PlayBicycleSound (0x4F9710).
SA_CORE_API void AudioPlayBicycleSound(const AudioBicycleBanks& banks, AudioBicycleSink& sink,
                                       const AudioBicycleSoundCall& call);

}
