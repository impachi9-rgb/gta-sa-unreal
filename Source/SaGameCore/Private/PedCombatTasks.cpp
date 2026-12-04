// The tasks of a ped that fights on foot (CTaskComplexKillPedOnFoot, CTaskComplexKillPedOnFootMelee,
// CTaskSimpleFightingControl), from the gta_sa.exe 1.0 US disassembly. docs/notes/ped-combat.ru.md.
#include "PedCombatInternal.h"
#include "EntitySeekPositions.h"

#include <cmath>

namespace sa::jumptask {
namespace {

constexpr std::int32_t kMoveWalk = 4, kMoveRun = 6;
constexpr std::uint32_t kStayInSamePlace = 0x200000; // CPed +0x46C bit 21
constexpr std::int32_t kSayFightTaunt = 0x59;        // CPed::Say(0x59) of every melee control step

bool Resolve(Context& c, const PedThreat& entity, PedThreatState& state) {
    return entity && c.reactions && c.reactions->threat && c.reactions->threat(entity, state);
}

bool StaysInSamePlace(const Context& c) { return (c.ped.pedFlags[0] & kStayInSamePlace) != 0; }

void NotPortedTask(Context& c, std::int32_t type) {
    if (c.combat) {
        c.combat->notPorted = type;
    }
}

}

// --- CTaskSimpleFightingControl ----------------------------------------------------------

bool FightingControl::MakeAbortable(Context& c, int priority, const Event* event) {
    if (priority == kAbortLeisure) {
        return false;
    }
    if (priority == kAbortImmediate) {
        return true;
    }
    if (priority == kAbortUrgent && event) {
        if (event->priority < 22) {
            return false;
        }
        // The collision events 2, 3 and 4 and the direction test of 1, 5 and 6 (0x61DD6A..) are
        // not among the events that reach this task in the port.
        if (event->type >= 1 && event->type <= 6) {
            return false;
        }
    }
    if (c.combat && c.combat->fight) {
        return c.combat->abortFight ? c.combat->abortFight(*c.combat->fight, priority) : true;
    }
    return true;
}

bool FightingControl::ProcessPed(Context& c) {
    PedThreatState t;
    if (!Resolve(c, target, t) || finished) {
        return true;
    }
    PedCombatAttack* combat = c.combat;
    const PedCombatProfile* profile = c.combatProfile;
    if (!combat || !profile) {
        return true;
    }
    const bool mission = c.profile && c.profile->createdByMission;
    // CPed::GiveWeaponAtStartOfFight: the host hands the weapon over.
    combat->giveWeapon = WeaponAtStartOfFight(mission, profile->activeWeapon, c.ped.pedType, c.ped.randomSeed,
                                              profile->hasDelayedWeapon);
    FightingControlInputs in;
    if (!combat->fight) {
        if (combat->otherAttack) {
            NotPortedTask(c, ped_task::SimpleFight); // another secondary attack: MakeAbortable(urgent)
            return false;
        }
        combat->fight = std::make_unique<FightTask>(&combat->target, 0, 60000); // 0x62A15E
        in.fightJustCreated = true;
    }
    in.shootingRate = c.ped.weaponShootingRate;
    in.statFlags = c.profile ? c.profile->statFlags : 0;
    in.createdByMission = mission;
    in.isCop = c.ped.pedType == 6;
    in.fightingStyle = profile->fightingStyle;
    in.activeWeapon = profile->activeWeapon;
    in.comboSet = combat->fight->comboSet;
    in.fightRange = combat->fightRange ? combat->fightRange(*combat->fight) : combat->defaultRange;
    in.now = c.in.timeInMilliseconds;
    in.timeStep = c.in.timeStep;
    in.rate = c.in.rate;
    in.pedPosition = c.ped.matrix.position;
    in.pedCurrentRotation = c.ped.currentRotation;
    in.target.exists = true;
    in.target.type = target.kind == PedThreat::Kind::Ped ? 3 : 2;
    in.target.position = t.matrix.position;
    if (!c.reactions || !c.reactions->random) {
        return true;
    }
    const std::int8_t command = FightingControlCommand(state, in, *c.reactions->random);
    combat->fight->ControlFight(&combat->target, static_cast<std::uint8_t>(command));
    combat->lastCommand = command;
    ++combat->commands;
    return false;
}

// --- CTaskComplexSeekEntity (reduced) ----------------------------------------------------

namespace {
// CTaskComplexSeekEntity<CEntitySeekPosCalculatorStandard>::ComputeSeekPos (0x46FEE0): the
// calculator's ComputeEntitySeekPos (0x46AF20), the entity's own position.
Vector3 StandardSeekPos(const PedThreatState& t) {
    EntitySeekPose pose;
    pose.position = t.matrix.position;
    return StandardEntitySeekPosition(pose);
}
}

std::unique_ptr<Task> SeekEntity::GoTo(Context& c, const Vector3& at) {
    const float dx = at.x - c.ped.matrix.position.x, dy = at.y - c.ped.matrix.position.y;
    const std::int32_t moveState = dx * dx + dy * dy > moveStateRadius * moveStateRadius ? kMoveRun : kMoveWalk;
    return std::make_unique<GoToPoint>(moveState, at, radius);
}

std::unique_ptr<Task> SeekEntity::CreateFirstSubTask(Context& c) {
    PedThreatState t;
    if (!Resolve(c, target, t)) {
        return nullptr;
    }
    seekTimer.Start(c.in.timeInMilliseconds, maxSeekTime);
    intervalTimer.Start(c.in.timeInMilliseconds, interval);
    return GoTo(c, StandardSeekPos(t));
}

std::unique_ptr<Task> SeekEntity::CreateNextSubTask(Context&) {
    return nullptr; // the entity is reached
}

std::unique_ptr<Task> SeekEntity::ControlSubTask(Context& c) {
    PedThreatState t;
    const std::uint32_t now = c.in.timeInMilliseconds;
    if (!Resolve(c, target, t) || seekTimer.IsOutOfTime(now)) {
        dropSubTask = true;
        return nullptr;
    }
    if (intervalTimer.IsOutOfTime(now) && sub && sub->Type() == ped_task::GoToPoint) {
        intervalTimer.Start(now, interval);
        auto& go = static_cast<GoToPoint&>(*sub);
        const Vector3 seek = StandardSeekPos(t);
        go.UpdatePoint(seek, radius);
        const float dx = seek.x - c.ped.matrix.position.x, dy = seek.y - c.ped.matrix.position.y;
        go.moveState = dx * dx + dy * dy > moveStateRadius * moveStateRadius ? kMoveRun : kMoveWalk;
    }
    return nullptr;
}

// --- CTaskComplexKillPedOnFootMelee --------------------------------------------------------

void KillPedOnFootMelee::CalculateSearchPositionAndRanges(Context& c) { // 0x621100
    chaseRange = 8.0f;
    if (c.combat && c.combat->fight) {
        strikeRange = c.combat->fightRange ? c.combat->fightRange(*c.combat->fight) : c.combat->defaultRange;
    } else {
        strikeRange = c.combat ? c.combat->defaultRange : 1.5f;
    }
    PedThreatState t;
    if (Resolve(c, target, t)) {
        searchPosition = t.matrix.position;
    }
}

// CVector::operator- and CVector::SquaredMagnitude (0x406DA0): (x² + y²) + z².
float KillPedOnFootMelee::SearchDistanceSquared(const Context& c) const {
    const Vector3& p = c.ped.matrix.position;
    const float x = searchPosition.x - p.x, y = searchPosition.y - p.y, z = searchPosition.z - p.z;
    return (x * x + y * y) + z * z;
}

namespace {
// The inline distance of CreateFirstSubTask (0x62BE9E) and CreateNextSubTask (0x62BDC2): (z² + x²) + y².
float InlineDistanceSquared(const Vector3& search, const Vector3& p) {
    const float x = search.x - p.x, y = search.y - p.y, z = search.z - p.z;
    return (z * z + x * x) + y * y;
}
}

std::unique_ptr<Task> KillPedOnFootMelee::CreateSubTask(std::int32_t type, Context& c) { // 0x626AC0
    switch (type) {
    case ped_task::SeekEntity:
        standStillSince = 0xFFFFFFFFu;
        // CTaskComplexSeekEntity(target, 50000, 1000, 1.0, 2.0, 2.0, true, true)
        return std::make_unique<SeekEntity>(target, 50000, 1000, 1.0f, 2.0f);
    case ped_task::Pause: {
        // A CTaskSimpleStandStill(0, false, false, 8) on the stack runs one ProcessPed.
        StandStill still(0, false, false, 8.0f);
        still.ProcessPed(c);
        if (standStillSince == 0xFFFFFFFFu) {
            standStillSince = c.in.timeInMilliseconds;
        }
        return std::make_unique<Pause>(100);
    }
    case ped_task::StandStill:
        standStillSince = 0xFFFFFFFFu;
        return std::make_unique<StandStill>(2000, false, false, 8.0f);
    case ped_task::Sequence: {
        standStillSince = 0xFFFFFFFFu;
        // CTaskComplexTurnToFaceEntityOrCoord(target, 0.5, 0.2), then CTaskSimpleShakeFist; the
        // turn is CTaskSimpleAchieveHeading towards the target where the sequence is made.
        auto sequence = std::make_unique<Sequence>();
        PedThreatState t;
        float heading = c.ped.currentRotation;
        if (Resolve(c, target, t)) {
            heading = std::atan2(-(t.matrix.position.x - c.ped.matrix.position.x),
                                 t.matrix.position.y - c.ped.matrix.position.y);
        }
        sequence->tasks.push_back(std::make_unique<AchieveHeading>(heading, 0.5f, 0.2f));
        sequence->tasks.push_back(std::make_unique<ShakeFist>());
        return sequence;
    }
    case ped_task::SimpleFightingControl:
        standStillSince = 0xFFFFFFFFu;
        return std::make_unique<FightingControl>(target, fightAngle, chaseRange);
    case ped_task::Finished:
        standStillSince = 0xFFFFFFFFu;
        return nullptr;
    default:
        return nullptr;
    }
}

std::unique_ptr<Task> KillPedOnFootMelee::CreateFirstSubTask(Context& c) { // 0x62BE30
    restart = false;
    PedThreatState t;
    if (!Resolve(c, target, t)) {
        return nullptr;
    }
    CalculateSearchPositionAndRanges(c);
    if (strikeRange * strikeRange < InlineDistanceSquared(searchPosition, c.ped.matrix.position)) {
        return CreateSubTask(StaysInSamePlace(c) ? ped_task::Pause : ped_task::SeekEntity, c);
    }
    return CreateSubTask(ped_task::SimpleFightingControl, c);
}

std::unique_ptr<Task> KillPedOnFootMelee::CreateNextSubTask(Context& c) { // 0x62BC10
    PedThreatState t;
    if (!Resolve(c, target, t)) {
        return nullptr;
    }
    switch (sub->Type()) {
    case ped_task::SeekEntity:
        return CreateSubTask(ped_task::SimpleFightingControl, c);
    case ped_task::Pause:
        CalculateSearchPositionAndRanges(c);
        if (SearchDistanceSquared(c) <= strikeRange * strikeRange) {
            return CreateSubTask(ped_task::SimpleFightingControl, c);
        }
        if (!StaysInSamePlace(c)) {
            return CreateSubTask(ped_task::SeekEntity, c);
        }
        if (standStillSince != 0xFFFFFFFFu && c.in.timeInMilliseconds - standStillSince > 3000) {
            return CreateSubTask(ped_task::Finished, c);
        }
        return CreateSubTask(ped_task::Pause, c);
    case ped_task::StandStill:
    case ped_task::Sequence:
        if (t.submergedInWater) {
            return CreateSubTask(ped_task::StandStill, c);
        }
        return CreateFirstSubTask(c);
    case ped_task::SimpleFightingControl:
        if (!StaysInSamePlace(c)) {
            CalculateSearchPositionAndRanges(c);
            if (InlineDistanceSquared(searchPosition, c.ped.matrix.position) <= strikeRange * strikeRange) {
                return CreateSubTask(ped_task::Pause, c);
            }
            return CreateSubTask(ped_task::SeekEntity, c);
        }
        return CreateSubTask(ped_task::Pause, c);
    default:
        return nullptr;
    }
}

std::unique_ptr<Task> KillPedOnFootMelee::ControlSubTask(Context& c) { // 0x626D90
    c.said = kSayFightTaunt;
    if (restart) {
        auto next = CreateFirstSubTask(c);
        if (!next) {
            dropSubTask = true;
        }
        return next;
    }
    PedThreatState t;
    if (!Resolve(c, target, t) || t.health <= 0.0f) {
        dropSubTask = true; // ControlSubTask returns no task
        return nullptr;
    }
    const auto replace = [&](std::int32_t type) -> std::unique_ptr<Task> {
        if (!sub->MakeAbortable(c, kAbortUrgent, nullptr)) {
            return nullptr;
        }
        auto next = CreateSubTask(type, c);
        if (!next) {
            dropSubTask = true;
        }
        return next;
    };
    switch (sub->Type()) {
    case ped_task::Sequence:
    case ped_task::StandStill:
        return t.submergedInWater ? nullptr : replace(ped_task::SimpleFightingControl);
    case ped_task::Pause:
    case ped_task::SeekEntity:
        if (t.submergedInWater) {
            return replace(ped_task::Sequence);
        }
        CalculateSearchPositionAndRanges(c);
        if (strikeRange * strikeRange <= SearchDistanceSquared(c)) {
            return nullptr;
        }
        return replace(ped_task::SimpleFightingControl);
    case ped_task::SimpleFightingControl:
        if (t.submergedInWater) {
            return replace(ped_task::Sequence);
        }
        CalculateSearchPositionAndRanges(c);
        if (SearchDistanceSquared(c) <= chaseRange * chaseRange) {
            return nullptr;
        }
        return replace(StaysInSamePlace(c) ? ped_task::Pause : ped_task::SeekEntity);
    default:
        return nullptr;
    }
}

// --- CTaskComplexKillPedOnFoot -------------------------------------------------------------

bool KillPedOnFoot::MakeAbortable(Context& c, int priority, const Event* event) { // 0x625E40
    c.ped.pedFlags[2] &= ~0x400000u; // CPed +0x474 bit 22
    return sub ? sub->MakeAbortable(c, priority, event) : true;
}

std::unique_ptr<Task> KillPedOnFoot::CreateSubTask(std::int32_t type, Context& c) { // 0x625E70
    switch (type) {
    case ped_task::ComplexKillPedOnFootMelee:
        timer.Start(c.in.timeInMilliseconds, 2000); // 0x62611F
        return std::make_unique<KillPedOnFootMelee>(target);
    case ped_task::Finished:
        return nullptr;
    case ped_task::StandStill:
        return std::make_unique<StandStill>(0, false, false, 8.0f);
    default:
        // CTaskComplexKillPedOnFootArmed (1002), CTaskComplexDestroyCar (1003), the vehicle and
        // the police branches.
        NotPortedTask(c, type);
        return nullptr;
    }
}

std::unique_ptr<Task> KillPedOnFoot::CreateFirstSubTask(Context& c) { // 0x62B490
    flags = static_cast<std::uint8_t>((flags & ~2u) | 4u);
    PedThreatState t;
    if (!Resolve(c, target, t)) {
        return nullptr;
    }
    if (t.health <= 0.0f) {
        flags |= 8;
    }
    // 0x62B5A0: a gang member or a cop (not a mission ped) gets a pistol against a player in
    // some states (CCullZones::NoPolice or standing on another entity within 5 m, and the
    // CPlayerData flag +0x34 & 1): not ported.
    const bool melee = c.combatProfile ? c.combatProfile->weaponMelee : true;
    std::int32_t type = melee ? ped_task::ComplexKillPedOnFootMelee : ped_task::ComplexKillPedOnFootArmed;
    if (t.inVehicle) {
        type = 1003; // the target's vehicle: CTaskComplexDestroyCar and the drag out, not ported
    }
    return CreateSubTask(type, c);
}

std::unique_ptr<Task> KillPedOnFoot::CreateNextSubTask(Context& c) { // 0x62B150
    // Every subtask the port makes (the melee task, CTaskSimpleStandStill, the task of the dead
    // target) and a lost target lead to TASK_FINISHED (1302): the tree ends.
    return CreateSubTask(ped_task::Finished, c);
}

std::unique_ptr<Task> KillPedOnFoot::ControlSubTask(Context& c) { // 0x626260
    const std::uint32_t now = c.in.timeInMilliseconds;
    PedThreatState t;
    std::int32_t next = ped_task::SimpleNone;
    if (!Resolve(c, target, t)) {
        next = ped_task::Finished;
    } else if (sub->Type() == ped_task::Pause) {
        return nullptr; // the police branch's pause
    } else if (time < 1 || now <= launchTime + static_cast<std::uint32_t>(time)) {
        if (flags & 2) {
            if (sub->MakeAbortable(c, kAbortUrgent, nullptr)) {
                auto first = CreateFirstSubTask(c);
                if (!first) {
                    dropSubTask = true;
                }
                return first;
            }
        } else {
            if (!(flags & 8) && t.health <= 0.0f && sub->MakeAbortable(c, kAbortUrgent, nullptr)) {
                flags |= 8;
                if (sub->Type() != ped_task::SignalAfterKill) {
                    // A cop says 0xE over a dead ped; bSignalAfterKill (1210) is not ported.
                    return std::make_unique<SimpleNone>();
                }
                return nullptr;
            }
            // 0x626445: a player target with the wanted flag 4 makes cops arrest it: not ported.
            if (sub->Type() == ped_task::ComplexKillPedOnFootMelee) {
                static_cast<KillPedOnFootMelee&>(*sub).targetWasInWater = (flags & 1) != 0;
                const bool melee = c.combatProfile ? c.combatProfile->weaponMelee : true;
                if (!melee) {
                    next = ped_task::ComplexKillPedOnFootArmed;
                }
                // The target's vehicle (drag out, CTaskComplexDestroyCar): not ported.
            }
            flags &= static_cast<std::uint8_t>(~1u);
        }
    } else if (sub->MakeAbortable(c, kAbortUrgent, nullptr)) {
        return CreateSubTask(ped_task::StandStill, c);
    }
    // 0x6269D3: CEventAreaCodes for a target in another area is not ported.
    if (next != ped_task::SimpleNone && sub->MakeAbortable(c, kAbortUrgent, nullptr)) {
        auto task = CreateSubTask(next, c);
        if (!task) {
            dropSubTask = true;
        }
        return task;
    }
    // 0x626A5B: the look at the target (CPed IK) is not ported.
    return nullptr;
}

}
