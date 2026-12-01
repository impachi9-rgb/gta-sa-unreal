#pragma once

// The police car half of CCarAI and of CCarCtrl::GenerateOneRandomCar in gta_sa.exe 1.0 US:
// the chase mission and speed for a wanted level, the chase speed "mellowing", the ram / block /
// follow orders, who sits in a police car, and when the traffic generator makes a police car.
// docs/notes/police.ru.md. Everything is per car or per call; the caller passes the player's
// wanted level, positions and the CRT random generator.

#include "SaCoreExport.h"
#include "TimeCycle.h"  // Vector3

#include <cstdint>

namespace sa {

class CrtRandom;
struct AutoPilot;

namespace police {

// eCarMission values the police use.
namespace mission {
constexpr std::uint8_t kRamPlayerFarAway = 2, kRamPlayerClose = 3, kBlockPlayerFarAway = 4, kBlockPlayerClose = 5,
                       kBlockPlayerHandbrakeStop = 6, kRamCarFarAway = 15, kBlockCarFarAway = 17, kPoliceBike = 43,
                       kFollowCar = 52;
}

// CVehicle::IsLawEnforcementVehicle (0x6D2370): the police, SWAT, FBI and army models (not the
// police Maverick 497).
constexpr bool IsLawEnforcementVehicle(std::int32_t model) {
    switch (model) {
    case 427: case 430: case 432: case 433: case 490: case 523: case 528: case 596: case 597: case 598:
    case 599: case 601: return true;
    default: return false;
    }
}

// 0x41C9D0: 2 or 4. Levels 0, 1 and out of range: 4 without a rand() call.
SA_CORE_API std::uint8_t FindPoliceCarMissionForWantedLevel(std::int32_t wantedLevel, CrtRandom& random);
// 0x41CA40
constexpr std::uint8_t FindPoliceBikeMissionForWantedLevel() { return mission::kPoliceBike; }
// 0x41CAA0: level 0 a random 12..15, 1 -> 25, 2 -> 34, 3..6 the handling's transmission
// m_fMaxVelocity times 54, 72, 75 or 78, truncated; out of range 0.
SA_CORE_API std::int32_t FindPoliceCarSpeedForWantedLevel(std::int32_t wantedLevel, float maxVelocity,
                                                          CrtRandom& random);
// 0x41CB70: the cruise speed of a chasing police boat, 8..40 by level; out of range unchanged.
SA_CORE_API void MellowOutChaseSpeedBoat(std::int32_t wantedLevel, std::uint8_t& cruiseSpeed);

// 0x41D3D0: at one and two stars the cruise speed follows the distance to the player (on foot
// or in a vehicle); a player standing still on foot within 30 m caps it at 10.
struct MellowInputs {
    std::int32_t wantedLevel = 0;
    Vector3 carPosition{};
    Vector3 playerPosition{};         // FindPlayerCoors
    bool playerInVehicle = false;     // FindPlayerVehicle(-1, false)
    Vector3 playerPedMoveSpeed{};     // the player ped's m_vecMoveSpeed
};
SA_CORE_API void MellowOutChaseSpeed(const MellowInputs& in, std::uint8_t& cruiseSpeed);

// CCarAI::TellCarToRamOtherCar 0x41C8A0, TellCarToBlockOtherCar 0x41C900, TellCarToFollowOtherCar
// 0x41C960. The exe calls CCarCtrl::JoinCarWithRoadSystem between the target and the mission;
// the host does that (it only writes the route fields). sirenDisabled is +0x42D bit 1; siren is
// +0x428 bit 4 (bSirenOrAlarm).
SA_CORE_API void TellCarToRamOtherCar(AutoPilot& pilot, std::int32_t target, bool sirenDisabled, bool& siren);
SA_CORE_API void TellCarToBlockOtherCar(AutoPilot& pilot, std::int32_t target, bool sirenDisabled, bool& siren);
SA_CORE_API void TellCarToFollowOtherCar(AutoPilot& pilot, std::int32_t target, bool sirenDisabled, bool& siren,
                                         float followDistance);

// CCarAI::AddPoliceCarOccupants (0x41C070) by model: what to create. The exe marks the car
// (+0x42A bit 6) and does nothing on a second call; alreadyHasOccupants is that bit.
struct PoliceCarOccupants {
    bool driver = false;
    std::uint8_t passengers = 0;       // seats 0..passengers-1
    bool driverShotgun = false;        // GiveDelayedWeapon(WEAPON_SHOTGUN 25, 1000)
    bool passengerShotgun = false;
    bool copInCarTasks = false;        // CTaskComplexCopInCar for the driver and the passenger
    bool boatGunner = false;           // Predator: a passenger attached as gunner (KillPedFromBoat)
};
SA_CORE_API PoliceCarOccupants AddPoliceCarOccupants(std::int32_t model, std::int32_t wantedLevel,
                                                     bool alwaysCreatePassenger, bool alreadyHasOccupants,
                                                     CrtRandom& random);

// The police car decision at the start of CCarCtrl::GenerateOneRandomCar (0x43016A..0x43020C).
struct PoliceCarGeneration {
    std::int32_t wantedLevel = 0;
    std::int32_t numLawEnforcerCars = 0;     // 0x969098
    std::uint8_t maxCopCarsInPursuit = 0;    // CWanted +0x1A
    std::uint8_t numCopsInPursuit = 0;       // CWanted +0x18
    std::uint8_t maxCopsInPursuit = 0;       // CWanted +0x19
    std::int32_t currentArea = 0;            // CGame::currArea
    bool gangWarFighting = false;            // 0x443AC0
    std::uint32_t timeInMs = 0;
    std::uint32_t lastTimePoliceCarCreated = 0;  // 0x9690B8, written by the host on success
};
// True: ChoosePoliceCarModel(false) with the car class COPCAR (13) instead of ChooseModel.
// Two stars wait 8 s after the last police car, three stars 5 s, more stars none (unsigned
// "now > last + delay").
SA_CORE_API bool GeneratePoliceCarNow(const PoliceCarGeneration& in);
// 0x430243: a car of class 13 (COPCAR) or 24 from ChooseModel is not made while wanted.
constexpr bool RejectRandomPoliceClass(std::int32_t carClass, std::int32_t wantedLevel) {
    return (carClass == 13 || carClass == 24) && wantedLevel >= 1;
}
// 0x430263: with the LA riots active here and no "no riot cops" (0xB72959) a police car
// replaces the choice when (rand() & 0x7F) < 0x37. Calls rand() only when the riots are on.
SA_CORE_API bool RiotPoliceCar(bool laRiotsActiveHere, bool noRiotCops, CrtRandom& random);

}  // namespace police
}  // namespace sa
