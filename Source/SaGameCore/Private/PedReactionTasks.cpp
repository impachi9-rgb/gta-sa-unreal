// The tasks peds answer threats with in gta_sa.exe 1.0 US: the smart flee (a sprint along the
// ped paths away from the threat), the reaction to an aimed gun, the step and the dive out of a
// vehicle's way, and the simple tasks they are made of. CTaskComplexSmartFleePoint, the events
// and the handlers were read in the disassembly; the small simple tasks follow gta-reversed
// (the list is in docs/notes/ped-reactions.ru.md).
#include "PedCombatInternal.h"
#include "PedReactionInternal.h"

#include "PlayerControl.h"

#include <cmath>

namespace sa::jumptask {
namespace {

constexpr std::int32_t kMoveStill = 1, kMoveWalk = 4, kMoveJog = 5, kMoveRun = 6, kMoveSprint = 7;
constexpr std::int32_t kAnimIdle = 3, kAnimEvStep = 126, kAnimEvDive = 127, kAnimHandsUp = 142, kAnimHandsCower = 143,
    kAnimFucku = 144;
constexpr std::int32_t kSayPanic = 0x15B; // CPed::Say(0x15B, 0, 0.1f) of a screaming flee (0x65C205)
constexpr std::int32_t kPedStateDie = 0x36, kPedStateDead = 0x37;

bool Resolve(Context& c, const PedThreat& entity, PedThreatState& state) {
    return entity && c.reactions && c.reactions->threat && c.reactions->threat(entity, state);
}

void SetAimingRotation(Context& c, float angle) {
    c.ped.aimingRotation = angle;
    c.player.aimingRotation = angle;
}

struct RunAnimFinishCallback {
    RunAnim* task;
    void operator()(AnimBlendAssociation&) const { // CTaskSimpleAnim::FinishRunAnimCB (0x61A8A0)
        task->finished = true;
        task->anim = nullptr;
    }
};
struct ShakeFistFinishCallback {
    ShakeFist* task;
    void operator()(AnimBlendAssociation&) const { // 0x690C60
        task->anim = nullptr;
        task->finished = true;
    }
};
struct EvasiveStepFinishCallback {
    EvasiveStep* task;
    void operator()(AnimBlendAssociation& association) const { // 0x653290
        association.flags |= kAnimBlendAutoRemove;
        if (association.blendDelta >= 0.0f) {
            association.blendDelta = -4.0f;
        }
        task->finished = true;
        task->anim = nullptr;
    }
};
struct EvasiveDiveFinishCallback {
    EvasiveDive* task;
    void operator()(AnimBlendAssociation&) const { // 0x6536A0
        task->finished = true;
        task->anim = nullptr;
    }
};

}

// --- CTaskSimpleGoToPoint -----------------------------------------------------------------

bool GoToPoint::MakeAbortable(Context& c, int priority, const Event*) {
    if (priority != kAbortUrgent) {
        if (priority != kAbortImmediate) {
            stopRequested = true;
            return false;
        }
        StandStill still(0, false, false, 8.0f);
        still.ProcessPed(c);
    }
    return true;
}

void GoToPoint::UpdatePoint(const Vector3& point, float newRadius) {
    if (target.x != point.x || target.y != point.y || target.z != point.z || radius != newRadius) {
        target = point;
        radius = newRadius;
        circled = 0;
    }
}

bool GoToPoint::ProcessPed(Context& c) {
    PedPhysicsState& ped = c.ped;
    const Vector3& position = ped.matrix.position;
    c.slopePitch = true;
    // CTaskSimpleGoTo::HasCircledTarget (0x667A10): the target has been on every side.
    if (std::fabs(position.z - target.z) < 2.0f) {
        if (target.x > position.x) {
            circled |= 1;
        } else if (target.x < position.x) {
            circled |= 2;
        }
        if (target.y > position.y) {
            circled |= 4;
        } else if (target.y < position.y) {
            circled |= 8;
        }
        if (circled == 15 && !firstFrame) {
            reached = true;
            return true;
        }
    }
    ped.moveState = moveState; // CPed::SetMoveState; the host's CPed::SetMoveAnim follows it
    const float dx = target.x - position.x, dy = target.y - position.y;
    const float nextX = c.in.timeStep * ped.moveSpeed.x + position.x, nextY = c.in.timeStep * ped.moveSpeed.y + position.y;
    const float aheadX = target.x - nextX, aheadY = target.y - nextY;
    lastPedPosition = position;
    bool aimed = false;
    if ((dx * dx + dy * dy >= radius * radius || firstFrame || std::fabs(position.z - target.z) >= 2.0f) &&
        (dx * aheadX + dy * aheadY > 0.0f || firstFrame)) {
        if (!stopRequested) {
            const float length = std::sqrt(dx * dx + dy * dy);
            const float ux = length > 0.0f ? dx / length : 1.0f, uy = length > 0.0f ? dy / length : 0.0f;
            SetAimingRotation(c, LimitRadianAngle(GetRadianAngleBetweenPoints(ux, uy, 0.0f, 0.0f)));
            aimed = true;
        }
    } else {
        reached = true;
    }
    if (!aimed) {
        return true;
    }
    firstFrame = false;
    return false;
}

// --- CTaskSimpleStandStill ----------------------------------------------------------------

bool StandStill::MakeAbortable(Context& c, int priority, const Event*) {
    if (priority == kAbortLeisure) {
        timer.SetAsOutOfTime(c.in.timeInMilliseconds);
    }
    return true;
}

bool StandStill::ProcessPed(Context& c) {
    const std::uint32_t now = c.in.timeInMilliseconds;
    if (!timer.started && timer.Start(now, time)) {
        c.ped.moveState = kMoveStill;
        c.anims.BlendAnimation(c.clump, c.in.climb.animGroup, kAnimIdle, blend);
    }
    c.ped.moveState = kMoveStill;
    if (useIdleStance) {
        const AnimBlendAssociation* idle = RpAnimBlendClumpGetAssociation(c.clump, kAnimIdle);
        if (idle && idle->blendAmount > 0.99f) {
            return true;
        }
    }
    if (looped || !timer.Reset(now)) {
        return false;
    }
    return timer.IsOutOfTime(now);
}

// --- CTaskSimplePause ---------------------------------------------------------------------

bool Pause::MakeAbortable(Context& c, int, const Event*) {
    timer.SetAsOutOfTime(c.in.timeInMilliseconds);
    return true;
}

bool Pause::ProcessPed(Context& c) {
    const std::uint32_t now = c.in.timeInMilliseconds;
    if (!timer.started && !timer.Start(now, time)) {
        return false;
    }
    timer.Reset(now);
    return timer.IsOutOfTime(now);
}

// --- CTaskSimpleAchieveHeading ------------------------------------------------------------

bool AchieveHeading::MakeAbortable(Context& c, int priority, const Event*) {
    if (priority == kAbortImmediate) {
        SetAimingRotation(c, c.ped.currentRotation);
        c.headingRateMultiplier = 1.0f; // CPed::RestoreHeadingRate
        return true;
    }
    tolerance = 6.2831855f;
    SetAimingRotation(c, c.ped.currentRotation);
    return false;
}

bool AchieveHeading::ProcessPed(Context& c) {
    c.headingRateMultiplier = rate; // RestoreHeadingRate, then m_fHeadingChangeRate *= rate
    c.ped.moveState = kMoveStill;
    SetAimingRotation(c, heading);
    if (std::fabs(LimitRadianAngle(std::fabs(heading - c.ped.currentRotation))) < tolerance) {
        SetAimingRotation(c, c.ped.currentRotation);
        c.headingRateMultiplier = 1.0f;
        return true;
    }
    return false;
}

// --- CTaskSimpleRunAnim / CTaskSimpleRunTimedAnim ------------------------------------------

RunAnim::~RunAnim() {
    if (!anim) {
        return;
    }
    anim->SetFinishCallback(nullptr);
    anim->flags |= kAnimBlendAutoRemove;
    if (!holdLastFrame && anim->blendAmount > 0.0f && anim->blendDelta >= 0.0f) {
        anim->blendDelta = -4.0f;
    }
}

bool RunAnim::MakeAbortable(Context& c, int priority, const Event*) {
    float fade = -4.0f;
    if (priority == kAbortImmediate) {
        fade = -1000.0f;
        holdLastFrame = false;
    }
    if (anim) {
        anim->flags |= kAnimBlendAutoRemove;
        if (!holdLastFrame) {
            if ((anim->flags & kAnimPartial) != 0) {
                anim->blendDelta = fade;
            } else {
                c.anims.BlendAnimation(c.clump, c.in.climb.animGroup, kAnimIdle, -fade);
            }
        }
    }
    if (priority == kAbortImmediate || priority == kAbortUrgent || holdLastFrame) {
        if (anim) {
            anim->SetFinishCallback(nullptr);
            finished = true;
            anim = nullptr;
        }
        return true;
    }
    return false;
}

bool RunAnim::ProcessPed(Context& c) {
    if (finished) {
        return true;
    }
    c.ped.moveState = kMoveStill;
    if (timed && timer.IsOutOfTime(c.in.timeInMilliseconds)) {
        MakeAbortable(c, kAbortLeisure, nullptr);
    }
    if (!anim && !RpAnimBlendClumpGetAssociation(c.clump, animId)) {
        if (timed) {
            timer.Start(c.in.timeInMilliseconds, duration);
        }
        anim = c.anims.BlendAnimation(c.clump, group, animId, blend);
        if (!anim) {
            finished = true; // the clip is not loaded: nothing to wait for
        } else if (timed) {
            anim->SetDeleteCallback(RunAnimFinishCallback{this}); // 0x61AC50
        } else {
            anim->SetFinishCallback(RunAnimFinishCallback{this}); // 0x61A950
        }
    }
    return finished;
}

// --- CTaskSimpleShakeFist -----------------------------------------------------------------

ShakeFist::~ShakeFist() {
    if (anim) {
        anim->SetFinishCallback(nullptr);
    }
}

bool ShakeFist::MakeAbortable(Context&, int priority, const Event*) {
    if (priority == kAbortLeisure) {
        if (anim) {
            anim->blendDelta = -4.0f;
        }
        return false;
    }
    if (anim) {
        anim->blendDelta = -4.0f;
        anim->SetFinishCallback(nullptr);
        anim = nullptr;
    }
    return true;
}

bool ShakeFist::ProcessPed(Context& c) {
    if (finished) {
        return true;
    }
    if (!anim) {
        anim = c.anims.BlendAnimation(c.clump, 0, kAnimFucku, 4.0f); // 0x692DF0
        if (!anim) {
            return true;
        }
        anim->flags |= kAnimFinishAutoRemove | kAnimBlendAutoRemove;
        anim->SetDeleteCallback(ShakeFistFinishCallback{this});
    }
    return false;
}

// --- CTaskSimpleEvasiveStep ---------------------------------------------------------------

EvasiveStep::~EvasiveStep() {
    if (anim) {
        anim->SetFinishCallback(nullptr);
    }
}

bool EvasiveStep::MakeAbortable(Context&, int priority, const Event*) {
    if (priority != kAbortUrgent && priority != kAbortImmediate) {
        return false;
    }
    if (anim) {
        anim->blendDelta = -4.0f;
        anim->SetFinishCallback(nullptr);
        anim = nullptr;
    }
    return true;
}

bool EvasiveStep::ProcessPed(Context& c) {
    PedThreatState state;
    if (finished || !Resolve(c, entity, state)) {
        return true;
    }
    if (!anim) {
        anim = c.anims.BlendAnimation(c.clump, 0, kAnimEvStep, 8.0f); // 0x655EA0
        if (!anim) {
            return true;
        }
        anim->flags = static_cast<std::uint16_t>(anim->flags & ~kAnimBlendAutoRemove);
        anim->SetFinishCallback(EvasiveStepFinishCallback{this});
    }
    return false;
}

// --- CTaskSimpleEvasiveDive ---------------------------------------------------------------

EvasiveDive::~EvasiveDive() {
    if (anim) {
        anim->SetFinishCallback(nullptr);
    }
}

bool EvasiveDive::MakeAbortable(Context&, int priority, const Event* event) {
    if (priority == kAbortImmediate) {
        if (anim) {
            anim->blendDelta = -1000.0f;
        }
        return true;
    }
    // Only the vehicle that hits the ped after all interrupts the dive.
    return event && event->type == kEventDamage && event->damage && event->damage->sourceType == DamageSource::Vehicle &&
           (event->damage->weapon == weapon_type::RammedByCar || event->damage->weapon == weapon_type::RunOverByCar);
}

bool EvasiveDive::ProcessPed(Context& c) {
    if (finished) {
        return true;
    }
    if (!anim) {
        anim = c.anims.BlendAnimation(c.clump, 0, kAnimEvDive, 8.0f); // 0x655F20
        if (!anim) {
            return true;
        }
        anim->SetFinishCallback(EvasiveDiveFinishCallback{this});
    }
    return false;
}

// --- CTaskComplexSequence -----------------------------------------------------------------

std::unique_ptr<Task> Sequence::CreateFirstSubTask(Context& c) {
    next = 0;
    return CreateNextSubTask(c);
}

std::unique_ptr<Task> Sequence::CreateNextSubTask(Context&) {
    return next < tasks.size() ? std::move(tasks[next++]) : nullptr;
}

// --- CTaskComplexWander -------------------------------------------------------------------

Wander::Wander(std::int32_t moveState, std::uint8_t direction, bool sensibly, float radius, std::uint16_t randomSeed)
    : moveState(moveState), radius(radius) {
    wander.direction = direction;
    wander.wanderSensibly = sensibly;
    wander.randomSeed = randomSeed;
}

void Wander::SetDir(std::uint8_t direction) {
    if (wander.direction != direction) {
        wander.direction = direction;
        newDirection = true;
    }
}

std::unique_ptr<Task> Wander::Next(Context& c, bool first) {
    const PathFind* paths = c.reactions ? c.reactions->paths : nullptr;
    const std::uint32_t now = c.in.timeInMilliseconds;
    if (first) {
        wander.hasTarget = false;
        wander.waitUntil = 0;
    }
    // PedWander::Step with a radius no ped is outside of: the next node, as CreateNextSubTask
    // asks for after the CTaskSimpleGoToPoint finished.
    const bool moving = paths && wander.Step(*paths, c.ped.matrix.position, c.in.frameCounter, now, 1.0e9f);
    if (!wander.hasTarget) {
        // No node to go to. The exe scratches its head (CTaskSimpleScratchHead) and tries again.
        return std::make_unique<StandStill>(2000, false, false, 8.0f);
    }
    if (!moving && wander.waitUntil > now) {
        // The turn at a dead end and the red pedestrian light: the ped stands meanwhile.
        return std::make_unique<StandStill>(static_cast<std::int32_t>(wander.waitUntil - now), false, false, 8.0f);
    }
    auto go = std::make_unique<GoToPoint>(moveState, wander.target, radius);
    go->firstFrame = false;
    return go;
}

std::unique_ptr<Task> Wander::CreateFirstSubTask(Context& c) {
    return Next(c, true);
}

std::unique_ptr<Task> Wander::CreateNextSubTask(Context& c) {
    if (sub->Type() == ped_task::StandStill) {
        if (!wander.hasTarget) {
            return Next(c, true);
        }
        return std::make_unique<GoToPoint>(moveState, wander.target, radius);
    }
    return Next(c, false);
}

std::unique_ptr<Task> Wander::ControlSubTask(Context& c) {
    const bool going = sub->Type() == ped_task::GoToPoint;
    if (newDirection && going) {
        newDirection = false;
        wander.lastNode = {};
        wander.nextNode = {};
        return CreateFirstSubTask(c);
    }
    if (going) {
        static_cast<GoToPoint&>(*sub).moveState = moveState;
    }
    return nullptr;
}

// --- CTaskComplexSmartFleePoint -----------------------------------------------------------

SmartFleePoint::SmartFleePoint(const Vector3& point, bool scream, float safeDistance, std::int32_t time, std::uint32_t now)
    : fleePoint(point), scream(scream), time(time), safeDistance(safeDistance) {
    if (time != -1) {
        timer.start = now;
        timer.interval = time;
        timer.started = true;
    }
}

bool SmartFleePoint::MakeAbortable(Context& c, int priority, const Event* event) {
    if (priority == kAbortLeisure) {
        time = -1;
        timer.SetAsOutOfTime(c.in.timeInMilliseconds);
    }
    return sub->MakeAbortable(c, priority, event);
}

void SmartFleePoint::SetFleePosition(const Vector3& point, float distance, bool newScream) {
    if (fleePoint.x == point.x && fleePoint.y == point.y && fleePoint.z == point.z && safeDistance == distance) {
        return;
    }
    fleePoint = point;
    safeDistance = distance;
    newFleePoint = true;
    scream = newScream;
}

std::uint8_t SmartFleePoint::ComputeFleeDir(Context& c) const {
    const Vector3& position = c.ped.matrix.position;
    return NodeHeadingFromVector(position.x - fleePoint.x, position.y - fleePoint.y);
}

std::unique_ptr<Task> SmartFleePoint::StandStillAfterFlee(Context& c) {
    // SetDefaultTaskWanderDir (0x65BE00): the ped's default wander goes on from the flee's
    // nodes in the flee's direction (CTaskComplexWander::ContinueFrom 0x669D50).
    if (c.defaultWander && sub && sub->Type() == ped_task::Wander) {
        const PedWander& from = static_cast<const Wander&>(*sub).wander;
        PedWander& to = *c.defaultWander;
        if (!(to.lastNode == from.lastNode) || !(to.nextNode == from.nextNode)) {
            to.lastNode = from.lastNode;
            to.nextNode = from.nextNode;
            to.direction = from.direction;
            to.target = from.target;
            to.hasTarget = from.hasTarget;
        }
    }
    return std::make_unique<StandStill>(0, false, false, 8.0f);
}

std::unique_ptr<Task> SmartFleePoint::CreateFirstSubTask(Context& c) {
    startPosition = c.ped.matrix.position;
    // A ped in a vehicle leaves it first (CTaskComplexLeaveAnyCar): no vehicle peds here.
    direction = ComputeFleeDir(c);
    return std::make_unique<Wander>(moveState, direction, false, 0.5f, c.ped.randomSeed);
}

std::unique_ptr<Task> SmartFleePoint::CreateNextSubTask(Context&) {
    // After the stand still a ped that ran (move state 6) looks around and catches its breath
    // (FLEE_LKAROUND_01, CTaskSimpleTired); the flee itself sprints (7), so the task ends.
    return nullptr;
}

std::unique_ptr<Task> SmartFleePoint::ControlSubTask(Context& c) {
    if (sub->Type() != ped_task::Wander) {
        return nullptr;
    }
    auto& wander = static_cast<Wander&>(*sub);
    if (scream) {
        c.said = kSayPanic;
        c.saidProbability = 0.1f;
    }
    wander.moveState = moveState;
    const std::uint32_t now = c.in.timeInMilliseconds;
    if (newFleePoint) {
        newFleePoint = false;
        if (timer.started) {
            timer.start = now;
            timer.interval = time;
        }
        const std::uint8_t dir = ComputeFleeDir(c);
        if (dir != direction) {
            direction = dir;
            wander.SetDir(dir);
        }
        return nullptr;
    }
    if (timer.started && timer.IsOutOfTime(now)) {
        return StandStillAfterFlee(c);
    }
    const Vector3& position = c.ped.matrix.position;
    const float safe = safeDistance * safeDistance;
    const auto squared = [&](const Vector3& point) {
        const float x = point.x - position.x, y = point.y - position.y, z = point.z - position.z;
        return y * y + x * x + z * z;
    };
    // Far enough from the threat and from where the flee began.
    if (squared(fleePoint) > safe && squared(startPosition) > safe) {
        return StandStillAfterFlee(c);
    }
    return nullptr;
}

// --- CTaskComplexSmartFleeEntity ----------------------------------------------------------

std::unique_ptr<Task> SmartFleeEntity::CreateFirstSubTask(Context& c) {
    PedThreatState state;
    if (!Resolve(c, entity, state)) {
        return nullptr;
    }
    positionTimer.Start(c.in.timeInMilliseconds, period);
    position = state.matrix.position;
    return std::make_unique<SmartFleePoint>(position, scream, safeDistance, time, c.in.timeInMilliseconds);
}

std::unique_ptr<Task> SmartFleeEntity::CreateNextSubTask(Context&) {
    return nullptr;
}

std::unique_ptr<Task> SmartFleeEntity::ControlSubTask(Context& c) {
    PedThreatState state;
    if (!Resolve(c, entity, state)) {
        sub->MakeAbortable(c, kAbortLeisure, nullptr);
        return nullptr;
    }
    if (sub->Type() != ped_task::SmartFleePoint) {
        return nullptr;
    }
    auto& flee = static_cast<SmartFleePoint&>(*sub);
    flee.moveState = moveState;
    const std::uint32_t now = c.in.timeInMilliseconds;
    if (positionTimer.IsOutOfTime(now)) {
        positionTimer.Start(now, period);
        const Vector3& current = state.matrix.position;
        const float x = current.x - position.x, y = current.y - position.y, z = current.z - position.z;
        if (x * x + y * y + z * z >= tolerance * tolerance) {
            position = current;
            flee.SetFleePosition(position, safeDistance, scream);
            if (moveState == kMoveJog || moveState == kMoveRun || moveState == kMoveSprint) {
                ++c.reactions->seenPanickedPedEvents; // CEventSeenPanickedPed to the global group
            }
        }
    }
    return nullptr;
}

// --- CTaskComplexReactToGunAimedAt --------------------------------------------------------

std::unique_ptr<Task> ReactToGunAimedAt::CreateFirstSubTask(Context&) {
    return std::make_unique<Pause>(0); // 1 to 2 s first for a ped in a vehicle
}

std::unique_ptr<Task> ReactToGunAimedAt::CreateNextSubTask(Context& c) {
    PedThreatState aimer;
    const bool exists = Resolve(c, aimedBy, aimer);
    const Vector3& position = c.ped.matrix.position;
    switch (sub->Type()) {
    case ped_task::Pause:
        if (!exists) {
            return nullptr;
        }
        // CVector2D::Heading of the way to the aimer.
        return std::make_unique<AchieveHeading>(
            std::atan2(-(aimer.matrix.position.x - position.x), aimer.matrix.position.y - position.y));
    case ped_task::AchieveHeading:
        if (c.profile && (c.profile->statFlags & 0x80) != 0) {
            return std::make_unique<RunAnim>(ped_task::Cower, 0, kAnimHandsCower, 4.0f, false, 0);
        }
        // CPed::Say(CTX_GLOBAL_GUN_COOL), then the hands go up for 3 to 5 s.
        return std::make_unique<RunAnim>(ped_task::HandsUp, 0, kAnimHandsUp, 4.0f, true,
            c.reactions && c.reactions->random
                ? static_cast<std::int32_t>(static_cast<float>(c.reactions->random->Next()) * 3.0517578e-05f * 2000.0f) + 3000
                : 3000);
    case ped_task::Cower:
        return std::make_unique<SmartFleeEntity>(aimedBy, false, 60.0f, 1000000, 1000, 1.0f);
    case ped_task::HandsUp: {
        if (!exists) {
            return nullptr;
        }
        wanderTimer.Start(c.in.timeInMilliseconds, 10000);
        const std::uint8_t away =
            NodeHeadingFromVector(position.x - aimer.matrix.position.x, position.y - aimer.matrix.position.y);
        // CTaskComplexWanderStandard(PEDMOVE_WALK, away).
        return std::make_unique<Wander>(kMoveWalk, away, true, 0.5f, c.ped.randomSeed);
    }
    default:
        return nullptr;
    }
}

std::unique_ptr<Task> ReactToGunAimedAt::ControlSubTask(Context& c) {
    PedThreatState aimer;
    if (!Resolve(c, aimedBy, aimer)) {
        dropSubTask = true;
        return nullptr;
    }
    if (sub->Type() == ped_task::Wander && wanderTimer.IsOutOfTime(c.in.timeInMilliseconds) &&
        sub->MakeAbortable(c, kAbortLeisure, nullptr)) {
        dropSubTask = true;
    }
    return nullptr;
}

// --- CTaskComplexEvasiveStep --------------------------------------------------------------

std::unique_ptr<Task> ComplexEvasiveStep::CreateFirstSubTask(Context&) {
    return std::make_unique<AchieveHeading>(GetRadianAngleBetweenPoints(-direction.x, -direction.y, 0.0f, 0.0f), 2.0f, 0.2f);
}

std::unique_ptr<Task> ComplexEvasiveStep::CreateNextSubTask(Context&) {
    if (sub->Type() == ped_task::AchieveHeading) {
        return std::make_unique<EvasiveStep>(entity);
    }
    return nullptr;
}

// --- CTaskComplexEvasiveDiveAndGetUp ------------------------------------------------------

bool EvasiveDiveAndGetUp::MakeAbortable(Context& c, int priority, const Event* event) {
    const bool aborted = sub->MakeAbortable(c, priority, event);
    if (aborted && priority == kAbortImmediate) {
        if (AnimBlendAssociation* dive = RpAnimBlendClumpGetAssociation(c.clump, kAnimEvDive)) {
            dive->blendDelta = -1000.0f;
        }
    }
    return aborted;
}

std::unique_ptr<Task> EvasiveDiveAndGetUp::CreateFirstSubTask(Context&) {
    if (achieveHeading) {
        return std::make_unique<AchieveHeading>(std::atan2(-direction.x, direction.y), 2.0f);
    }
    return std::make_unique<EvasiveDive>();
}

std::unique_ptr<Task> EvasiveDiveAndGetUp::CreateNextSubTask(Context& c) {
    switch (sub->Type()) {
    case ped_task::AchieveHeading:
        return std::make_unique<EvasiveDive>();
    case ped_task::EvasiveDive:
        return std::make_unique<Pause>(unconsciousTime);
    case ped_task::Pause: {
        // The dive ends lying across the heading it began with.
        const float angle = LimitRadianAngle(c.ped.currentRotation - 1.5707964f);
        c.ped.currentRotation = angle;
        c.player.currentRotation = angle;
        SetAimingRotation(c, angle);
        return std::make_unique<GetUp>();
    }
    default:
        return nullptr;
    }
}

// --- The response trees --------------------------------------------------------------------

std::unique_ptr<Complex> MakeResponseTask(Context& c, const PedResponse& r) {
    const auto single = [](std::unique_ptr<Task> task) { return std::make_unique<Single>(std::move(task)); };
    switch (r.kind) {
    case PedResponse::Kind::SmartFleeEntity:
        return std::make_unique<SmartFleeEntity>(r.source, r.scream, r.safeDistance, r.time, r.positionCheckPeriod,
                                                 r.positionChangeTolerance);
    case PedResponse::Kind::ReactToGunAimedAt:
        return std::make_unique<ReactToGunAimedAt>(r.source);
    case PedResponse::Kind::Cower:
        return single(std::make_unique<RunAnim>(ped_task::Cower, 0, kAnimHandsCower, 4.0f, false, 0));
    case PedResponse::Kind::HandsUp:
        return single(std::make_unique<RunAnim>(ped_task::HandsUp, 0, kAnimHandsUp, 4.0f, true, r.time));
    case PedResponse::Kind::EvasiveStep:
        return std::make_unique<ComplexEvasiveStep>(r.source, r.direction);
    case PedResponse::Kind::EvasiveDiveAndGetUp:
        return std::make_unique<EvasiveDiveAndGetUp>(r.source, 0, r.direction, true);
    case PedResponse::Kind::ShakeFist:
        return single(std::make_unique<ShakeFist>());
    case PedResponse::Kind::AchieveHeading:
        return single(std::make_unique<AchieveHeading>(r.heading, 0.5f, 0.2f));
    case PedResponse::Kind::KillPedOnFoot:
        // CTaskComplexKillPedOnFoot(source, -1, 0, 0, 0, true); without the fight's services
        // (context.combat) the port makes no tree.
        if (!c.combat || !c.combatProfile) {
            return nullptr;
        }
        return std::make_unique<KillPedOnFoot>(r.source, -1, c.in.timeInMilliseconds);
    case PedResponse::Kind::FaceAndShakeFist: {
        auto sequence = std::make_unique<Sequence>();
        sequence->tasks.push_back(std::make_unique<AchieveHeading>(r.heading, 0.5f, 0.2f));
        sequence->tasks.push_back(std::make_unique<ShakeFist>());
        return sequence;
    }
    default:
        return nullptr;
    }
}

}

namespace sa {

PedJumpTask::PedJumpTask(PedJumpContext& context, const PedResponse& response)
    : root_(jumptask::MakeResponseTask(context, response)) {
    if (root_) {
        jumptask::AddSubTasks(root_.get(), context);
    }
    if (!root_ || !jumptask::LastOf(root_.get())->IsSimple()) {
        root_.reset();
        status_ = PedJumpStatus::Finished;
    }
}

}
