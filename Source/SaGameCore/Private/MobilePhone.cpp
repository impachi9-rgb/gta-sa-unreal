#include "MobilePhone.h"

#include "AnimBlendClump.h"
#include "AnimManager.h"
#include "PedWeapons.h"
#include "WeaponInfo.h"

namespace sa {

using namespace mobile_phone;

// The sub tasks: CTaskSimpleRunAnim (0x61A900, group 0, blend 4.0, not held on the last frame)
// and CTaskSimplePause (0x48E750).
struct MobilePhoneTask::Sub {
    std::int32_t type{};
    std::int32_t animId{-1};
    AnimBlendAssociation* anim{}; // CTaskSimpleAnim +0x08
    bool finished{};              // +0x0C bit 0, set by FinishRunAnimCB (0x61A8A0)
    // CTaskSimplePause's timer.
    std::uint32_t start{};
    std::int32_t interval{};
    bool timerStarted{};
    AnimBlendClump* clump{}; // the clump the clip was started on

    Sub() = default;
    Sub(const Sub&) = delete;
    Sub& operator=(const Sub&) = delete;
    // The task's callback must not outlive it (the exe's ~CTaskSimpleAnim, 0x61A6F0, lets the
    // clip go to the default callback).
    ~Sub() {
        if (clump && Anim(*clump)) {
            anim->SetFinishCallback(nullptr);
        }
    }

    static Sub* RunAnim(std::int32_t type, std::int32_t animId) {
        Sub* s = new Sub;
        s->type = type;
        s->animId = animId;
        return s;
    }
    static Sub* Pause(std::int32_t milliseconds) {
        Sub* s = new Sub;
        s->type = kPause;
        s->interval = milliseconds;
        return s;
    }

    // The association is the clump's; one the clump no longer has is gone (the exe's pointer
    // would dangle only if something removed the clip without the task's callback).
    AnimBlendAssociation* Anim(AnimBlendClump& on) {
        if (anim && RpAnimBlendClumpGetAssociation(on, animId) != anim) {
            anim = nullptr;
        }
        return anim;
    }

    // CTaskSimpleRunAnim::ProcessPed (0x61BAC0) / CTaskSimplePause::ProcessPed (0x48E830).
    bool Process(MobilePhonePed& ped, std::uint32_t now) {
        if (type == kPause) {
            if (!timerStarted) {
                start = now;
                timerStarted = true;
            }
            return !(now < start + static_cast<std::uint32_t>(interval));
        }
        if (finished) {
            return true;
        }
        if (!Anim(ped.clump) && !RpAnimBlendClumpGetAssociation(ped.clump, animId)) {
            // CTaskSimpleRunAnim::StartAnim (0x61A950).
            anim = ped.anims.BlendAnimation(ped.clump, 0, animId, 4.0f);
            clump = &ped.clump;
            if (anim) {
                anim->SetFinishCallback([this](AnimBlendAssociation&) {
                    finished = true; // 0x61A8A4
                    anim = nullptr;
                });
            }
        }
        return finished;
    }

    // CTaskSimpleAnim::MakeAbortable (0x61A790) without an event; CTaskSimplePause's (0x48E810)
    // always agrees.
    bool MakeAbortable(MobilePhonePed& ped, int priority) {
        if (type == kPause) {
            return true;
        }
        float delta = -4.0f;
        if (priority == 2) {
            delta = -1000.0f;
        }
        if (AnimBlendAssociation* a = Anim(ped.clump)) {
            a->flags |= kAnimBlendAutoRemove;
            // Not held on its last frame: a partial clip fades, a full one blends to the idle.
            if (a->HasFlag(kAnimPartial)) {
                a->blendDelta = delta;
            } else {
                ped.anims.BlendAnimation(ped.clump, ped.animGroup, 3, -delta);
            }
        }
        if (priority == 1 || priority == 2) {
            if (AnimBlendAssociation* a = Anim(ped.clump)) {
                a->SetFinishCallback(nullptr); // CDefaultAnimCallback (0x4D1390)
            }
            anim = nullptr;
            return true;
        }
        return false;
    }
};

MobilePhoneTask::MobilePhoneTask(std::int32_t durationMs) : duration_(durationMs) {}

MobilePhoneTask::~MobilePhoneTask() {
    delete sub_;
}

std::int32_t MobilePhoneTask::SubTaskType() const {
    return sub_ ? sub_->type : -1;
}

void MobilePhoneTask::ClearFlags(MobilePhonePed& ped) {
    ped.flagsSet = false; // +0x474 &= ~0x400000, +0x478 &= ~2
}

void MobilePhoneTask::SetSub(Sub* next, MobilePhonePed&) {
    if (next != sub_) {
        delete sub_;
        sub_ = next;
    }
}

// 0x634C10.
MobilePhoneTask::Sub* MobilePhoneTask::CreateFirstSubTask(MobilePhonePed& ped, MobilePhoneStep& out) {
    ped.flagsSet = true;
    if (ped.isPlayer) {
        out.clearWeaponTarget = true;
    }
    if (ped.weapons.savedWeapon == weapon::Unidentified) {
        // 0x634C6E: the weapon in hand is kept and the ped goes unarmed.
        ped.weapons.savedWeapon = ped.weapons.Active().type;
        ped.weapons.SetCurrentWeapon(ped.weaponTable, weapon::Unarmed);
    }
    if (ped.player) {
        ped.player->dontAllowWeaponChange = true;
    }
    if (ped.isPlayer) {
        out.clearPlayerWeaponMode = true;
    }
    out.standStill = true; // 0x634CF1
    return Sub::RunAnim(kIn, kAnimIn);
}

// 0x634A60.
MobilePhoneTask::Sub* MobilePhoneTask::CreateNextSubTask(MobilePhonePed& ped, MobilePhoneStep& out) {
    switch (sub_->type) {
    case kChat:
        return Sub::RunAnim(kOut, kAnimOut);
    case kPause: {
        restart_ = false;
        timerStarted_ = false;
        if (!quit_) {
            return CreateFirstSubTask(ped, out); // 0x634B05: the phone is taken up again
        }
        ClearFlags(ped);
        return nullptr;
    }
    case kIn:
        if (duration_ >= 0) {
            timerStart_ = 0; // set below from the caller's clock
            timerInterval_ = duration_;
            timerStarted_ = true;
        }
        return Sub::RunAnim(kChat, kAnimTalk);
    case kOut:
        if (!quit_ && restart_) {
            return Sub::Pause(1000);
        }
        ClearFlags(ped);
        return nullptr;
    default:
        return nullptr;
    }
}

// 0x634D60.
MobilePhoneTask::Sub* MobilePhoneTask::ControlSubTask(MobilePhonePed& ped, std::uint32_t now, MobilePhoneStep& out) {
    if (ped.player) {
        ped.player->dontAllowWeaponChange = true;
    }
    Sub* next = sub_;
    if (sub_->type != kPause) {
        AnimBlendAssociation* in = RpAnimBlendClumpGetAssociation(ped.clump, kAnimIn);
        AnimBlendAssociation* phoneOut = RpAnimBlendClumpGetAssociation(ped.clump, kAnimOut);
        if (in) {
            // 0x634DCD: fcomp with 0.85f (0x862E1C); at or after it the phone is in the hand.
            if (!(in->currentTime < 0.85f)) {
                ped.weapons.AddWeaponModel(kCellphoneModel);
                out.phoneModelAdded = true;
            }
        } else if (phoneOut) {
            // 0x634DF6: the step that crosses 1.566 (double 0x86E4A0) puts the phone away.
            const double kPutAway = 1.566;
            if (!(static_cast<double>(phoneOut->currentTime) < kPutAway) &&
                static_cast<double>(phoneOut->currentTime - phoneOut->timeStep) < kPutAway) {
                RemovePhoneModel(ped);
                out.phoneModelRemoved = true;
            }
        } else if (timerStarted_ && now >= timerStart_ + static_cast<std::uint32_t>(timerInterval_)) {
            // 0x634E23: CTaskTimer::IsOutOfTime of the chat.
            next = Sub::RunAnim(kOut, kAnimOut);
        }
    }
    if (ped.player) {
        // 0x634E80: the player walks with the phone, sprint disabled.
        ped.player->sprintDisabled = true;
        if (ped.player->timeCanRun < 0.0f) {
            ped.player->timeCanRun = 0.0f;
        }
        out.playerControl = true;
    }
    return next;
}

// 0x6348F0.
void MobilePhoneTask::RemovePhoneModel(MobilePhonePed& ped) {
    ped.weapons.RemoveWeaponModel(kCellphoneModel);
    ped.weapons.SetCurrentWeapon(ped.weaponTable, ped.weapons.savedWeapon);
    ped.weapons.savedWeapon = weapon::Unidentified;
    if (ped.player) {
        ped.player->dontAllowWeaponChange = false;
    }
}

bool MobilePhoneTask::Step(MobilePhonePed& ped, std::uint32_t now, float, MobilePhoneStep& out) {
    if (!started_) {
        started_ = true;
        sub_ = CreateFirstSubTask(ped, out);
    }
    if (!sub_) {
        return true;
    }
    // CTaskManager::ParentsControlChildren (0x681A80): a new sub task replaces the old one after
    // MakeAbortable(ped, URGENT, nullptr).
    Sub* next = ControlSubTask(ped, now, out);
    if (next != sub_) {
        sub_->MakeAbortable(ped, 1);
        SetSub(next, ped);
    }
    if (!sub_->Process(ped, now)) {
        return false;
    }
    const std::int32_t finishedType = sub_->type;
    Sub* following = CreateNextSubTask(ped, out);
    if (finishedType == kIn && timerStarted_) {
        timerStart_ = now; // 0x634B16: CTimer::m_snTimeInMilliseconds
    }
    SetSub(following, ped);
    if (!sub_) {
        return true;
    }
    // CTaskManager::AddSubTasks: the new sub task is processed from the next step on.
    return false;
}

void MobilePhoneTask::Stop(MobilePhonePed& ped, std::uint32_t now) {
    if (quit_) {
        return;
    }
    quit_ = true;
    MakeAbortable(ped, 0, -1, now);
}

// 0x634930.
bool MobilePhoneTask::MakeAbortable(MobilePhonePed& ped, int priority, std::int32_t eventType, std::uint32_t now) {
    if (!sub_) {
        return true;
    }
    if (priority == 2) {
        const bool done = sub_->MakeAbortable(ped, 2);
        if (done) {
            ClearFlags(ped);
            if (ped.weapons.savedWeapon != weapon::Unidentified) {
                RemovePhoneModel(ped);
            }
        }
        return done;
    }
    if (sub_->type == kPause) {
        ClearFlags(ped);
        return true;
    }
    if (eventType >= 0) {
        if (eventType == 0x3A && ped.isPlayer) {
            return true; // 0x6349E1
        }
        restart_ = true;
    }
    // 0x6349FD: the chat is cut now (a timer of the task's duration from now: -1 is over at once).
    timerStart_ = now;
    timerInterval_ = duration_;
    timerStarted_ = true;
    if (sub_->type == kOut) {
        sub_->MakeAbortable(ped, priority);
    }
    return false;
}

} // namespace sa
