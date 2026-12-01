#pragma once

#include "SaCoreExport.h"

#include <array>
#include <cstdint>

namespace sa {

// CAEVehicleAudioEntity::UpdateGasPedalAudio (0x4F5EB0): m_GasPedalAudioRevs (CAutomobile +0x964,
// CBike +0x808) follows |m_fGasPedal|, up by at most 0.09 and down by at most 0.07 a call.
SA_CORE_API float AudioUpdateGasPedalRevs(float revs, float gasPedal);

// CAEVehicleAudioEntity::ProcessEngineDamage (0x4FAE20): the damaged engine's two loops,
// UpdateGenericVehicleSound (0x4FAD40) engine sound 9 (bank 0x8F in slot 5, sound 0x1C, roll-off
// 1) and engine sound 10 (bank 0x8A in slot 19, sound 2, roll-off 2.5). The volumes are before
// UpdateGenericVehicleSound adds m_fGeneralVehicleSoundVolume.
struct AudioEngineDamageInputs {
    float health{1000.f};       // CVehicle::m_fHealth (+0x4C0)
    bool drowning{};            // vehicleFlags.bIsDrowning (+0x42B bit 6)
    bool engineOn{};            // vehicleFlags.bEngineOn (+0x428 bit 4)
    std::int8_t soundType{};    // m_settings.m_nVehicleSoundType: the second loop only for a car (0)
    bool hasTransmission{true}; // cVehicleParams::m_pTransmission
    float speed{};              // cVehicleParams::m_fVelocity
    float maxVelocity{1.f};     // cTransmission::m_fMaxVelocity (+0x58)
    bool soundsStopped{};       // m_bSoundsStopped
};
struct AudioGenericSound {
    bool play{};                // UpdateGenericVehicleSound; otherwise the sound stops
    float speed{1.f};
    float volume{};
};
struct AudioEngineDamagePlan {
    AudioGenericSound engine;   // engine sound 9: below 650 health, never while drowning
    AudioGenericSound fire;     // engine sound 10: a car below 390 health or drowning, engine on
};
SA_CORE_API AudioEngineDamagePlan AudioPlanEngineDamage(const AudioEngineDamageInputs& in);

// CAEVehicleAudioEntity::GetVehicleDriveWheelSkidValue (0x4F5F30) and
// GetVehicleNonDriveWheelSkidValue (0x4F6000) for a wheel's tWheelState (1 spinning, 2 skidding,
// 3 fixed): gasRevs is m_GasPedalAudioRevs, speed cVehicleParams::m_fVelocity.
SA_CORE_API float AudioDriveWheelSkidValue(std::uint32_t wheelState, float gasRevs, float speed);
SA_CORE_API float AudioNonDriveWheelSkidValue(std::uint32_t wheelState, float speed, std::int8_t soundType);

// CAEVehicleAudioEntity::ProcessVehicleSkidding (0x4F8F10) for an automobile (m_nVehicleType 0,
// four wheels) or a bike (9, two wheels): the skid loop PlaySkidSound (0x4F8360) is given.
struct AudioSkidInputs {
    std::int8_t soundType{};                // m_nVehicleSoundType: 1 motorcycle, 2 bicycle, 4 heli, 5 plane
    std::uint32_t vehicleType{};            // m_nVehicleType: 0 automobile, 9 bike; others play nothing
    std::uint8_t contactWheels{};           // m_nNumContactWheels (+0x960 / bike +0x804)
    bool timeStepNonZero{true};             // CTimer::ms_fTimeStep != 0
    std::array<std::uint32_t, 4> wheelStates{}; // m_WheelStates (a bike's first two)
    std::array<float, 4> wheelCounts{};     // m_fWheelCounts (+0x7F4 / bike +0x730: lines 0 and 1)
    float gasRevs{};                        // m_GasPedalAudioRevs
    char driveType{'4'};                    // cTransmission::m_nDriveType ('4', 'F', 'R')
    float speed{};                          // cVehicleParams::m_fVelocity
    bool grass{}, longGrass{}, gravel{}, sand{}, water{}; // SurfaceInfos_c::IsAudio* of m_nContactSurface
};
struct AudioSkidPlan {
    bool touched{};                         // false: an other vehicle type returns before PlaySkidSound
    std::int16_t sound{-1};                 // the twin loop's first sound in bank slot 19; -1 none
    float speed{1.f};
    float volume{-100.f};                   // before m_fGeneralVehicleSoundVolume
};
SA_CORE_API AudioSkidPlan AudioPlanVehicleSkid(const AudioSkidInputs& in);

}
