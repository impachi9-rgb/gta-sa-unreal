#pragma once

#include "ColModel.h"
#include "Collision.h"
#include "HandlingData.h"
#include "PedGeometry.h"
#include "PedPhysics.h"
#include "PedReactions.h"
#include "SaCoreExport.h"

#include <array>
#include <span>
#include <cstdint>
#include <functional>
#include <vector>

// Taking a car that has somebody in it, from the gta_sa.exe 1.0 US disassembly (gta-reversed as
// the map of names only): which door the ped goes to (CCarEnterExit::GetNearestCarDoor and what
// it calls), whether the seat behind it must be emptied first (IsCarSlowJackRequired,
// ComputeSlowJackedPed), the anims of the slow pull-out for both peds, who else leaves, and what
// the ped pulled out does next (CEventHandler::ComputeDraggedOutCarResponse).
// docs/notes/carjack.ru.md.
namespace sa {

// The door nodes of CCarEnterExit (eCarNodes of an automobile; 18 is the bike's jump-on).
namespace car_door {
inline constexpr std::int32_t None = 0, RightFront = 8, RightRear = 9, LeftFront = 10, LeftRear = 11, JumpOn = 18;
}

// Who sits in a seat, as the door choice reads it about the ped that wants in.
struct CarSeatOccupant {
    bool present{};
    bool dontDragMeOutCar{};    // CPed::bDontDragMeOutCar (+0x46C bit 29)
    bool inSameGroupAsPed{};    // CPedGroups::AreInSameGroup with the entering ped (0x5F7F40)
    bool getOutOfCarAnimFlag{}; // +0x470 bit 23: MakeUndraggedPassengerPedsLeaveCar skips the ped
};

// What CCarEnterExit reads of the vehicle (CVehicle, its CVehicleModelInfo and cHandlingDataMgr
// entry), as values.
struct CarDoorVehicle {
    Matrix matrix;                      // CPlaceable::m_matrix, with the position
    std::int32_t modelIndex{};          // +0x22
    std::int32_t vehicleType{};         // +0x590: 0 automobile, 5 boat, 6 train, 9 bike
    std::int32_t vehicleSubType{};      // +0x594: 1 monster truck, 2 quad, 4 plane, 10 BMX
    std::int32_t modelInfoType{};       // CVehicleModelInfo +0x3C: 5 is a boat model
    // CVehicleModelInfo::m_pVehicleStruct: the front seat dummy (+0x30; +0 for a boat model, which
    // the exe reads instead) and the back seat dummy (+0x3C).
    Vector3 frontSeat{}, backSeat{};
    std::uint32_t modelFlags{};         // handling +0xCC (0x200 tandem seats, 0x8000 force door check)
    std::uint8_t animGroup{};           // handling +0xDE
    float seatOffsetDistance{};         // handling +0xD4
    // CVehicleAnimGroup::ComputeAnimDoorOffsets (0x6E3D10) of the anim group: 0 the front doors
    // (CAR_getin_LHS), 1 the rear doors (CAR_getin_LHS_1), 2 the jump-in (CAR_jumpin_LHS).
    std::array<Vector3, 3> doorOffsets{};
    float heightAboveRoad{};            // the vtable +0xD4 call (CAutomobile::GetHeightAboveRoad)
    // The col model's bounding box max corner: CBike::GetCorrectedWorldDoorPosition (0x6BF230)
    // reads its z and x for a bike's doors.
    Vector3 boxMax{};
    bool isBus{}, isLowVehicle{};       // vehicle flags +0x429 bits 1 and 3
    std::uint8_t gettingInFlags{}, gettingOutFlags{}; // +0x486 / +0x487
    std::int32_t createdBy{};           // +0x4A4: 2 a mission vehicle
    bool towing{};                      // m_pVehicleBeingTowed (+0x4C8)
    bool hasLeftFrontDoorNode{}, hasRightFrontDoorNode{}; // CAutomobile::m_aCarNodes[10] / [8]
    std::uint8_t passengerSeats{};      // m_nMaxPassengers (+0x488)
    CarSeatOccupant driver;             // m_pDriver (+0x460)
    std::array<CarSeatOccupant, 8> passengers{}; // m_apPassengers (+0x464)
};

// What TestSphereAgainstWorld (0x569E20) found, and of it what IsRoomForPedToLeaveCar reads.
struct CarDoorSphereHit {
    bool hit{};
    std::int32_t modelIndex{-1};
    bool isVehiclesAttachedEntity{}; // the entity is the car's +0xFC
};

// The world queries the door choice makes, in the order it makes them. Every callback must be set.
struct CarDoorWorld {
    // CWorld::GetIsLineOfSightClear(a, b, buildings, objects) (0x56A490).
    std::function<bool(const Vector3& from, const Vector3& to)> lineOfSightClear;
    // CWorld::TestSphereAgainstWorld(centre, 0.35, the car ignored, buildings, vehicles, objects).
    std::function<CarDoorSphereHit(const Vector3& centre, float radius, bool buildings)> testSphere;
    // CWorld::ProcessVerticalLine(from, toZ, buildings, objects) (0x5674E0): on a hit colZ is the
    // colpoint's z; without one colZ is left as it was.
    std::function<bool(const Vector3& from, float toZ, float& colZ)> verticalLine;
    // CCarEnterExit::IsPathToDoorBlockedByVehicleCollisionModel (0x651210), asked only of a car
    // towing a trailer (not ported; the host has no trailers).
    std::function<bool(const Vector3& door)> pathToDoorBlocked;
};

// CCarEnterExit::IsPathToDoorBlockedByVehicleCollisionModel (0x651210): in the car's frame, the
// flat line from the ped to the door at the ped's height crosses one of the car's collision
// spheres (each at the ped's height). The AT-400 (model 577) is never blocked.
SA_CORE_API bool IsPathToDoorBlockedByVehicleCollisionModel(const Vector3& pedPosition, const Matrix& vehicle,
                                                            std::int32_t modelIndex,
                                                            std::span<const ColSphere> spheres, const Vector3& door);

// CTaskComplexGoToCarDoorAndStandStill as CTaskComplexEnterCar::CreateSubTask builds it (0x63E351):
// the target radius 0.5, the slow-down distance 4, the range 50 m and the time 30000 ms
// (0x86EC30..0x86EC3C); CTaskSimpleGoToPoint to the door with "move towards the target" (flag 1).
namespace go_to_car_door {
inline constexpr float kTargetRadius = 0.5f, kSlowDownDistance = 4.0f, kMaxSeekDistance = 50.0f;
inline constexpr std::int32_t kMaxSeekTimeMs = 30000;
// CreateNextSubTask (0x64D2B0): the walk counts as arrived when the ped's height is within 3 m
// of the door's (0x858B3C).
inline constexpr float kArrivedHeight = 3.0f;
}

// CTaskComplexGoToCarDoorAndStandStill's walk round the car (bug 35): CreateFirstSubTask
// (0x64D440) takes it when IsPathToDoorBlockedByVehicleCollisionModel says the car's own spheres
// are in the way; CreateSubTask (0x64A76D) makes it a CTaskComplexFollowPointRoute (0x389) with
// the target radius 0.5 and slow-down distance 5 (0x86FC98, 0x86FC9C). ControlSubTask
// (0x64A9F6..0x64AA9F) goes straight to the door (900) once the way is clear and makes the route
// again when the door moved more than 0.01 (0x86EC40); CreateNextSubTask (0x64D3F8) walks
// straight to the door when the route is done.
namespace go_to_car_door {
inline constexpr float kRouteTargetRadius = 0.5f, kRouteSlowDownDistance = 5.0f, kRouteDoorMoved = 0.01f;
}

// CTaskComplexGoToCarDoorAndStandStill::ComputeRouteToDoor (0x645910): the ped's position and the
// door, each taken onto the plane of the car's box side it lies against (ComputeEntityHitSide
// 0x5F3AC0, ComputeEntityBoundingBoxPlanes 0x5F3660 at the ped's height), with the corners
// ComputeRouteRoundEntityBoundingBox (0x5F3DD0, no forced side) finds between them: at most 8 points.
SA_CORE_API pedgeometry::PointRoute ComputeRouteToDoor(const Vector3& pedPosition, const pedgeometry::Entity& vehicle,
                                                       const Vector3& door,
                                                       const pedgeometry::LineOfSight& lineOfSight);

// CTaskComplexGoToCarDoorAndStandStill::IsVehicleInRange (0x6458A0): the car is closer than the
// task's range (squared distance in 3D).
SA_CORE_API bool IsVehicleInRange(const Vector3& vehicle, const Vector3& ped, float maxSeekDistance);

// CCarEnterExit::GetPositionToOpenCarDoor (0x64E740): where a ped stands to open a door, in the
// world. A bike's doors 8..11 go through CBike::GetCorrectedWorldDoorPosition (0x64EA16..0x64EC5B);
// its jump-on (18) takes the jump-in offset straight off the front seat (0x64E7A0..0x64E812).
SA_CORE_API Vector3 GetPositionToOpenCarDoor(const CarDoorVehicle& vehicle, std::int32_t door);

// CCarEnterExit::IsRoomForPedToLeaveCar (0x6504C0): a clear line from the seat out past the door,
// no vehicle or object at the door, no ceiling right above it and ground below. offset is the
// anim offset a ped pulled out lands at (ms_vecPedQuickDraggedOutCarAnimOffset), or null.
SA_CORE_API bool IsRoomForPedToLeaveCar(const CarDoorVehicle& vehicle, std::int32_t door, const Vector3* offset,
                                        const CarDoorWorld& world);

// CCarEnterExit::ms_vecPedQuickDraggedOutCarAnimOffset, set by SetAnimOffsetForEnterOrExitVehicle
// (0x64F860) from three constants (0x64F8D9).
SA_CORE_API Vector3 PedQuickDraggedOutCarAnimOffset();

// What GetNearestCarDoor reads of the entering ped.
struct CarDoorPed {
    Vector3 position{};
};

// CCarEnterExit::GetNearestCarDoor (0x6528F0): door is in and out (a door already chosen is kept
// while there is room at it), position is set with it. A bike chooses between its left (10) and
// right (8) side as a car does (bug 214). Motorbikes and quads (not the BMX) first try the jump-on
// (18) for a ped running up behind them (0x652955..0x652A6A); that test is not ported and such a
// vehicle goes on to the side doors (jumpOnSkipped tells the caller).
SA_CORE_API bool GetNearestCarDoor(const CarDoorPed& ped, const CarDoorVehicle& vehicle, const CarDoorWorld& world,
                                   Vector3& position, std::int32_t& door, bool* jumpOnSkipped = nullptr);

// CCarEnterExit::IsCarDoorInUse (0x64EC90): either door has its bit in the getting in or out flags.
SA_CORE_API bool IsCarDoorInUse(std::uint8_t gettingInFlags, std::uint8_t gettingOutFlags, std::int32_t door,
                                std::int32_t otherDoor);

// The seat a door leads to as CCarEnterExit counts them: -1 the driver, 0..7 a passenger, -2 none.
inline constexpr std::int32_t kNoSeat = -2;
// CCarEnterExit::ComputeSlowJackedPed (0x64F070): whose seat the door opens onto (kNoSeat for
// another door). IsCarSlowJackRequired (0x64EF70): somebody sits there.
SA_CORE_API std::int32_t ComputeSlowJackedSeat(const CarDoorVehicle& vehicle, std::int32_t door);
SA_CORE_API bool IsCarSlowJackRequired(const CarDoorVehicle& vehicle, std::int32_t door);
// CCarEnterExit::ComputePassengerIndexFromCarDoor (0x64F1E0): -1 for a door with no passenger seat.
SA_CORE_API std::int32_t ComputePassengerIndexFromCarDoor(const CarDoorVehicle& vehicle, std::int32_t door);
// CCarEnterExit::ComputeTargetDoorToExit (0x64F110) of the ped in seat (-1 the driver); a seat
// that is empty compares unequal to every slot, as a ped outside the car does in the exe.
SA_CORE_API std::int32_t ComputeTargetDoorToExit(const CarDoorVehicle& vehicle, std::int32_t seat);
// CCarEnterExit::MakeUndraggedPassengerPedsLeaveCar (0x64F540): the passengers other than the
// one pulled out, each with the door CEventPassengerLeavesCar... sends it to (seat, door), in seat order.
struct CarLeavingPassenger {
    std::int32_t seat{};
    std::int32_t door{};
};
SA_CORE_API std::vector<CarLeavingPassenger> MakeUndraggedPassengerPedsLeaveCar(const CarDoorVehicle& vehicle,
                                                                              std::int32_t draggedSeat);

// CVehicleAnimGroup::GetGroup (0x6E3B00): the first or second anim group of the vehicle's
// anim group for one of the car anims, by the bit the anim reads in the group's flags.
SA_CORE_API std::int32_t VehicleAnimGroupForAnim(const VehicleAnimationGroup& group, std::int32_t animId);

// The anims of the slow pull-out: CTaskSimpleCarSlowDragPedOut::ComputeAnimID (0x648100) for the
// ped who pulls (CAR_pulloutL_LHS 364 / _RHS 365, the bike's 366), CTaskSimpleCarSlowBeDraggedOut
// ::ComputeAnimID (0x648330) for the one pulled (CAR_jackedLHS 378 / RHS 379). -1 for another door.
namespace car_jack_anim {
inline constexpr std::int32_t PullOutLhs = 364, PullOutRhs = 365, PullOutBike = 366, JackedLhs = 378, JackedRhs = 379,
    GetUpFront = 0x9A;
}
SA_CORE_API std::int32_t SlowDragPedOutAnim(std::int32_t door);
SA_CORE_API std::int32_t SlowBeDraggedOutAnim(std::int32_t door);

// CTaskSimpleCarSetPedSlowDraggedOut::ProcessPed (0x64C220): where the pulled-out ped stands when
// its anim ends. Its matrix moved, in its own axes and flat, by the jacked anim's last root
// offset (ComputeAnimDoorOffsets 5 for CAR_jackedLHS, 6 for RHS) less the first root offset of
// the get-up anim (ms_vecPedGetUpAnimOffset, anim 0x70 of group 0); CPedPlacement::FindZCoorForPed
// then sets z and the heading becomes the car's.
SA_CORE_API Vector3 SlowDraggedOutPosition(const Matrix& ped, const Vector3& jackedOffset, const Vector3& getUpOffset);

// CTaskSimpleCarSlowBeDraggedOut::ProcessPed (0x64E1B5..0x64E21D): once the jacked anim is over,
// the pulled ped lies in FLOOR_HIT_F (39) when that association has flag 0x800 (bit 11 of +0x2E,
// read in StartAnim 0x64C1FA), else FLOOR_HIT (36), both of group 0 blended in at 1000.
SA_CORE_API std::int32_t SlowBeDraggedOutFloorAnim(std::uint16_t jackedAnimFlags);

// CTaskComplexCarSlowBeDraggedOutAndStandUp::CreateNextSubTask (0x6488F0) after
// TASK_COMPLEX_CAR_SLOW_BE_DRAGGED_OUT (0x337). CTaskSimpleCarSetPedSlowDraggedOut has already
// set PEDSTATE_IDLE, so for a ped pulled out of a car the health decides: CPed::IsAlive (state not
// DIE 0x36 / DEAD 0x37) and m_fHealth (+0x540) not <= 0.0 (FCOMP, TEST AH,0x41, JNP: a NaN health
// gets up) gives CTaskComplexGetUpAndStandStill; otherwise CEventDeath(false) joins the ped's
// event group (its response, CEventHandler::ComputeDeathResponse 0x4B9400, is CTaskSimpleDead
// with the event's time) and the task ends. Bug 200: a driver killed in the seat stays dead.
enum class SlowBeDraggedOutNext : std::uint8_t { GetUpAndStandStill, Death };
SA_CORE_API SlowBeDraggedOutNext CarSlowBeDraggedOutNext(std::uint8_t pedState, float health);

// CEventDraggedOutCar (0x4AD250): type 7, priority 40 (0x4AD320), not temporary.
inline constexpr std::int32_t kDraggedOutCarEvent = 7;
inline constexpr std::int32_t kDraggedOutCarPriority = 40;

// CEventHandler::ComputeDraggedOutCarResponse (0x4BCC30) for a ped that is not the player.
struct DraggedOutCarInputs {
    bool vehicleExists{true};
    std::uint8_t vehicleAnimGroup{};
    bool pedIsDriverOrFrontPassenger{}; // the ped is still the car's driver or passenger 0
    bool carjackerExists{true};
    bool carjackerIsPlayer{true};
    bool wasDriver{true};               // CEventDraggedOutCar +0x1C
    bool killTaskAppropriate{};         // CEventHandler::IsKillTaskAppropriate (0x4BAFF0)
};
struct DraggedOutCarResponse {
    // The task the handler makes: ped_task values (911 CTaskComplexSmartFleeEntity, 1000 a
    // sequence ending in CTaskComplexKillPedOnFoot, ...), 200 for none.
    std::int32_t task{200};
    PedResponse response;          // the ported part: the flee from the carjacker
    bool leaveCarFirst{};          // a CTaskComplexLeaveCar comes first in a sequence
    bool shakeFistFirst{};         // the sequence first faces the carjacker and shakes a fist
    bool standStillFirst{};        // ... or stands still 500..1500 ms instead (rand() & 0x3FF < 0x201)
    bool thenGetBackIn{};          // the sequence ends getting back in (driver) or as passenger
    bool says{};                   // CPed::Say(0x78)
};
SA_CORE_API DraggedOutCarResponse ComputeDraggedOutCarResponse(const PedReactionEvent& event,
                                                               const DraggedOutCarInputs& in, CrtRandom& random);

// CEventPedEnteredMyVehicle (0x4AEAC0): type 17, priority 39 (0x4AEB80), what
// MakeUndraggedPassengerPedsLeaveCar gives every passenger left in the car.
inline constexpr std::int32_t kPedEnteredMyVehicleEvent = 17;

// CEventHandler::ComputePedEnteredVehicleResponse (0x4C1590) for a passenger still in the car.
struct PedEnteredVehicleInputs {
    std::uint8_t vehicleAnimGroup{};
    bool carjackerIsPlayer{true};
    bool playerWantedCheck{};      // func 0x464D50 for a player carjacker (task 708 only)
    bool killTaskAppropriate{};    // CEventHandler::IsKillTaskAppropriate (0x4BAFF0)
};
struct PedEnteredVehicleResponse {
    enum class Kind : std::uint8_t {
        None,
        Flee,                // CTaskComplexSmartFleeEntity from the carjacker (anim group 15)
        LeaveCar,            // 704 CTaskComplexLeaveCar(vehicle, door, delay, 0, 1)
        LeaveCarAndFlee,     // 706 / 708 / 1000: CTaskComplexLeaveCarAndFlee from the car's position
        LeaveCarAndWander,   // 707 CTaskComplexLeaveCarAndWander
        ScreamInCarThenLeave,// 708 CTaskComplexScreamInCarThenLeave
        KillPedOnFoot,       // 1000 with the kill task appropriate
        DestroyCar,          // 1003
        KillCriminal,        // 1105 of a carjacker that is no player
    };
    Kind kind{Kind::None};
    std::int32_t task{200};
    std::int32_t delay{};          // the leave's delay, CGeneral::GetRandomNumberInRange(300, 600)
    PedResponse flee;              // the ported part of Flee
};
SA_CORE_API PedEnteredVehicleResponse ComputePedEnteredVehicleResponse(const PedReactionEvent& event,
                                                                       const PedEnteredVehicleInputs& in,
                                                                       CrtRandom& random);

// CEventGroup::Add (0x4AB420) of an event with an editable response, as PedIntelligence::
// AddReactionEvent takes it: the three ComputeResponseTaskOfType decisions (0x4B5730), each taking
// its rand(), then ComputeResponseTaskType (0x4B56C0) avoiding those three tasks.
SA_CORE_API std::int32_t DecideEditableEventTask(const PedDecisionMakers& decisions, const PedReactionProfile& ped,
                                                 std::int32_t pedType, std::int32_t eventType, bool sourceIsPed,
                                                 std::int32_t sourcePedType, bool inVehicle, CrtRandom& random);

// CCarEnterExit::IsPlayerToQuitCarEnter (0x64F240): whether the player's input breaks off
// CTaskComplexEnterCar. The pad values are the ones CPlayerPed::GetPadFromPlayer's pad gives
// (GetPedWalkUpDown 0x53FD30, GetPedWalkLeftRight 0x53FC90, MeleeAttackJustDown(0) 0x540390;
// the melee query is made only for the subtasks that read it). subTaskType is the enter task's
// current subtask (eTaskType; -1 for none).
struct PlayerQuitCarEnterInputs {
    Matrix vehicle;                   // the car's matrix (right, forward, up, position)
    bool vehicleOnFire{};             // CVehicle::m_pFire (+0x490)
    Vector3 pedPosition;
    float pedCurrentRotation{};       // CPed::m_fCurrentRotation (+0x558)
    std::int32_t subTaskType{-1};
    std::int32_t timeInMs{};          // CTimer::m_snTimeInMilliseconds
    std::int32_t enterStartMs{};      // CTaskComplexEnterCar::m_EnterCarStartTime
    float cameraOrientation{};        // TheCamera.m_fOrientation (0xB6F178)
    std::int16_t disablePlayerControls{};
    std::int16_t walkUpDown{};
    std::int16_t walkLeftRight{};
    std::int8_t meleeAttackJustDown{};
};
// Whether the subtask is one of those that read MeleeAttackJustDown and skip the 500 ms wait
// (0x64F2A3: leave car, open door, open locked door, pick up bike, quick and slow drag out).
SA_CORE_API bool PlayerQuitCarEnterReadsMelee(std::int32_t subTaskType);
SA_CORE_API bool IsPlayerToQuitCarEnter(const PlayerQuitCarEnterInputs& in);

// The eTaskType values of CTaskComplexEnterCar's subtasks the host plays.
namespace enter_car_task {
constexpr std::int32_t GoToCarDoorAndStandStill = 800;
constexpr std::int32_t CarAlign = 801;
constexpr std::int32_t CarOpenDoorFromOutside = 802;
constexpr std::int32_t BikePickUp = 804;
constexpr std::int32_t CarCloseDoorFromInside = 805;
constexpr std::int32_t CarGetIn = 807;
constexpr std::int32_t CarShuffle = 808;
constexpr std::int32_t CarSlowDragPedOut = 820;
// CTaskComplexEnterCar::ControlSubTask (0x63AA03): these subtasks end at once when the player quits.
constexpr bool EndsAtOnceOnQuit(std::int32_t type) { return type == 800 || type == 200 || type == 0x2CB || type == 0x32A; }
}

}
