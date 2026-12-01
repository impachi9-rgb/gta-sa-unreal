#pragma once

#include "Collision.h"
#include "PathFind.h"
#include "PedDecision.h"
#include "PedStats.h"
#include "SaCoreExport.h"
#include "Weather.h"

#include <array>
#include <cstdint>
#include <functional>

// The reactions of ordinary peds to threats in gta_sa.exe 1.0 US: the gun shot, gun aimed and
// potential run-over events, how CEventGroup::Add gives them a response through the decision
// maker, and what CEventHandler makes of it. Read in the disassembly; gta-reversed served as
// the map of names. The tasks are in PedReactionTasks.cpp, the ped's event group and handler in
// PedFall.h (PedIntelligence). Addresses and what is not ported: docs/notes/ped-reactions.ru.md.
namespace sa {

// The entity behind an event or a task (a CEntity pointer in the exe): the host's handle,
// resolved through PedReactionWorld::threat each time it is read.
struct PedThreat {
    enum class Kind : std::uint8_t { None, Ped, Vehicle };
    Kind kind{Kind::None};
    std::int32_t id{-1};
    bool operator==(const PedThreat&) const = default;
    explicit operator bool() const { return kind != Kind::None; }
};

// What events, responses and tasks read of that entity.
struct PedThreatState {
    Matrix matrix;                 // GetMatrix(): position, and a vehicle's axes
    Vector3 moveSpeed{};           // m_vecMoveSpeed
    Vector3 boxMin{}, boxMax{};    // the collision model's bounding box (vehicles)
    std::int32_t pedType{4};       // a ped's m_nPedType
    bool meleeWeapon{true};        // a ped's active weapon: CWeapon::IsTypeMelee (0x73B1C0)
    std::int32_t vehicleType{};    // m_nVehicleType (+0x590): 5 boat, 6 train, 9 bike
    std::int32_t status{};         // m_nStatus: 0 the player's, 3 physics, 4 simple, 5 abandoned
    std::uint8_t drivingStyle{};   // CAutoPilot::m_nCarDrivingStyle (+0x3B9)
    std::uint32_t hornCounter{};   // m_nHornCounter (+0x514)
    bool isPlayersVehicle{};       // FindPlayerVehicle(-1, false) == the vehicle
    bool hasDriver{};              // m_pDriver
    std::int32_t driverPedType{4};
    // A ped's health, CPhysical bSubmergedInWater (+0x40 & 0x100), bInVehicle and, for a player,
    // CPlayerPed::GetWantedLevel (the combat tasks read them).
    float health{100.0f};
    bool submergedInWater{}, inVehicle{};
    std::int32_t wantedLevel{};
    // A ped's CPed::IsAlive (0x5E0170: m_nPedState neither 0x36 nor 0x37) and its CPedGroups
    // group (GetPedsGroup 0x5F7E80), -1 for none: what CEventAcquaintancePed::AffectsPed reads.
    bool alive{true};
    std::int32_t group{-1};
    bool IsPlayer() const { return pedType == 0 || pedType == 1; }
    bool DriverIsPlayer() const { return hasDriver && (driverPedType == 0 || driverPedType == 1); }
};

// What the events read of the ped itself besides its physics state (CPed, CPedIntelligence).
struct PedReactionProfile {
    std::int32_t decisionMakerType{PedDecisionMakers::kDefault}; // CPedIntelligence +0xB4
    bool createdByMission{};       // m_nCreatedBy == 2
    PedAcquaintances acquaintances; // CPed::m_acquaintance (+0x4E0), from the ped type's
    float seeingRange{15.0f};      // CPedIntelligence::m_fSeeingRange (+0xC0)
    bool meleeWeapon{true};        // the active weapon: CWeapon::IsTypeMelee
    std::uint16_t statFlags{};     // CPedStats::m_flags (0x80: cowers at a gun aimed at it)
    bool onFire{};                 // CPed::m_pFire (+0x730)
    std::int32_t group{-1};        // CPedGroups::GetPedsGroup (0x5F7E80), -1 for none
    bool wantedByPolice{};         // CPed::bWantedByPolice
};

// One event of the reactions, as CEventGunShot (0x34 bytes), CEventGunAimedAt and
// CEventPotentialGetRunOver (0x18) hold it.
struct PedReactionEvent {
    std::int32_t type{};           // ped_event::ShotFired, GunAimedAt or PotentialGetRunOver
    PedThreat source;              // m_firedBy, m_AimedBy or m_Vehicle
    Vector3 start{}, end{};        // CEventGunShot: the shot's line
    bool noSound{};                // CEventGunShot::m_bHasNoSound (silenced pistol, tear gas)
    std::int32_t taskId{ped_task::None}; // CEventEditableResponse::m_TaskId
};

// CEventAcquaintancePed::AffectsPed (0x4AFA30): the acquaintance exists, the ped is not on
// fire, both are alive and they are not in one CPedGroups group (AreInSameGroup 0x5F7F40).
SA_CORE_API bool AcquaintancePedAffectsPed(const PedReactionProfile& ped, bool pedAlive, bool acquaintanceExists,
                                           const PedThreatState& acquaintance);

// GetEventPriority / IsTemporaryEvent (0x4BC370) of the ported events.
SA_CORE_API std::int32_t PedEventPriority(std::int32_t type);
SA_CORE_API bool IsTemporaryPedEvent(std::int32_t type);

// CEventSource::ComputeEventSourceType (0x4ABAC0): the ped's view of the event's source
// entity. `sourceIsPed` false (no entity, or a vehicle) is neutral.
SA_CORE_API PedEventSource ComputeEventSourceType(const PedReactionProfile& ped, std::int32_t pedType, bool sourceIsPed,
                                                  std::int32_t sourcePedType);

// CPedIntelligence::IsInSeeingRange (0x600C60): closer than the seeing range and in front.
SA_CORE_API bool IsInSeeingRange(const Vector3& pedPosition, const Vector3& pedForward, float seeingRange,
                                 const Vector3& point);

// CEventGunShot::AffectsPed (0x4B2CD0) for a ped that is no cop (the wanted-level branch of cops
// is not ported) and in no ped group. `lineOfSightClear` is CWorld::GetIsLineOfSightClear
// against buildings, vehicles, peds, objects and dummies, asked for a silent shot only.
struct PedGunShotInputs {
    Vector3 pedPosition{}, pedForward{};
    std::int32_t pedState{1};      // m_nPedState: 0x36 / 0x37 are dying and dead
    bool pedIsPlayer{};
    bool inVehicleWithDriver{};    // CPed::IsInVehicleThatHasADriver
    bool createdByMission{};
    float seeingRange{15.0f};      // GetPedFOVRange() of a mission ped
    bool firedBySelf{};
    Vector3 firedByPosition{};
    Vector3 start{};
    bool noSound{};
};
SA_CORE_API bool GunShotAffectsPed(const PedGunShotInputs& in,
                                   const std::function<bool(const Vector3&, const Vector3&)>& lineOfSightClear);

// CCarCtrl::SlowCarDownForPedsSectorList (0x425440), the part that warns the ped: what one
// vehicle makes of one ped of the sector lists CCarCtrl::ScanForPedDanger (0x42CE40) walks.
// `horn`: the player's vehicle sounds its horn within 7 m (0x42594B). `approach`: the vehicle
// will not stop for the ped and the ped is in its way (0x4259D1). Each adds one
// CEventPotentialGetRunOver. `angerAtPlayer`: the approach of a vehicle the player drives
// (0x425AD4, CPedIntelligence 0x421050 with 2; not ported further).
struct PedDangerResult {
    bool horn{}, approach{}, angerAtPlayer{};
};
SA_CORE_API PedDangerResult ScanPedDanger(const PedThreatState& vehicle, const Vector3& pedPosition, bool pedUsesCollision);
// The radius of the sector walk: 44 m around the player's vehicle, 11 m around the others.
inline float PedDangerRadius(const PedThreatState& vehicle) { return vehicle.isPlayersVehicle ? 44.0f : 11.0f; }

// CGeneral::GetNodeHeadingFromVector (0x53CDC0): the eighth (0 north, clockwise) of a direction.
SA_CORE_API std::uint8_t NodeHeadingFromVector(float x, float y);

// CPedGeometryAnalyser::ComputeEntityBoundingBoxCorners (0x5F1FA0) for a vehicle: the corners
// of its bounding box grown by the ped's radius, at height z (front left, rear left, rear
// right, front right), and ComputeEntityBoundingBoxPlanes (0x5F1670): the planes of its sides.
SA_CORE_API void ComputeEntityBoundingBoxCorners(float z, const PedThreatState& entity, std::array<Vector3, 4>& corners);
SA_CORE_API void ComputeEntityBoundingBoxPlanes(float z, const PedThreatState& entity, std::array<Vector3, 4>& normals,
                                                std::array<float, 4>& distances);
// CPedGeometryAnalyser::ComputeMoveDirToAvoidEntity (0x5F3730): the side to step to.
SA_CORE_API Vector3 ComputeMoveDirToAvoidEntity(const Vector3& pedPosition, const PedThreatState& entity);

// What CEventHandler puts into m_EventResponseTask (or nothing).
struct PedResponse {
    enum class Kind : std::uint8_t {
        None,
        SmartFleeEntity,     // CTaskComplexSmartFleeEntity(source, scream, safeDistance, time, period, tolerance)
        ReactToGunAimedAt,   // CTaskComplexReactToGunAimedAt(source)
        Cower,               // CTaskSimpleCower
        HandsUp,             // CTaskSimpleHandsUp(time)
        EvasiveStep,         // CTaskComplexEvasiveStep(source, direction)
        EvasiveDiveAndGetUp, // CTaskComplexEvasiveDiveAndGetUp(source, 0, direction, true)
        ShakeFist,           // CTaskSimpleShakeFist
        FaceAndShakeFist,    // CTaskComplexSequence(CTaskSimpleAchieveHeading(heading), CTaskSimpleShakeFist)
        AchieveHeading,      // CTaskSimpleAchieveHeading(heading)
        KillPedOnFoot,       // CTaskComplexKillPedOnFoot(source, -1, 0, 0, 0, true) (PedCombat.h)
        NotPorted,           // a task of the exe that the port has not: `task` names it
    };
    Kind kind{Kind::None};
    std::int32_t task{ped_task::None}; // the eTaskType of the response
    PedThreat source;
    bool scream{};
    float safeDistance{60.0f};
    std::int32_t time{1000000}, positionCheckPeriod{1000};
    float positionChangeTolerance{1.0f};
    Vector3 direction{};
    float heading{};
    // CEventHandler::ComputeVehiclePotentialCollisionResponse turns the ped itself in two
    // branches (0x4C0FD2: m_fAimingRotation, 0x4C10DD: both rotations and the matrix).
    bool setAimingRotation{}, setCurrentRotation{};
};

// CEventHandler::ComputeShotFiredResponse (0x4BC710) for a ped on foot.
SA_CORE_API PedResponse ComputeShotFiredResponse(const PedReactionEvent& event, bool sourceExists);
// CEventHandler::ComputeGunAimedAtResponse (0x4C2840). `activeTaskType` is the ped's active task
// (-1 for the default one). It may rewrite the event's task (an armed random ped fights).
struct PedGunAimedAtInputs {
    bool pedIsPlayer{}, createdByMission{}, inVehicle{}, meleeWeapon{true};
    bool sourceExists{}, sourceIsPlayer{}, friendlyWithSource{};
    std::int32_t activeTaskType{-1};
};
SA_CORE_API PedResponse ComputeGunAimedAtResponse(PedReactionEvent& event, const PedGunAimedAtInputs& in);
// CEventHandler::ComputeVehiclePotentialCollisionResponse (0x4C0BD0) for a ped that is not a
// player. `vehicleInFront`: the vehicle's origin is ahead of the ped (its own forward, 0x4C0C44;
// gta-reversed reads the vehicle's). `currentEventType` is the handler history's current event
// (the temporary one first, -1 none). Takes rand() where the exe does.
struct PedRunOverInputs {
    Vector3 pedPosition{};
    bool inVehicle{}, createdByMission{}, pedIsCop{}, vehicleInFront{};
    std::int32_t currentEventType{-1};
};
SA_CORE_API PedResponse ComputeVehiclePotentialCollisionResponse(const PedReactionEvent& event, const PedThreatState* vehicle,
                                                                 const PedRunOverInputs& in, CrtRandom& random);

// The services of the reactions: what the events, the handler and the tasks of every ped read.
struct PedReactionWorld {
    const PedDecisionMakers* decisions{};
    const PathFind* paths{};
    CrtRandom* random{};
    // The entity's state; false when it no longer exists (the exe's reference is cleared).
    std::function<bool(const PedThreat&, PedThreatState&)> threat;
    // CWorld::GetIsLineOfSightClear(a, b, buildings, vehicles, peds, objects, dummies).
    std::function<bool(const Vector3&, const Vector3&)> lineOfSightClear;
    // CEventSeenPanickedPed added to the global group by a fleeing ped (counted, not handled).
    std::uint32_t seenPanickedPedEvents{};
};

}
