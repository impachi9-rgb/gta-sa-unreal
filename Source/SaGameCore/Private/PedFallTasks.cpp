// CTaskSimpleFall and CTaskSimpleGetUp from the gta_sa.exe 1.0 US disassembly. The game thread
// runs the x87 unit at single precision, so every operation rounds to float in the order written.
#include "PedJumpInternal.h"

#include <bit>

namespace sa::jumptask {
namespace {

constexpr std::uint32_t kStanding = PedFlag::kIsStanding;
constexpr std::int32_t kPedStateIdle = 1, kPedStateArrested = 0x3F;
constexpr std::uint32_t kMaxPlayerDownTime = 500; // CTaskSimpleFall::m_nMaxPlayerDownTime (0x8D2EF4)
constexpr std::uint16_t kAnimFront = 0x800;       // ANIMATION_IS_FRONT (+0x2E)

AnimBlendAssociation* Get(Context& c, std::int32_t animId) {
    return RpAnimBlendClumpGetAssociation(c.clump, animId);
}

// The low byte of the flags, which the exe changes with byte operations.
void OrFlagsByte(AnimBlendAssociation& a, std::uint8_t bits) {
    a.flags = static_cast<std::uint16_t>(a.flags | bits);
}
void AndFlagsByte(AnimBlendAssociation& a, std::uint8_t mask) {
    a.flags = static_cast<std::uint16_t>(a.flags & (0xFF00u | mask));
}

}

AnimBlendAssociation* GetFirstAssociation(AnimBlendClump& clump, std::uint16_t flags) {
    for (AnimBlendAssociation& a : clump.associations) {
        if ((a.flags & flags) != 0) {
            return &a;
        }
    }
    return nullptr;
}

std::uint32_t TimeStepInMs(float timeStep) {
    const float ms = timeStep * 0.02f * 1000.0f;
    return static_cast<std::uint32_t>(static_cast<std::int64_t>(ms));
}

// --- CTaskSimpleFall ----------------------------------------------------------------------

void FallFinishCallback::operator()(AnimBlendAssociation&) const {
    task->anim = nullptr;
    task->finished = true;
}

Fall::~Fall() {
    if (anim) {
        anim->SetFinishCallback(nullptr);
    }
}

bool Fall::ProcessPed(Context& c) {
    PedPhysicsState& ped = c.ped;
    c.slopePitch = true;                          // CPedIK bSlopePitch (+0x528 |= 8)
    ped.pedFlags[2] |= PedFlag::kFallenDown;
    if (finished && ((ped.pedFlags[0] & kStanding) != 0 || (ped.pedFlags[1] & PedFlag::kIsDrowning) != 0)) {
        // A frame's truncated milliseconds (sim-rate: this step's share of the 30 FPS frame's;
        // HighFpsFixes taskTimers).
        const std::uint32_t step = c.in.rate.FrameMs(TimeStepInMs(c.in.timeStep));
        if (currentDownTime <= step) {
            currentDownTime = 0;
            return true;
        }
        currentDownTime -= step;
        // 0x67FB55: a player down longer than 500 ms, not being arrested, with a pad that has the
        // controls, gets up after 500 ms.
        if (currentDownTime > kMaxPlayerDownTime && IsPlayer(ped) && (ped.pedFlags[2] & PedFlag::kIsBeingArrested) == 0 &&
            ped.pedState != kPedStateArrested && c.pad && c.pad->disablePlayerControls == 0) {
            currentDownTime = kMaxPlayerDownTime - step;
        }
        return false;
    }
    if (!anim && !finished) {
        StartAnim(c);
    }
    ProcessFall(c);
    return false;
}

bool Fall::StartAnim(Context& c) {
    if (c.in.attached) {
        return false;
    }
    if (animId == jump_anim::NoAnimationSet) {
        anim = Get(c, jump_anim::BikeFallOff);
        if (!anim) {
            anim = Get(c, jump_anim::BikeFallR);
        }
        if (anim) {
            anim->SetFinishCallback(FallFinishCallback{this});
        }
        return true;
    }
    anim = Get(c, animId);
    if (anim) {
        // 0x67CABA: the clip already on the clump starts again from blend 0.
        anim->SetCurrentTime(0.0f);
        anim->blendAmount = 0.0f;
        anim->blendDelta = 8.0f;
        OrFlagsByte(*anim, kAnimPlaying | kAnimBlendAutoRemove);
        AndFlagsByte(*anim, 0xF7);
        anim->SetFinishCallback(FallFinishCallback{this});
        return true;
    }
    anim = c.anims.BlendAnimation(c.clump, animGroup, animId, 8.0f);
    if (!anim) {
        return true; // the exe would dereference a missing clip
    }
    OrFlagsByte(*anim, kAnimBlendAutoRemove);
    AndFlagsByte(*anim, 0xF7);
    anim->SetFinishCallback(FallFinishCallback{this});
    if (animId == jump_anim::BikeFallR) {
        anim->SetCurrentTime(std::bit_cast<float>(0x3ECCCCCDu)); // 0.4
    }
    return true;
}

void Fall::ProcessFall(Context& c) {
    PedPhysicsState& ped = c.ped;
    const bool knocked = (ped.pedFlags[1] & (PedFlag::kKnockedUpIntoAir | PedFlag::kKnockedOffBike)) != 0;
    const bool standing = (ped.pedFlags[0] & kStanding) != 0;
    if (IsPlayer(ped) && knocked && !standing) {
        AnimBlendAssociation* first = GetFirstAssociation(c.clump, kAnimPartial);
        AnimBlendAssociation* fall = nullptr;
        if (first && (first->animId == jump_anim::FallBack || first->animId == jump_anim::FallFront)) {
            fall = first;
        } else {
            fall = Get(c, jump_anim::FallBack);
            if (!fall) {
                fall = Get(c, jump_anim::FallFront);
            }
        }
        if (!fall) {
            if (first && first->currentTime > first->hierarchy->totalTime * 0.8f) {
                const bool front = (first->flags & kAnimFront) != 0;
                c.anims.BlendAnimation(c.clump, 0, front ? jump_anim::FallFront : jump_anim::FallBack, 8.0f);
            }
            return;
        }
        // 0x6785AD: the loop of the knocked-up fall restarts at 0.667 s.
        if (fall->blendAmount > 0.3f && fall->blendDelta >= 0.0f && fall->currentTime > 0.667f &&
            fall->currentTime - fall->timeStep <= 0.667f) {
            fall->SetCurrentTime(0.0f);
            fall->flags = static_cast<std::uint16_t>(fall->flags | kAnimPlaying);
        }
        return;
    }
    if (knocked && standing && (ped.pedFlags[0] & PedFlag::kWasStanding) == 0) {
        AnimBlendAssociation* fall = Get(c, jump_anim::FallBack);
        if (!fall) {
            fall = Get(c, jump_anim::FallFront);
        }
        if (fall) {
            ped.pedFlags[1] &= ~PedFlag::kKnockedUpIntoAir;
            fall->speed = 3.0f;
            return;
        }
        AnimBlendAssociation* first = GetFirstAssociation(c.clump, kAnimPartial);
        if (first && (first->flags & kAnimPlaying) == 0) {
            ped.pedFlags[1] &= ~PedFlag::kKnockedUpIntoAir;
        }
    }
}

bool Fall::MakeAbortable(Context& c, int priority, const Event* event) {
    AnimBlendAssociation* fall = Get(c, jump_anim::FallFront);
    if (!fall) {
        fall = Get(c, jump_anim::FallBack);
    }
    if (priority == kAbortImmediate) {
        if (AnimBlendAssociation* own = Get(c, animId)) {
            own->blendDelta = -1000.0f;
        }
        if (fall) {
            fall->blendDelta = -1000.0f;
        }
        finished = true;
        currentDownTime = 0;
        return true;
    }
    // 0x6783E6: an urgent damage once the health is below 1, being in water (0x42), a priority 71
    // script command or EVENT_STUCK_IN_AIR (0x5D).
    if (priority != kAbortUrgent || !event ||
        !((event->type == kEventDamage && c.ped.health < 1.0f) || event->type == 0x42 || event->priority == 0x47 ||
          event->type == 0x5D)) {
        return false;
    }
    const float delta = event->type == 0x42 || event->type == 0x5D ? -8.0f : -2.0f;
    if (fall) {
        fall->blendDelta = delta;
    }
    if (anim) {
        anim->blendDelta = delta;
        anim->SetFinishCallback(nullptr);
    }
    anim = nullptr;
    finished = true;
    currentDownTime = 0;
    return true;
}

// --- CTaskComplexFallAndGetUp -------------------------------------------------------------

// 0x6787F0: an immediate abort goes to the subtask; an arrested ped (PEDSTATE_ARRESTED 0x3F or
// bIsBeingArrested) never aborts; a leisurely one waits for the fall to end and drops the time
// on the ground.
bool FallAndGetUp::MakeAbortable(Context& c, int priority, const Event* event) {
    if (priority == kAbortImmediate) {
        return sub->MakeAbortable(c, kAbortImmediate, event);
    }
    if (c.ped.pedState == 0x3F || (c.ped.pedFlags[2] & PedFlag::kIsBeingArrested) != 0) {
        return false;
    }
    if (priority == kAbortUrgent) {
        return sub->MakeAbortable(c, priority, event);
    }
    if (sub->Type() == task_type::SimpleFall) {
        return false;
    }
    downTime = 0;
    return sub->MakeAbortable(c, priority, event);
}

// 0x678870 (CreateSubTask 0x678900).
std::unique_ptr<Task> FallAndGetUp::CreateFirstSubTask(Context&) {
    return std::make_unique<Fall>(animId, animGroup, downTime);
}

// 0x67CB70: the get-up follows the fall; after the get-up the task is finished.
std::unique_ptr<Task> FallAndGetUp::CreateNextSubTask(Context&) {
    if (sub->Type() == task_type::SimpleFall) {
        return std::make_unique<GetUp>();
    }
    return nullptr;
}

// --- CTaskSimpleGetUp ---------------------------------------------------------------------

void GetUpFinishCallback::operator()(AnimBlendAssociation&) const {
    task->finished = true;
    task->anim->blendDelta = -1000.0f;
    task->anim = nullptr;
    task->gotUp = true;
}

GetUp::~GetUp() {
    if (anim) {
        anim->SetFinishCallback(nullptr);
    }
}

bool GetUp::ProcessPed(Context& c) {
    PedPhysicsState& ped = c.ped;
    c.slopePitch = true;
    if (finished) {
        return true;
    }
    if (!anim) {
        StartAnim(c);
    }
    if (anim) {
        ped.pedFlags[3] &= ~PedFlag::kStuckUnderCar;
    }
    if (!anim || anim->hierarchy->totalTime * 0.75f > anim->currentTime) {
        ped.pedFlags[2] |= PedFlag::kFallenDown;
    }
    return false;
}

bool GetUp::StartAnim(Context& c) {
    PedPhysicsState& ped = c.ped;
    // 0x67C791: CPedPlacement::IsPositionClearOfCars (0x616A40) is not ported (CWorld's sphere
    // test does not walk the vehicle lists): no vehicle is found on the ped.
    // 0x67C7CA: the vehicle that knocked the ped down (m_pEntityIgnoredCollision; no bike, no sub
    // type 2) keeps it down while their collision models touch, looked at every eighth frame.
    const PedJumpInputs::IgnoredVehicle& vehicle = c.in.ignoredVehicle;
    if (ped.entityIgnoredCollision >= 0 && vehicle.valid && vehicle.vehicleType != PedVehicleType::kBike &&
        vehicle.vehicleSubType != 2) {
        bool under = true;
        if ((((ped.randomSeed & 0xFFu) + c.in.frameCounter - 3u) & 7u) == 0) {
            std::array<ColPoint, 32> points{};
            under = vehicle.model && ProcessColModels(ped.matrix, c.physics.PedColModel(), vehicle.matrix,
                                                      *vehicle.model, points, nullptr, nullptr, false) > 0;
        }
        if (under) {
            // 0x67C870: bStuckUnderCar; the player is run over by the frame's time step, another
            // ped by 1000 once the player's controls are off. The task stays where it is.
            ped.pedFlags[3] |= PedFlag::kStuckUnderCar;
            float damage = 1000.0f;
            if (IsPlayer(ped)) {
                damage = c.in.timeStep;
                if (!(damage > 0.0f)) {
                    return false;
                }
            } else if (!c.in.playerControlsDisabled) {
                return false;
            }
            c.physics.stuckUnderCarDamage.push_back(damage);
            return false;
        }
    }
    ped.entityIgnoredCollision = -1; // 0x67C995
    const bool front = GetFirstAssociation(c.clump, kAnimFront) != nullptr;
    anim = c.anims.BlendAnimation(c.clump, 0, front ? jump_anim::GetUpFront : jump_anim::GetUp, 1000.0f);
    if (anim) { // the exe would dereference a missing clip
        anim->SetFinishCallback(GetUpFinishCallback{this});
    }
    c.ped.pedState = kPedStateIdle; // CPed::SetPedState(PEDSTATE_IDLE) (0x5E4500)
    return true;
}

bool GetUp::MakeAbortable(Context& c, int priority, const Event* event) {
    if (priority == kAbortImmediate) {
        if (anim) {
            anim->blendDelta = -1000.0f;
        }
        c.ped.pedFlags[3] &= ~PedFlag::kStuckUnderCar;
        return true;
    }
    if (priority != kAbortUrgent) {
        return false;
    }
    // 0x678028: a fatal damage event aborts; a damage event older than three frames does not
    // release the animation; other events below priority 61 do not abort (CEventInAir has 61).
    bool fatal = false, late = false;
    if (event) {
        if (event->type == kEventDamage && event->damage) {
            if (event->damage->response.healthZero) {
                fatal = true; // m_bAddToEventGroup is always set here
            } else {
                const std::uint32_t elapsed = c.in.timeInMilliseconds - event->damage->startTime;
                // Three frames (sim-rate: three 30 FPS frames).
                const float frameStep = c.in.rate.scaled ? c.in.timeStep / c.in.rate.frames : c.in.timeStep;
                late = static_cast<double>(elapsed) > static_cast<double>(TimeStepInMs(frameStep)) * 3.0;
            }
        } else if (event->priority < 0x3D) {
            return false;
        }
    }
    if (anim && !late) {
        anim->SetFinishCallback(nullptr);
        anim = nullptr;
        finished = true;
        gotUp = true;
    } else if (!gotUp && !fatal) {
        return false;
    }
    c.ped.pedFlags[3] &= ~PedFlag::kStuckUnderCar;
    return true;
}

}
