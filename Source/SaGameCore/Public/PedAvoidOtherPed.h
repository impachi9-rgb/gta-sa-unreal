#pragma once

// Peds getting round other peds while they wander (gta_sa.exe 1.0 US; docs/notes/ped-avoidance.ru.md):
// the ped scanner's check in CEventScanner::ScanForEvents (0x606580) raises
// CEventPotentialWalkIntoPed, CEventPotentialWalkIntoPed::AffectsPed (0x4AE800) and
// CEventHandler::ComputePotentialPedCollideResponse (0x4C2610) turn it into a
// CTaskComplexAvoidOtherPedWhileWandering, whose CTaskSimpleGoToPoint walks to a detour point on
// a sphere round the ped and its neighbours (CPedGeometryAnalyser::ComputeRouteRoundSphere,
// 0x5F1890). Ported from the executable's instructions; gta-reversed served as a name map only
// (its ComputeSphere drops the 1.05 m added to the radius, its ControlSubTask adds a NOTSA flag).

#include "Collision.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <optional>

namespace sa {

namespace pedgeometry {
// CColSphere::IntersectPoint (0x410040): the point strictly inside.
SA_CORE_API bool SphereIntersectPoint(const ColSphere& sphere, const Vector3& point);
// CColSphere::IntersectSphere (0x410090): the centres closer than the radii's sum.
SA_CORE_API bool SphereIntersectSphere(const ColSphere& sphere, const ColSphere& other);
// CColSphere::IntersectEdge (0x4100E0): the segment start-end meets the sphere; out1 is the
// entry point (end if the segment ends inside), out2 the exit point (start if it starts behind).
SA_CORE_API bool SphereIntersectEdge(const ColSphere& sphere, const Vector3& start, const Vector3& end, Vector3& out1,
                                     Vector3& out2);
// CPedGeometryAnalyser::ComputeRouteRoundSphere (0x5F1890): newTarget is the target moved out of
// the sphere along start-target; detour the point on the sphere beside the ped's way to it. False
// (detour = newTarget) when the way does not cross the sphere; true leaves detour as it was when the
// last ray misses.
SA_CORE_API bool RouteRoundSphere(const Vector3& pedPosition, const ColSphere& sphere, const Vector3& start,
                                  const Vector3& target, Vector3& newTarget, Vector3& detour);
} // namespace pedgeometry

// What the scanner and the task read of another ped: one slot of the ped scanner
// (CPedIntelligence +0x130, CEntityScanner of 16 entities). `id` is the host's handle, -1 an empty slot.
struct AvoidPed {
    std::int32_t id{-1};
    Vector3 position{};
    Vector3 forward{};
    Vector3 moveSpeed{};          // CPhysical::m_vecMoveSpeed, per 1/50 s
    bool alive{true};             // CPed::IsAlive
    bool usesCollision{true};     // CEntity::m_bUsesCollision (+0x1C bit 0)
    bool goingTo{};               // the simplest active task is a go-to task (CTask::IsGoToTask)
    bool sameGroup{};             // CPedGroups::AreInSameGroup with the scanning ped
};
using AvoidPedList = std::array<AvoidPed, 16>;

// The scanning ped.
struct AvoidSelf {
    Vector3 position{};
    Vector3 forward{};
    Vector3 moveSpeed{};
    bool usesCollision{true};
    bool goingTo{};               // the simplest active task is a go-to task
    std::int32_t moveState{4};    // GetMoveStateFromGoToTask (0x601D70)
    Vector3 goToTarget{};         // the go-to task's target (+0xC)
};

// The ped check of CEventScanner::ScanForEvents (0x606580): the slot of the ped a
// CEventPotentialWalkIntoPed is raised for, or -1. `closestValid` is the scanner's closest entity
// (+0x170) being set.
SA_CORE_API std::int32_t ScanForPedPotentialCollision(const AvoidSelf& self, const AvoidPedList& peds, bool closestValid);

// CEventPotentialWalkIntoPed::AffectsPed (0x4AE800).
struct WalkIntoPedQuery {
    bool alive{true};
    bool otherValid{true};
    std::int32_t eventMoveState{4};
    // Both run a group task (0x4B2, 0x4BF or 0x4B3) of the same type.
    bool sameGroupTaskType{};
    bool fightingOther{};         // TASK_COMPLEX_KILL_PED_ON_FOOT (1000) or 0x3A8 aimed at the other ped
    bool goingTo{true};           // the simplest active task is a go-to task
};
SA_CORE_API bool WalkIntoPedAffectsPed(const WalkIntoPedQuery& query);

// CPedIntelligence::ProcessStaticCounter (0x605650): +0x278 counts the steps not walking or
// running, +0x274 the steps of a walk that did not get 0.25 m from where it last did.
struct StaticCounter {
    std::uint32_t counter{};      // +0x278
    std::int32_t anotherCounter{};// +0x274
    Vector3 lastPosition{};       // +0x27C
    // goToMoveState: the move state of the simplest active go-to task, -1 when there is none.
    SA_CORE_API void Process(std::int32_t goToMoveState, bool hasDamageEntity, const Vector3& pedPosition);
};

// CTaskTimer (0x420E30 IsOutOfTime).
struct TaskTimer {
    std::uint32_t start{};
    std::uint32_t interval{};
    bool started{};
    void Start(std::uint32_t now, std::uint32_t ms) { start = now; interval = ms; started = true; }
    bool IsOutOfTime(std::uint32_t now) const { return started && now >= start + interval; }
};

// CTaskComplexAvoidOtherPedWhileWandering (0x66A100, 0x60 bytes).
struct AvoidOtherPedWhileWandering {
    enum class SubTask : std::uint8_t { None, GoToPoint, StandStill };
    enum class Control : std::uint8_t { Keep, UpdatePoint, StandStill, Quit };

    std::int32_t avoided{-1};     // +0x0C, the host's handle of the ped
    Vector3 start{};              // +0x10
    Vector3 target{};             // +0x1C
    Vector3 detour{};             // +0x28, the go-to point
    Vector3 newTarget{};          // +0x34
    TaskTimer timer;              // +0x40, 200 ms
    TaskTimer dontQuitYet;        // +0x4C, 2000 ms
    std::int32_t moveState{4};    // +0x58
    bool doingIk{};               // +0x5C bit 0
    bool wantsToQuit{};           // +0x5C bit 1
    bool gangFollower{};          // +0x5C bit 2: the ped follows a gang leader
    SubTask subTask{SubTask::None};
    std::uint32_t standStillMs{}; // CTaskSimpleStandStill's time

    // 0x66A100.
    AvoidOtherPedWhileWandering(std::int32_t avoidedPed, const Vector3& targetPoint, std::int32_t moveStateIn)
        : avoided(avoidedPed), target(targetPoint), detour(targetPoint), moveState(moveStateIn) {}

    // ComputeAvoidSphere (0x672080): the sphere round the avoided ped grown over the scanner's
    // peds (not the avoided one, not one of the ped's group) that touch it.
    SA_CORE_API static ColSphere ComputeAvoidSphere(const AvoidPed& avoidedPed, const AvoidPedList& peds);
    // ComputeSphere (0x66A320): round the peds' mean, through the farthest in xy, plus 1.05.
    SA_CORE_API static ColSphere ComputeSphere(const std::array<const AvoidPed*, 16>& peds);
    // NearbyPedsInSphere (0x671FE0).
    SA_CORE_API static bool NearbyPedsInSphere(const ColSphere& sphere, std::array<const AvoidPed*, 16>& toCheck,
                                               std::array<const AvoidPed*, 16>& inSphere);
    // ComputeRouteRoundSphere (0x66A7B0): start and target at the ped's height.
    SA_CORE_API bool ComputeRouteRoundSphere(const Vector3& pedPosition, ColSphere sphere);
    // ComputeDetourTarget (0x672180).
    SA_CORE_API bool ComputeDetourTarget(const Vector3& pedPosition, const AvoidPed& avoidedPed, const AvoidPedList& peds);
    // CreateFirstSubTask (0x674610): None when there is no detour (the task ends).
    SA_CORE_API SubTask CreateFirstSubTask(const Vector3& pedPosition, const AvoidPed* avoidedPed,
                                           const AvoidPedList& peds, std::uint32_t now);
    // ControlSubTask (0x6721B0). `staticCounter` is CPedIntelligence +0x274; `random2000` is
    // CGeneral::GetRandomNumberInRange(0, 2000), asked for only when the ped stands still.
    // `abortable`: the subtask's MakeAbortable(URGENT) when wantsToQuit is set.
    SA_CORE_API Control ControlSubTask(const AvoidSelf& self, const AvoidPed* avoidedPed, const AvoidPedList& peds,
                                       std::int32_t staticCounter, std::uint32_t now, std::int32_t random2000,
                                       bool abortable = true);
    // SetUpIK (0x66A850), which ControlSubTask calls after its first checks (an avoided ped,
    // not quitting) and the timer. `blocked` is the ped's side of the test: the player with
    // controls on, not on screen, a look-at entity already (IKChainManager_c::GetLookAtEntity), a
    // secondary IK task (CTaskSimpleIKManager), or a parent task 0x395/0x3AB. When the target is
    // more than 3 m away and more than 22.5 degrees off the ped's forward (the dot below
    // g_PedIkDiffDot, cos(pi/8) at 0xC18D48), the point to look at: 2 m past the target, at the
    // ped's height plus 0.61. The caller asks IKChainManager_c::LookAt("TaskAvoidOthPed", ped,
    // null, 5000, -1, point, false, 0.25, 500, 3, false) with it; doingIk is set either way.
    SA_CORE_API std::optional<Vector3> SetUpIk(const Vector3& pedPosition, const Vector3& pedForward, bool blocked);
    // CreateNextSubTask (0x66A2C0): after the stand still the first subtask again, after the
    // go-to the task ends (None).
    SA_CORE_API SubTask CreateNextSubTask(const Vector3& pedPosition, const AvoidPed* avoidedPed,
                                          const AvoidPedList& peds, std::uint32_t now);
};

// CEventHandler::ComputePotentialPedCollideResponse (0x4C2610) for the decision's task 917: the
// avoid task's move state is the event's when the ped's active task is a go-to task, else 4.
SA_CORE_API std::int32_t AvoidOtherPedMoveState(bool goingTo, std::int32_t eventMoveState);

} // namespace sa
