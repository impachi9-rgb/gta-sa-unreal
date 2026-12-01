#pragma once

// A walking ped getting round a car in its way (gta_sa.exe 1.0 US; docs/notes/ped-avoidance.ru.md):
// CVehiclePotentialCollisionScanner (0x603720) raises CEventPotentialWalkIntoVehicle,
// CEventPotentialWalkIntoVehicle::AffectsPed (0x4AE420) and
// CEventHandler::ComputeVehiclePotentialPassiveCollisionResponse (0x4B96D0) turn it into a
// CTaskComplexWalkRoundCar, whose route (0x6544F0, 0x656BB0) the ped follows corner by corner.
// Per-ped state with explicit inputs: the ped and the car are passed in, nothing is global.

#include "PedGeometry.h"
#include "SaCoreExport.h"

#include <cstdint>

namespace sa {

// CPed::m_nMoveState values the task reads.
namespace pedmove {
constexpr std::int32_t Still = 1;
constexpr std::int32_t Walk = 4;
constexpr std::int32_t Run = 6;
}

// CVehicle::m_nVehicleSubClass values the event reads.
namespace vehiclesubclass {
constexpr std::int32_t Train = 6;
constexpr std::int32_t FakeHeli = 7;
constexpr std::int32_t FakePlane = 8;
}

// CVehiclePotentialCollisionScanner: a CTaskTimer of 500 ms (0x603720).
struct VehiclePotentialCollisionScanner {
    std::uint32_t start{};
    std::uint32_t interval{};
    bool started{};
    bool reset{};

    // The timer part of ScanForVehiclePotentialCollisionEvents: true once every 500 ms.
    SA_CORE_API bool Due(std::uint32_t timeInMs);
};

// The rest of ScanForVehiclePotentialCollisionEvents (0x60377B onwards) for a ped whose simplest
// task is a go-to task with `gotoTarget`, against the nearest car of its vehicle scanner: whether
// a CEventPotentialWalkIntoVehicle is raised. hasJustLeftCar is CPed::bHasJustLeftCar.
SA_CORE_API bool ScanForVehiclePotentialCollision(const Vector3& pedPosition, bool hasJustLeftCar,
                                                  const Vector3& gotoTarget, const pedgeometry::Entity& car,
                                                  std::int32_t carSubClass);

// CEventPotentialWalkIntoVehicle::AffectsPed (0x4AE420) for a ped that is not the player and
// has no enter-car task: walking (the event's move state is not still), alive, on foot, not
// attached, not walking round a car already, the car a real vehicle; and, when the simplest
// task is a CTaskSimpleGoToPoint, the ped's closest point of the car and the target on
// different sides of it.
struct WalkIntoVehicleQuery {
    bool alive{true};
    bool inVehicle{};
    bool attached{};
    std::int32_t eventMoveState{pedmove::Walk};
    bool walkingRoundCar{};         // a CTaskComplexWalkRoundCar is active
    bool goToPoint{true};           // the simplest active task is TASK_SIMPLE_GO_TO_POINT
    Vector3 goToTarget{};
    std::int32_t carSubClass{};
};
SA_CORE_API bool WalkIntoVehicleAffectsPed(const WalkIntoVehicleQuery& query, const Vector3& pedPosition,
                                           const pedgeometry::Entity& car);

// CTaskComplexWalkRoundCar (0x6541B0) as far as a walking ped uses it.
struct WalkRoundCar {
    enum class SubTask : std::uint8_t { None, AchieveHeading, FollowRoute };

    std::int32_t moveState{pedmove::Walk};   // +0xC
    bool goingForDoor{};                     // +0xD bit 0
    bool firstSubTaskNeedsCreating{};        // +0xD bit 1 (SetNewVehicle)
    std::int32_t routeSide{};                // +0xD bits 2..5: the side ComputeRouteRoundEntityBoundingBox took
    std::int32_t forceDirection{};           // +0xE, a signed nibble
    Vector3 target{};                        // +0x10
    std::int32_t vehicle{-1};                // +0x1C, the host's handle
    pedgeometry::PointRoute route;           // +0x20
    // +0x24: the CTaskTimer that ends the route after 15 s (20 s walking).
    std::uint32_t timerStart{}, timerInterval{};
    bool timerStarted{};
    // +0x30..0x50: where the car was when the route was made.
    Vector3 carPosition{}, carForward{}, carRight{};
    SubTask subTask{SubTask::None};
    float heading{};                         // CTaskSimpleAchieveHeading's target

    // ComputeRouteRoundSmallCar (0x6544F0): the route; returns the ped's distance outside the
    // box side it is on.
    SA_CORE_API float ComputeRouteRoundSmallCar(const Vector3& pedPosition, const pedgeometry::Entity& car,
                                                const pedgeometry::LineOfSight& lineOfSight);
    // ComputeRouteRoundBigCar (0x656BB0): by the closest surface points of the ped and the target.
    SA_CORE_API float ComputeRouteRoundBigCar(const Vector3& pedPosition, const pedgeometry::Entity& car,
                                              const pedgeometry::LineOfSight& lineOfSight);
    // CreateFirstSubTask (0x658200): the route, then either straight onto it or first turned to
    // its first point. SubTask::None when there is no route (the task ends at once).
    SA_CORE_API SubTask CreateFirstSubTask(const Vector3& pedPosition, const Vector3& pedForward,
                                           const pedgeometry::Entity& car, bool bigCar, std::uint32_t timeInMs,
                                           const pedgeometry::LineOfSight& lineOfSight);
    // ControlSubTask (0x654370) for a ped that is not the player: false when the subtask is to be
    // aborted (the car moved or turned, or the route ran out of time); the task then ends.
    SA_CORE_API bool ControlSubTask(const Matrix* carMatrix, std::uint32_t timeInMs);
};

} // namespace sa
