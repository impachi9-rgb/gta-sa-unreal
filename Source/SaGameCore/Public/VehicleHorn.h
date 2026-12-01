#pragma once

#include <cstdint>

namespace sa {

// CVehicle's horn fields of gta_sa.exe 1.0 US: m_nHornCounter (+0x514), m_nHornPattern (+0x518),
// m_nCarHornTimer (+0x519) and m_nAlarmState (+0x45C). The AI's CAutomobile::PlayCarHorn sets the
// counter to 45 and the vehicle's ProcessControl counts it down once per step; the audio entity
// (AudioGetHornState) plays the horn while it runs.
struct VehicleHorn {
    std::uint32_t hornCounter{};
    std::uint8_t hornPattern{};
    std::uint8_t carHornTimer{};
    std::int16_t alarmState{};
};

}
