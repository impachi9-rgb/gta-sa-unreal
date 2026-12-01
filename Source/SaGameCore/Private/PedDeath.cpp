// CTaskComplexDie, CTaskSimpleDie and CTaskSimpleDrown from the gta_sa.exe 1.0 US disassembly, for
// a ped on foot killed by the world (a fall or drowning).
#include "PedJumpInternal.h"
#include "PedPhysicsInternal.h"

namespace sa::jumptask {
namespace {

constexpr std::int32_t kPedStateNone = 0, kPedStateDie = 0x36, kPedStateDead = 0x37, kPedStateArrested = 0x3F;
constexpr std::uint16_t kAnimPlaying = 0x1, kAnimPartial = 0x10;
constexpr std::uint32_t kSubmergedInWater = PedPhysicalFlag::kSubmergedInWater;
constexpr std::uint32_t kKeepTasksAfterCleanUp = 0x20; // m_nFourthPedFlags

// CPed::ClearAll (0x5E5320).
void ClearAll(PedPhysicsState& ped) {
    const bool busy = (ped.pedFlags[0] & 0x600) != 0 || ped.pedState == kPedStateDie || ped.pedState == kPedStateDead ||
        ped.pedState == kPedStateArrested;
    if (busy && ped.pedState != kPedStateDead) {
        return;
    }
    ped.pedFlags[0] |= 0x2000;
    ped.pedFlags[1] &= 0x7FFFFFEFu; // bKnockedUpIntoAir, bKnockedOffBike
    ped.pedState = kPedStateNone;
}

// CPed::StopNonPartialAnims (0x5DED10).
void StopNonPartialAnims(AnimBlendClump& clump) {
    for (AnimBlendAssociation& a : clump.associations) {
        if ((a.flags & kAnimPartial) == 0) {
            a.flags = static_cast<std::uint16_t>(a.flags & ~kAnimPlaying);
        }
    }
}

}

void DieFinishCallback::operator()(AnimBlendAssociation&) const {
    task->animFinished = true;
    task->anim = nullptr;
}

SimpleDie::~SimpleDie() {
    if (anim) {
        anim->SetFinishCallback(nullptr);
    }
}

void SimpleDie::StartAnim(Context& c) {
    anim = c.anims.BlendAnimation(c.clump, animGroup, animId, blendDelta);
    if (!anim) {
        return;
    }
    anim->SetFinishCallback(DieFinishCallback{this});
    anim->flags = static_cast<std::uint16_t>(anim->flags & ~0x8u); // 0x63756A: and byte [+0x2E], 0xF7
    if (speed > 0.0f) {
        anim->speed = speed;
    }
    ClearAll(c.ped);
    c.ped.health = 0.0f;
    StopNonPartialAnims(c.clump);
    c.ped.deathTime = c.in.timeInMilliseconds; // m_nDeathTime (+0x750)
}

bool SimpleDie::MakeAbortable(Context& c, int priority, const Event* event) {
    if (priority == kAbortImmediate) {
        if (anim) {
            anim->blendDelta = -1000.0f;
        }
        // SetPedState(IDLE), SetMoveState(STILL), SetMoveAnim: the host's default task resumes.
        c.ped.pedState = 1;
        c.ped.moveState = 1;
        c.ped.pedFlags[3] &= ~kKeepTasksAfterCleanUp;
        return true;
    }
    if (event && event->type == 0x0A) { // EVENT_DEATH
        c.ped.pedFlags[3] &= ~kKeepTasksAfterCleanUp;
        return true;
    }
    return false;
}

bool SimpleDie::ProcessPed(Context& c) {
    PedPhysicsState& ped = c.ped;
    c.slopePitch = true;
    if (drown && drownStart) { // CTaskSimpleDrown::ProcessPed (0x639900)
        ped.pedState = kPedStateDie;
        ped.pedFlags[0] &= ~PedFlag::kIsInTheAir;
        c.drowned = true; // the focus player's STAT_TIMES_DROWNED
        drownStart = false;
    }
    if (animFinished || animId == jump_anim::NoAnimationSet) {
        ped.pedFlags[3] |= kKeepTasksAfterCleanUp;
        if (!alreadyDead) {
            const bool standingStill = ped.IsStanding() &&
                (ped.standingOnEntity < 0 || IsPlayer(ped) ||
                 (pedphys::PhysicalFlags(c.physics, ped.standingOnEntity) & PedPhysicalFlag::kDisableCollisionForce) != 0);
            if ((ped.physicalFlags & kSubmergedInWater) != 0 || (ped.entityFlags & PedEntityFlag::kUsesCollision) == 0 ||
                (ped.physicalFlags & PedPhysicalFlag::kDontApplySpeed) != 0 || standingStill) {
                c.deathEvent = true; // CEventDeath(m_animId == ANIM_ID_DROWN) added to the ped's group
                alreadyDead = true;
                ped.pedFlags[3] &= ~kKeepTasksAfterCleanUp;
            }
        }
    } else if (!anim) {
        StartAnim(c);
        ped.pedState = kPedStateDie;
    }
    return false;
}

bool ComplexDie::MakeAbortable(Context& c, int priority, const Event* event) {
    return (priority == kAbortUrgent || priority == kAbortImmediate) && sub->MakeAbortable(c, priority, event);
}

std::unique_ptr<Task> ComplexDie::CreateNextSubTask(Context&) {
    return nullptr; // TASK_SIMPLE_DIE / TASK_SIMPLE_DROWN never end; bKilledByStealth is not ported
}

void ComplexDie::SayDeathSample(Context& c) const {
    // 0x630100: CPed::Say(context, 0, 1.0, false, false, false) with gta-reversed's
    // CTX_GLOBAL_PAIN_DEATH_DROWN (0x155), _HIGH (0x156), _LOW (0x157); an explosion says nothing.
    switch (weapon) {
    case weapon_type::RammedByCar:
    case weapon_type::RunOverByCar:
        c.said = 0x156;
        return;
    case weapon_type::Explosion:
        return;
    case weapon_type::Drowning:
        c.said = 0x155;
        return;
    case weapon_type::Fall:
        c.said = 0x156;
        if (c.in.blood) {
            c.pedAudioEvent = 0x77; // CAEPedAudioEntity::AddAudioEvent(AE_PED_CRUNCH, 0, 1.0, ped)
        }
        return;
    default:
        c.said = 0x157;
        return;
    }
}

std::unique_ptr<Task> ComplexDie::CreateFirstSubTask(Context& c) {
    // A ped on foot: no car branches, no fall to death.
    SayDeathSample(c); // 0x6302F2
    c.ped.pedState = kPedStateDie;
    if (weapon == weapon_type::Drowning) {
        auto drown = std::make_unique<SimpleDie>(0, jump_anim::Drown, 4.0f, 0.0f); // CTaskSimpleDrown (0x62FEC0)
        drown->drown = true;
        drown->drownStart = true;
        return drown;
    }
    return std::make_unique<SimpleDie>(animGroup, animId, blendDelta, speed);
}

}

namespace sa {

PedJumpTask::PedJumpTask(PedJumpContext& context, const PedFallAndGetUpResponse& fall)
    : root_(std::make_unique<jumptask::FallAndGetUp>(fall.animId, fall.animGroup, fall.downTime)) {
    jumptask::AddSubTasks(root_.get(), context);
    if (!jumptask::LastOf(root_.get())->IsSimple()) {
        root_.reset();
        status_ = PedJumpStatus::Finished;
    }
}

PedJumpTask::PedJumpTask(PedJumpContext& context, const PedDieResponse& die)
    : root_(std::make_unique<jumptask::ComplexDie>(die.weapon, die.animGroup, die.animId, die.blendDelta, die.speed)) {
    jumptask::AddSubTasks(root_.get(), context);
    if (!jumptask::LastOf(root_.get())->IsSimple()) {
        root_.reset();
        status_ = PedJumpStatus::Finished;
    }
}

}
