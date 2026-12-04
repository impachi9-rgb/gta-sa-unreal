#pragma once

#include "PedJumpInternal.h"
#include "PedReactions.h"
#include "PedWander.h"

#include <vector>

// The tasks of the reactions (PedReactionTasks.cpp) in the task classes of the jump and the fall.
namespace sa::jumptask {

// CTaskTimer (0xC bytes): m_nStartTime, m_nInterval, m_bStarted, m_bStopped.
struct TaskTimer {
    std::uint32_t start{};
    std::int32_t interval{};
    bool started{}, stopped{};
    bool Start(std::uint32_t now, std::int32_t time) {
        if (time < 0) {
            return false;
        }
        start = now;
        interval = time;
        started = true;
        return true;
    }
    bool Reset(std::uint32_t now) {
        if (!started) {
            return false;
        }
        if (stopped) {
            start = now;
            stopped = false;
        }
        return true;
    }
    bool IsOutOfTime(std::uint32_t now) { // 0x420E30
        return Reset(now) && start + static_cast<std::uint32_t>(interval) <= now;
    }
    void SetAsOutOfTime(std::uint32_t now) {
        start = now;
        interval = -1;
        started = true;
    }
};

// CTaskSimpleGoToPoint (0x30 bytes) for a ped that is no player.
struct GoToPoint : Simple {
    GoToPoint(std::int32_t moveState, const Vector3& target, float radius) // 0x667CD0
        : moveState(moveState), target(target), radius(radius) {}
    std::int32_t Type() const override { return ped_task::GoToPoint; }
    bool MakeAbortable(Context& c, int priority, const Event* event) override; // 0x667D60
    bool ProcessPed(Context& c) override;                                      // 0x66D710
    void UpdatePoint(const Vector3& point, float newRadius);                   // 0x645700
    std::int32_t moveState{};
    Vector3 target{};
    float radius{};
    std::uint8_t circled{};            // m_targetCircledFlags
    bool stopRequested{}, reached{}, firstFrame{}; // m_b02, m_b03, m_b05
    Vector3 lastPedPosition{};
};

// CTaskSimpleStandStill (0x20 bytes).
struct StandStill : Simple {
    StandStill(std::int32_t time, bool looped, bool useIdleStance, float blend) // 0x62F310
        : time(time), looped(looped), useIdleStance(useIdleStance), blend(blend) {}
    std::int32_t Type() const override { return ped_task::StandStill; }
    bool MakeAbortable(Context& c, int priority, const Event* event) override; // 0x4B8690
    bool ProcessPed(Context& c) override;                                      // 0x62F370
    std::int32_t time{};
    TaskTimer timer;
    bool looped{}, useIdleStance{};
    float blend{};
};

// CTaskSimplePause (0x18 bytes).
struct Pause : Simple {
    explicit Pause(std::int32_t time) : time(time) {} // 0x48E750
    std::unique_ptr<Pause> Clone() const; // 0x48E780: fresh parent/timer, same signed duration.
    std::int32_t Type() const override { return ped_task::Pause; }
    bool MakeAbortable(Context& c, int priority, const Event* event) override; // 0x48E810
    bool ProcessPed(Context& c) override;                                      // 0x48E830
    std::int32_t time{};
    TaskTimer timer;
};

// CTaskSimpleAchieveHeading (0x18 bytes).
struct AchieveHeading : Simple {
    AchieveHeading(float heading, float rate = 0.5f, float tolerance = 0.2f) // 0x667E20
        : heading(heading), rate(rate), tolerance(tolerance) {}
    std::int32_t Type() const override { return ped_task::AchieveHeading; }
    bool MakeAbortable(Context& c, int priority, const Event* event) override; // 0x667EB0
    bool ProcessPed(Context& c) override;                                      // 0x668060
    float heading{}, rate{}, tolerance{};
};

// CTaskSimpleAnim with CTaskSimpleRunAnim (0x20 bytes) and CTaskSimpleRunTimedAnim (0x34 bytes):
// CTaskSimpleCower, CTaskSimpleHandsUp.
struct RunAnim : Simple {
    RunAnim(std::int32_t type, std::int32_t group, std::int32_t animId, float blend, bool timed, std::int32_t duration)
        : type(type), group(group), animId(animId), blend(blend), timed(timed), duration(duration) {}
    ~RunAnim() override;                                                       // 0x61A6F0
    std::int32_t Type() const override { return type; }
    bool MakeAbortable(Context& c, int priority, const Event* event) override; // 0x61A790
    bool ProcessPed(Context& c) override;                                      // 0x61BAC0 / 0x61BBE0
    std::int32_t type{}, group{}, animId{};
    float blend{};
    bool timed{}, finished{}, holdLastFrame{};
    std::int32_t duration{};
    TaskTimer timer;
    AnimBlendAssociation* anim{};
};

// CTaskSimpleShakeFist (0x10 bytes).
struct ShakeFist : Simple {
    ~ShakeFist() override;                                                     // 0x690BB0
    std::int32_t Type() const override { return ped_task::ShakeFist; }
    bool MakeAbortable(Context& c, int priority, const Event* event) override; // 0x690C10
    bool ProcessPed(Context& c) override;                                      // 0x693BA0
    bool finished{};
    AnimBlendAssociation* anim{};
};

// CTaskSimpleEvasiveStep (0x14 bytes).
struct EvasiveStep : Simple {
    explicit EvasiveStep(PedThreat entity) : entity(entity) {} // 0x653160
    ~EvasiveStep() override;                                                   // 0x6531D0
    std::int32_t Type() const override { return ped_task::EvasiveStep; }
    bool MakeAbortable(Context& c, int priority, const Event* event) override; // 0x653240
    bool ProcessPed(Context& c) override;                                      // 0x657A60
    PedThreat entity;
    bool finished{};
    AnimBlendAssociation* anim{};
};

// CTaskSimpleEvasiveDive (0x14 bytes).
struct EvasiveDive : Simple {
    ~EvasiveDive() override;                                                   // 0x6535D0
    std::int32_t Type() const override { return ped_task::EvasiveDive; }
    bool MakeAbortable(Context& c, int priority, const Event* event) override; // 0x653640
    bool ProcessPed(Context& c) override;                                      // 0x657AC0
    bool finished{};
    AnimBlendAssociation* anim{};
};

// A simple response in a primary slot: the slot holds the simple task itself in the exe; here
// a complex shell that reports the simple task's type.
struct Single : Complex {
    explicit Single(std::unique_ptr<Task> task) : first(std::move(task)), type(first->Type()) {}
    std::int32_t Type() const override { return type; }
    std::unique_ptr<Task> CreateNextSubTask(Context&) override { return nullptr; }
    std::unique_ptr<Task> CreateFirstSubTask(Context&) override { return std::move(first); }
    std::unique_ptr<Task> first;
    std::int32_t type{};
};

// CTaskComplexSequence (0x40 bytes) that runs its tasks once.
struct Sequence : Complex {
    std::int32_t Type() const override { return ped_task::Sequence; }
    std::unique_ptr<Task> CreateNextSubTask(Context& c) override;
    std::unique_ptr<Task> CreateFirstSubTask(Context& c) override;
    std::vector<std::unique_ptr<Task>> tasks;
    std::size_t next{};
};

// CTaskComplexWander (0x28 bytes) reduced to its walk from node to node (PedWander): the flee's
// (vtable 0x86F690, GetWanderType 6, no ScanForStuff) and CTaskComplexWanderStandard's.
struct Wander : Complex {
    Wander(std::int32_t moveState, std::uint8_t direction, bool sensibly, float radius, std::uint16_t randomSeed); // 0x66F450
    std::int32_t Type() const override { return ped_task::Wander; }
    std::unique_ptr<Task> CreateNextSubTask(Context& c) override;  // 0x674140
    std::unique_ptr<Task> CreateFirstSubTask(Context& c) override; // 0x6740E0
    std::unique_ptr<Task> ControlSubTask(Context& c) override;     // 0x674C30
    void SetDir(std::uint8_t direction);                           // 0x669D30
    std::unique_ptr<Task> Next(Context& c, bool first);
    PedWander wander;
    std::int32_t moveState{};
    float radius{};
    bool newDirection{};
};

// CTaskComplexSmartFleePoint (0x44 bytes).
struct SmartFleePoint : Complex {
    SmartFleePoint(const Vector3& point, bool scream, float safeDistance, std::int32_t time, std::uint32_t now); // 0x65BD20
    std::int32_t Type() const override { return ped_task::SmartFleePoint; }
    bool MakeAbortable(Context& c, int priority, const Event* event) override; // 0x65BDC0
    std::unique_ptr<Task> CreateNextSubTask(Context& c) override;  // 0x65C0C0
    std::unique_ptr<Task> CreateFirstSubTask(Context& c) override; // 0x65C140
    std::unique_ptr<Task> ControlSubTask(Context& c) override;     // 0x65C1E0
    void SetFleePosition(const Vector3& point, float distance, bool newScream); // 0x65C3C0
    std::uint8_t ComputeFleeDir(Context& c) const;                 // 0x65BE40
    std::unique_ptr<Task> StandStillAfterFlee(Context& c);         // CreateSubTask(203), 0x65BFA7
    Vector3 startPosition{}, fleePoint{};
    bool scream{};
    std::int32_t time{};
    float safeDistance{};
    std::int32_t moveState{7};
    TaskTimer timer;
    std::uint8_t direction{};
    bool newFleePoint{};
};

// CTaskComplexSmartFleeEntity (0x40 bytes).
struct SmartFleeEntity : Complex {
    SmartFleeEntity(PedThreat entity, bool scream, float safeDistance, std::int32_t time, std::int32_t period,
                    float tolerance) // 0x65C430
        : entity(entity), scream(scream), safeDistance(safeDistance), time(time), period(period), tolerance(tolerance) {}
    std::int32_t Type() const override { return ped_task::SmartFleeEntity; }
    std::unique_ptr<Task> CreateNextSubTask(Context& c) override;  // 0x65C680
    std::unique_ptr<Task> CreateFirstSubTask(Context& c) override; // 0x65C6F0
    std::unique_ptr<Task> ControlSubTask(Context& c) override;     // 0x65C780
    PedThreat entity;
    Vector3 position{};
    bool scream{};
    float safeDistance{};
    std::int32_t time{}, period{};
    float tolerance{};
    std::int32_t moveState{7};
    TaskTimer positionTimer;
};

// CTaskComplexReactToGunAimedAt (0x1C bytes).
struct ReactToGunAimedAt : Complex {
    explicit ReactToGunAimedAt(PedThreat aimedBy) : aimedBy(aimedBy) {} // 0x6971B0
    std::int32_t Type() const override { return ped_task::ReactToGunAimedAt; }
    std::unique_ptr<Task> CreateNextSubTask(Context& c) override;  // 0x6983C0
    std::unique_ptr<Task> CreateFirstSubTask(Context& c) override; // 0x698530
    std::unique_ptr<Task> ControlSubTask(Context& c) override;     // 0x698550
    PedThreat aimedBy;
    TaskTimer wanderTimer;
};

// CTaskComplexEvasiveStep (0x1C bytes).
struct ComplexEvasiveStep : Complex {
    ComplexEvasiveStep(PedThreat entity, const Vector3& direction) : entity(entity), direction(direction) {} // 0x6532D0
    std::int32_t Type() const override { return ped_task::ComplexEvasiveStep; }
    std::unique_ptr<Task> CreateNextSubTask(Context& c) override;  // 0x6534F0
    std::unique_ptr<Task> CreateFirstSubTask(Context& c) override; // 0x653540
    PedThreat entity;
    Vector3 direction{};
};

// CTaskComplexEvasiveDiveAndGetUp (0x24 bytes).
struct EvasiveDiveAndGetUp : Complex {
    EvasiveDiveAndGetUp(PedThreat vehicle, std::int32_t unconsciousTime, const Vector3& direction, bool achieveHeading)
        : vehicle(vehicle), unconsciousTime(unconsciousTime), direction(direction), achieveHeading(achieveHeading) {} // 0x6536B0
    std::int32_t Type() const override { return ped_task::EvasiveDiveAndGetUp; }
    bool MakeAbortable(Context& c, int priority, const Event* event) override; // 0x6537A0
    std::unique_ptr<Task> CreateNextSubTask(Context& c) override;  // 0x656000
    std::unique_ptr<Task> CreateFirstSubTask(Context& c) override; // 0x6560A0
    PedThreat vehicle;
    std::int32_t unconsciousTime{};
    Vector3 direction{};
    bool achieveHeading{};
};

// The tree CEventHandler::SetEventResponseTask puts into a slot for a response.
std::unique_ptr<Complex> MakeResponseTask(Context& c, const PedResponse& response);

}
