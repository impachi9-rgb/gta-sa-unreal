#pragma once

#include "PedCombat.h"
#include "PedReactionInternal.h"

// The combat tasks (PedCombatTasks.cpp) in the task classes of the jump, the fall and the
// reactions. docs/notes/ped-combat.ru.md.
namespace sa::jumptask {

// A task CTaskComplexKillPedOnFoot::ControlSubTask puts in place when the target died (the
// 8-byte simple task made at 0x463540): it ends at once and the kill task's CreateNextSubTask
// then finishes the tree.
struct SimpleNone : Simple {
    ~SimpleNone() override;
    std::unique_ptr<SimpleNone> Clone() const;
    std::int32_t Type() const override;
    bool MakeAbortable(Context&, int, const Event*) override;
    bool ProcessPed(Context&) override;
};

// CTaskSimpleFightingControl (0x24 bytes).
struct FightingControl : Simple {
    FightingControl(PedThreat target, float angleRange, float range) : target(target) { // 0x61DC10
        state.angleRange = angleRange;
        state.attackRange = range;
    }
    std::int32_t Type() const override { return ped_task::SimpleFightingControl; }
    bool MakeAbortable(Context& c, int priority, const Event* event) override; // 0x61DD00
    bool ProcessPed(Context& c) override;                                      // 0x62A0A0
    PedThreat target;
    bool finished{};
    FightingControlState state;
};

// CTaskComplexSeekEntity<CEntitySeekPosCalculatorStandard> (constructor 0x46AC10, protected
// code) reduced to a run to the entity: CTaskSimpleGoToPoint to the entity's position, moved
// every seek interval, a walk within the move state radius, the seek ending at the radius or
// after the maximum seek time. A deviation: docs/notes/ped-combat.ru.md.
struct SeekEntity : Complex {
    SeekEntity(PedThreat target, std::int32_t maxSeekTime, std::int32_t interval, float radius, float moveStateRadius)
        : target(target), maxSeekTime(maxSeekTime), interval(interval), radius(radius), moveStateRadius(moveStateRadius) {}
    std::int32_t Type() const override { return ped_task::SeekEntity; }
    std::unique_ptr<Task> CreateNextSubTask(Context& c) override;
    std::unique_ptr<Task> CreateFirstSubTask(Context& c) override;
    std::unique_ptr<Task> ControlSubTask(Context& c) override;
    std::unique_ptr<Task> GoTo(Context& c, const Vector3& at);
    PedThreat target;
    std::int32_t maxSeekTime{}, interval{};
    float radius{}, moveStateRadius{};
    TaskTimer seekTimer, intervalTimer;
};

// CTaskComplexKillPedOnFootMelee (0x38 bytes).
struct KillPedOnFootMelee : Complex {
    explicit KillPedOnFootMelee(PedThreat target) : target(target) {} // 0x621000
    std::int32_t Type() const override { return ped_task::ComplexKillPedOnFootMelee; }
    std::unique_ptr<Task> CreateNextSubTask(Context& c) override;  // 0x62BC10
    std::unique_ptr<Task> CreateFirstSubTask(Context& c) override; // 0x62BE30
    std::unique_ptr<Task> ControlSubTask(Context& c) override;     // 0x626D90
    std::unique_ptr<Task> CreateSubTask(std::int32_t type, Context& c); // 0x626AC0
    void CalculateSearchPositionAndRanges(Context& c);             // 0x621100
    float SearchDistanceSquared(const Context& c) const;           // (search - ped).SquaredMagnitude
    PedThreat target;              // +0xC
    Vector3 searchPosition{};      // +0x10
    float strikeRange{};           // +0x1C: the fight's GetRange, or the first combo's
    float chaseRange{};            // +0x20: 8
    float fightAngle{};            // +0x24: 0, handed to CTaskSimpleFightingControl
    bool targetWasInWater{};       // +0x30 (written by the kill task, not read here)
    bool restart{};                // +0x31
    std::uint32_t standStillSince{0xFFFFFFFFu}; // +0x34, -1 none
};

// CTaskComplexKillPedOnFoot (0x38 bytes) for a target on foot.
struct KillPedOnFoot : Complex {
    KillPedOnFoot(PedThreat target, std::int32_t time, std::uint32_t now) // 0x620E30
        : target(target), time(time), launchTime(now) {}
    std::int32_t Type() const override { return ped_task::KillPedOnFoot; }
    bool MakeAbortable(Context& c, int priority, const Event* event) override; // 0x625E40
    std::unique_ptr<Task> CreateNextSubTask(Context& c) override;  // 0x62B150
    std::unique_ptr<Task> CreateFirstSubTask(Context& c) override; // 0x62B490
    std::unique_ptr<Task> ControlSubTask(Context& c) override;     // 0x626260
    std::unique_ptr<Task> CreateSubTask(std::int32_t type, Context& c); // 0x625E70
    PedThreat target;              // +0x10
    std::uint8_t flags{4};         // +0xC: 1, 2 restart, 4, 8 the target died
    std::int32_t time{-1};         // +0x28
    std::uint32_t launchTime{};    // +0x24
    TaskTimer timer;               // +0x2C: started with the melee task, read by the vehicle branches
};

}
