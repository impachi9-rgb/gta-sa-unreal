#pragma once

#include "CarAI.h"
#include "SaCoreExport.h"
#include "VehicleHorn.h"

#include <array>
#include <cstdint>
#include <functional>

namespace sa {

struct PathArea;

// The horn decisions of an AI vehicle in gta_sa.exe 1.0 US. CCarCtrl sets the autopilot's
// bHonkAtCar (SlowCarDownForOtherCar, 0x42D31E) and bHonkAtPed (SlowCarDownForPedsSectorList,
// 0x4258C6) while it slows the car down; CAutomobile::ProcessAI clears both first (0x6B4811).
struct CarHornResult {
    bool hornStarted{};   // the horn counter was set to 45
    bool driverSays{};    // the driver's CPed::Say(CTX_GLOBAL_BLOCKED = 0x16)
};

struct SA_CORE_API CarHorn {
    // CVehicle::CanUpdateHornCounter: no car alarm sounding, or the car is wrecked.
    static bool CanUpdateHornCounter(const VehicleHorn& horn, std::uint8_t status);
    // CAutomobile::PlayCarHorn (0x6A3770): a random pause (the horn timer) between honks; each honk
    // runs the counter 45 steps, sometimes with the driver's complaint instead or as well.
    // status: m_nStatus. hasDriver: m_pDriver. rand: the CRT rand() it draws at most once.
    static CarHornResult PlayCarHorn(VehicleHorn& horn, std::uint8_t status, bool hasDriver, bool honkAtCar,
                                     const std::function<int()>& rand);
    // CAutomobile::HasCarStoppedBecauseOfLight (0x44D520, code at 0x156E9C0): a STATUS_SIMPLE or
    // STATUS_PHYSICS car whose link to the next node, or from the previous node, carries a
    // traffic light.
    static bool HasCarStoppedBecauseOfLight(const std::array<PathArea, 64>& areas, const AutoPilot& pilot,
                                            std::uint8_t status);
    // CAutomobile::PlayHornIfNecessary (0x6A3820).
    static CarHornResult PlayHornIfNecessary(const std::array<PathArea, 64>& areas, VehicleHorn& horn,
                                             const AutoPilot& pilot, std::uint8_t status, bool hasDriver,
                                             const std::function<int()>& rand);
    // CAutomobile::ReduceHornCounter (0x6A29A0).
    static void ReduceHornCounter(VehicleHorn& horn);
};

}
