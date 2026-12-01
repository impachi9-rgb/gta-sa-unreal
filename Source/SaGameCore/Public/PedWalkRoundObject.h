#pragma once

// A walking ped getting round an object in its way, and the ped's own response to touching a car
// or an object (gta_sa.exe 1.0 US; docs/notes/ped-avoidance.ru.md, bug 247):
//
// * CObjectPotentialCollisionScanner (0x606890) raises CEventPotentialWalkIntoObject,
//   CEventPotentialWalkIntoObject::AffectsPed (0x4B4950) and
//   CEventHandler::ComputeObjectCollisionPassiveResponse (0x4BBB90) answer it with a
//   CTaskComplexWalkRoundObject (0x655020), whose route (0x6551D0) the ped follows.
// * The object case of CCollisionEventScanner::ScanForCollisionEvents (0x604F70) raises
//   CEventObjectCollision for a light touch; CEventObjectCollision::AffectsPed (0x4ACE30) and
//   CEventHandler::ComputeObjectCollisionResponse (0x4B92B0) answer it with the same task.
// * The vehicle case of the same scanner raises CEventVehicleCollision for a slow vehicle
//   (0x604ACA, CarHitsPed.h); CEventVehicleCollision::AffectsPed (0x4B2EE0) and
//   CEventHandler::ComputeVehicleCollisionResponse (0x4BD6A0) answer it, for a walking ped with a
//   CTaskComplexWalkRoundCar (PedWalkRoundCar.h).
//
// Ported from the executable's instructions; gta-reversed served as a name map only (its
// ComputeVehicleCollisionResponse compares the squared speed and reads the move state from the
// wrong field, its ComputeObjectCollisionResponse adds a bInVehicle test the executable does not
// make, and its CEventPotentialWalkIntoObject::AffectsPed misses the 0x3AB task test).

#include "ColModel.h"
#include "PedGeometry.h"
#include "PedWalkRoundCar.h"
#include "SaCoreExport.h"

#include <cstdint>

namespace sa {

// The task types the functions below compare (CTask::GetTaskType).
namespace tasktype {
constexpr std::int32_t StandStill = 0xCB;               // TASK_SIMPLE_STAND_STILL
constexpr std::int32_t HitPedWithCar = 0x1F9;           // TASK_COMPLEX_HIT_PED_WITH_CAR
constexpr std::int32_t WalkRoundCar = 0x1FC;            // TASK_COMPLEX_WALK_ROUND_CAR
constexpr std::int32_t WalkRoundObject = 0x1FE;         // TASK_COMPLEX_WALK_ROUND_OBJECT
constexpr std::int32_t GoToPoint = 0x384;               // TASK_SIMPLE_GO_TO_POINT
constexpr std::int32_t AchieveHeading = 0x386;          // TASK_SIMPLE_ACHIEVE_HEADING
constexpr std::int32_t GoToPointAndStandStill = 0x387;  // TASK_COMPLEX_GO_TO_POINT_AND_STAND_STILL
constexpr std::int32_t FollowPointRoute = 0x389;        // TASK_COMPLEX_FOLLOW_POINT_ROUTE
constexpr std::int32_t AvoidEntity = 0x3AB;             // TASK_COMPLEX_AVOID_ENTITY
}

// CObject::m_nObjectFlags (+0x140) bits the scanner reads.
namespace objectflag {
constexpr std::uint32_t Pickup = 0x1;     // bIsPickup
constexpr std::uint32_t Broken = 0x400;   // bIsBroken
}

// CObjectPotentialCollisionScanner: the same CTaskTimer of 500 ms as the vehicle scanner
// (0x606890 runs the very sequence of 0x603720).
using ObjectPotentialCollisionScanner = VehiclePotentialCollisionScanner;

// The object the ped's object scanner (CObjectScanner::ScanForObjectsInRange, its closest entity)
// holds, as far as the functions below read it.
struct WalkRoundObjectTarget {
    pedgeometry::Entity entity;          // matrix and CColModel (entity.model)
    std::uint32_t objectFlags{};         // +0x140
    std::uint32_t physicalFlags{};       // +0x40 (CPhysical): bit 0x20 bDisableMoveForce
    bool usesCollision{true};            // +0x1C bit 0
    bool attachedToPed{};                // m_pAttachedTo (+0xFC) is the ped
};

// The rest of the timer's firing in 0x606890 (0x6069A6..0x606B2D) for a ped that is not the
// player and whose simplest task is a go-to task with `goToTarget` (its move state not still),
// against the scanner's closest object: whether a CEventPotentialWalkIntoObject is raised.
// `model` is the object's CColModel (the one entity.model points at; the line test may fill its
// triangle planes).
SA_CORE_API bool ScanForObjectPotentialCollision(const Vector3& pedPosition, const Vector3& goToTarget,
                                                 const WalkRoundObjectTarget& object, ColModel& model);

// CEventPotentialWalkIntoObject::AffectsPed (0x4B4950).
struct WalkIntoObjectQuery {
    bool player{};
    bool alive{true};
    bool objectValid{true};
    std::int32_t eventMoveState{pedmove::Walk};
    bool pedAttached{};                  // the ped's m_pAttachedTo (+0xFC)
    // The active task is TASK_COMPLEX_AVOID_ENTITY (0x3AB) of this object (its +0xC), or
    // TASK_COMPLEX_WALK_ROUND_OBJECT (0x1FE) of this object (its +0x1C).
    bool avoidingObject{};
    bool walkingRoundObject{};
};
SA_CORE_API bool WalkIntoObjectAffectsPed(const WalkIntoObjectQuery& query, const WalkRoundObjectTarget& object);

// The object case of CCollisionEventScanner::ScanForCollisionEvents (0x604F70..0x6050C9): whether
// the touch is light enough for a CEventObjectCollision (true); otherwise the scanner hurts the ped
// with the object (CPed::InflictDamage... at 0x60506F), which is not ported.
struct ObjectCollisionTouch {
    float damageIntensity{};             // CPed +0xD8
    Vector3 impactNormal{};              // m_vecLastCollisionImpactVelocity (+0xE0)
    float animMovingShiftX{}, animMovingShiftY{}; // m_vecAnimMovingShift (+0x550)
    float mass{70.0f};                   // +0x8C
    bool standing{};                     // CPed +0x46C bit 0 (bIsStanding)
    bool player{};                       // m_pPlayerData (+0x480) is set: the limit is 2, else 1
    bool objectStatic{};                 // CEntity::GetIsStatic (0x4633E0) of the object
    bool objectIsContact{};              // the object is the ped's m_pContactEntity (+0x584)
    bool objectAttachedToItself{};       // the object's m_pAttachedTo (+0xFC) is the object
};
SA_CORE_API bool ObjectCollisionIsLight(const ObjectCollisionTouch& touch);

// CEventObjectCollision::AffectsPed (0x4ACE30).
SA_CORE_API bool ObjectCollisionAffectsPed(bool pedAttached, bool objectValid, std::uint32_t objectPhysicalFlags,
                                           bool player, bool alive);

// CEventHandler::ComputeObjectCollisionResponse (0x4B92B0) and ComputeObjectCollisionPassiveResponse
// (0x4BBB90): whether a CTaskComplexWalkRoundObject(moveState, the go-to's target, object) is the
// response. The passive one also needs the ped on foot.
SA_CORE_API bool ObjectCollisionStartsWalkRound(bool simplestIsGoTo, std::int32_t eventMoveState, bool objectValid);
SA_CORE_API bool ObjectPassiveCollisionStartsWalkRound(bool simplestIsGoTo, std::int32_t eventMoveState,
                                                       bool objectValid, bool inVehicle);

// CTaskComplexWalkRoundObject (0x655020, 0x54 bytes).
struct WalkRoundObject {
    enum class SubTask : std::uint8_t { None, AchieveHeading, FollowRoute, GoToPointAndStandStill, StandStill };

    std::int32_t moveState{pedmove::Walk};   // +0xC
    Vector3 target{};                        // +0x10
    std::int32_t object{-1};                 // +0x1C, the host's handle
    pedgeometry::PointRoute route;           // *(+0x20)
    // +0x24: the CTaskTimer that ends the route after 4 s (8 s walking).
    std::uint32_t timerStart{}, timerInterval{};
    bool timerStarted{}, timerReset{};
    // +0x30..0x54: where the object was when the route was made.
    Vector3 objectPosition{}, objectForward{}, objectRight{};
    SubTask subTask{SubTask::None};
    float heading{};                         // CTaskSimpleAchieveHeading(heading, 1.0, 0.2)
    Vector3 goToPoint{};                     // CTaskComplexGoToPointAndStandStill(4, point, 0.5, 2.0)
    std::uint32_t standStillMs{};            // CTaskSimpleStandStill(500)

    WalkRoundObject() = default;
    WalkRoundObject(std::int32_t moveStateIn, const Vector3& targetIn, std::int32_t objectIn)
        : moveState(moveStateIn), target(targetIn), object(objectIn) {}

    // ComputeRouteRoundObject (0x6551D0): the route round the object's box grown by 0.7 m;
    // returns the ped's distance outside the box side it is on.
    SA_CORE_API float ComputeRouteRoundObject(const Vector3& pedPosition, const pedgeometry::Entity& entity,
                                              const pedgeometry::LineOfSight& lineOfSight);
    // CreateFirstSubTask (0x657380): None when the object is gone or there is no route.
    SA_CORE_API SubTask CreateFirstSubTask(const Vector3& pedPosition, const Vector3& pedForward,
                                           const pedgeometry::Entity* entity, std::uint32_t timeInMs,
                                           const pedgeometry::LineOfSight& lineOfSight);
    // ControlSubTask (0x6575F0): true when the subtask is aborted (MakeAbortable URGENT succeeded,
    // `abortable`) and replaced by CTaskSimpleStandStill(500): the object is gone, moved more than
    // 0.25 m or turned, the route ran out of time, or the ped is stuck (staticCounter > 30).
    SA_CORE_API bool ControlSubTask(const Matrix* objectMatrix, std::int32_t staticCounter, std::uint32_t timeInMs,
                                    bool abortable = true);
    // CreateNextSubTask (0x657220). None ends the task.
    SA_CORE_API SubTask CreateNextSubTask(const Vector3& pedPosition, const pedgeometry::Entity* entity);
};

// CEventVehicleCollision (0x4AC840) as CCollisionEventScanner raises it for a ped that is not the
// player against a slow vehicle (0x604ACA): evade type 0 and a zero walk-round direction.
struct VehicleCollisionEvent {
    float damageIntensity{};             // +0x10
    Vector3 impactNormal{};              // +0x18
    std::int32_t moveState{pedmove::Walk}; // +0x30: GetMoveStateFromGoToTask (0x601D70)
    std::int16_t evadeType{};            // +0xE
    std::int8_t walkRoundDirection{};    // +0x31
};

// CEventVehicleCollision::AffectsPed (0x4B2EE0) for a vehicle without trailers (the port has none:
// m_pTowingVehicle and m_pVehicleBeingTowed are null, so CTaskComplexWalkRoundCar::SetNewVehicle
// never runs).
struct VehicleCollisionQuery {
    bool alive{true};
    bool vehicleValid{true};
    bool inVehicle{};
    std::uint32_t vehicleType{};         // CVehicle::m_nVehicleType (+0x590); 5 (a boat) is ignored
    Vector3 pedForward{};
    bool simplestIsGoTo{};
    Vector3 goToTarget{};
    std::int32_t activeTaskType{-1};     // -1: no active task
    bool activeTaskOnVehicle{};          // that task's vehicle (0x1FC: +0x1C, 0x1F9: +0xC) is this one
};
SA_CORE_API bool VehicleCollisionAffectsPed(const VehicleCollisionEvent& event, const VehicleCollisionQuery& query,
                                            const Vector3& pedPosition, const pedgeometry::Entity& vehicle);

// CEventHandler::ComputeVehicleCollisionResponse (0x4BD6A0) for a ped that is not the player.
struct VehicleCollisionResponse {
    enum class Kind : std::uint8_t { None, EvasiveStep, HitPedWithCar, Jump, WalkRoundCar };
    Kind kind{Kind::None};
    std::int32_t moveState{};            // the walk round: the event's, PEDMOVE_RUN in a group
    std::int32_t forceDirection{};       // the walk round: the event's direction
    float intensity{};                   // CTaskComplexHitPedWithCar's
    bool pushedAlongByCar{};             // CPed::bPushedAlongByCar after the response
};
struct VehicleCollisionPed {
    Vector3 vehicleMoveSpeed{};
    bool simplestIsGoTo{};
    bool standingOnVehicle{};            // m_pStandingOnEntity is the vehicle
    float headingCurrent{}, headingGoal{};
    bool canJumpObstacle{};              // CPedGeometryAnalyser::CanPedJumpObstacle (0x5F1B00)
    bool inGroup{};                      // CPedGroups::GetPedsGroup (0x5F7E80)
    bool ignoresVehicle{};               // m_pEntityIgnoredCollision (+0x128) is the vehicle
};
SA_CORE_API VehicleCollisionResponse ComputeVehicleCollisionResponse(const VehicleCollisionEvent& event,
                                                                     const VehicleCollisionPed& ped);

} // namespace sa
